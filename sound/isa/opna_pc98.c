// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * NEC PC-9801-86 (Yamaha YM2608 OPNA) PCM driver
 *
 * The 86 board is the standard PC-9800 FM sound board.  Besides the
 * YM2608 FM/SSG sections, which remain accessible to userspace through
 * the register ports at 0x188-0x18e, the board carries a FIFO-fed
 * 8/16-bit stereo PCM DAC.  Its control block sits at 0xa460-0xa46e:
 *
 *   0xa460  sound ID (0x4x for the 86 board)
 *   0xa466  W volume, R FIFO clock and status
 *   0xa468  W FIFO control, R FIFO status
 *   0xa46a  W DAC format, or IRQ threshold in FIFO IRQ mode
 *   0xa46c  W PCM data
 *
 * The FIFO raises the selected bus interrupt (INT0 by default) once the
 * queued sample count drops to the programmed threshold; the driver
 * pushes one ALSA period per interrupt.  Samples are big-endian in
 * 16-bit mode and signed in 8-bit mode, matching the YM2608 FIFO DAC.
 *
 * The register semantics follow the public PC-9801-86 documentation and
 * the independent models in Neko Project II and qemu-pc98.
 */

#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/isa.h>
#include <linux/module.h>
#include <linux/spinlock.h>
#include <sound/core.h>
#include <sound/control.h>
#include <sound/initval.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>

#define CRD_NAME	"NEC PC-9801-86"
#define DEV_NAME	"opna_pc98"

#define PC98_OPNA_ID_PORT	0xa460
#define PC98_OPNA_PCM_CLOCK	0xa466
#define PC98_OPNA_PCM_CTRL	0xa468
#define PC98_OPNA_PCM_DAC	0xa46a
#define PC98_OPNA_PCM_DATA	0xa46c
#define PC98_OPNA_IO_SIZE	16

/* Sound ID nibble: 0x4 for the 86 board at 0x188, 0x5 at 0x288. */
#define PC98_OPNA_ID_86		0x04
#define PC98_OPNA_ID_86A	0x05

/* FIFO control register (0xa468) */
#define PC98_PCM_CTRL_RESET	0x08	/* FIFO reset, active on rising edge */
#define PC98_PCM_CTRL_PENDING	0x10	/* IRQ pending (read) */
#define PC98_PCM_CTRL_IRQ	0x20	/* IRQ at threshold (write) */
#define PC98_PCM_CTRL_RUN	0x80

#define PC98_PCM_VOLUME_CMD	0xa0

#define PC98_OPNA_IRQ_DEFAULT	3

static int index[SNDRV_CARDS] = SNDRV_DEFAULT_IDX;
static char *id[SNDRV_CARDS] = SNDRV_DEFAULT_STR;
static bool enable[SNDRV_CARDS] = SNDRV_DEFAULT_ENABLE;
static int irq = PC98_OPNA_IRQ_DEFAULT;

module_param_array(index, int, NULL, 0444);
MODULE_PARM_DESC(index, "Index value for the PC-9801-86 sound card.");
module_param_array(id, charp, NULL, 0444);
MODULE_PARM_DESC(id, "ID string for the PC-9801-86 sound card.");
module_param_array(enable, bool, NULL, 0444);
MODULE_PARM_DESC(enable, "Enable the PC-9801-86 sound card.");
module_param(irq, int, 0444);
MODULE_PARM_DESC(irq, "IRQ of the PC-9801-86 PCM (3, 5, 10, 12 or 13).");

/*
 * DAC sample rates, derived from the FIFO clock divided by the rate
 * selector.  The values are rounded to the nearest integer here.
 */
static const unsigned int snd_opna_pc98_rates[8] = {
	44100, 33075, 22050, 16537, 11025, 8268, 5501, 4134
};

static const struct snd_pcm_hw_constraint_list snd_opna_pc98_rate_list = {
	.count = ARRAY_SIZE(snd_opna_pc98_rates),
	.list = snd_opna_pc98_rates,
};

struct snd_opna_pc98 {
	struct snd_card *card;
	struct snd_pcm_substream *substream;
	spinlock_t lock;
	unsigned int ctl;		/* FIFO control value with IRQ enabled */
	unsigned int dac_format;	/* value for 0xa46a in DAC mode */
	unsigned int rate_sel;
	unsigned int frame_bytes;
	unsigned int period_frames;
	unsigned int threshold_bytes;
	unsigned int threshold_frames;
	unsigned int volume;
	bool running;
	unsigned long pushed;		/* frames queued, in ALSA boundary units */
	unsigned long hwpos;		/* frames played, in ALSA boundary units */
};

static const struct snd_pcm_hardware snd_opna_pc98_playback = {
	.info = SNDRV_PCM_INFO_MMAP |
		SNDRV_PCM_INFO_MMAP_VALID |
		SNDRV_PCM_INFO_INTERLEAVED |
		SNDRV_PCM_INFO_BLOCK_TRANSFER,
	.formats = SNDRV_PCM_FMTBIT_S16_BE | SNDRV_PCM_FMTBIT_S8,
	.rates = SNDRV_PCM_RATE_KNOT,
	.rate_min = 4134,
	.rate_max = 44100,
	.channels_min = 2,
	.channels_max = 2,
	.buffer_bytes_max = 64 * 1024,
	.period_bytes_min = 512,
	.period_bytes_max = 16384,
	.periods_min = 2,
	.periods_max = 32,
};

/* Feed frames starting at the pushed position into the FIFO. */
static void snd_opna_pc98_push(struct snd_opna_pc98 *chip, unsigned int frames)
{
	struct snd_pcm_runtime *runtime = chip->substream->runtime;
	unsigned int buffer_bytes = frames_to_bytes(runtime, runtime->buffer_size);
	unsigned int pos = frames_to_bytes(runtime, chip->pushed % runtime->buffer_size);
	const unsigned char *src = runtime->dma_area;
	unsigned int bytes = frames * chip->frame_bytes;

	while (bytes > 0) {
		unsigned int chunk = min(bytes, buffer_bytes - pos);
		unsigned int i;

		for (i = 0; i < chunk; i++)
			outb(src[pos + i], PC98_OPNA_PCM_DATA);
		pos = (pos + chunk) % buffer_bytes;
		bytes -= chunk;
	}
}

static irqreturn_t snd_opna_pc98_interrupt(int irq, void *dev_id)
{
	struct snd_opna_pc98 *chip = dev_id;
	struct snd_pcm_substream *substream;
	struct snd_pcm_runtime *runtime;
	unsigned long avail;
	unsigned int frames;
	bool underrun;

	if (!(inb(PC98_OPNA_PCM_CTRL) & PC98_PCM_CTRL_PENDING))
		return IRQ_NONE;

	spin_lock(&chip->lock);
	substream = READ_ONCE(chip->substream);
	if (!substream || !chip->running) {
		/* Acknowledge and silence the stale interrupt. */
		outb(0, PC98_OPNA_PCM_CTRL);
		spin_unlock(&chip->lock);
		return IRQ_HANDLED;
	}

	runtime = substream->runtime;
	avail = READ_ONCE(runtime->control->appl_ptr) - chip->pushed;
	if (avail > runtime->buffer_size)
		avail = runtime->buffer_size;
	frames = min_t(unsigned long, avail, chip->period_frames);
	underrun = frames == 0;

	if (underrun) {
		/* The FIFO drained completely: the stream is done. */
		chip->hwpos = chip->pushed;
		chip->running = false;
		outb(0, PC98_OPNA_PCM_CTRL);
	} else {
		/* Threshold reached with threshold_frames still queued. */
		unsigned long target = chip->pushed - chip->threshold_frames;

		if ((long)(target - chip->hwpos) > 0)
			chip->hwpos = target;
		snd_opna_pc98_push(chip, frames);
		chip->pushed += frames;
		/*
		 * Push before acking: the emulated FIFO re-arms on ack.
		 * The RUN bit must be preserved in the control write.
		 */
		outb(chip->ctl | PC98_PCM_CTRL_RUN, PC98_OPNA_PCM_CTRL);
	}
	spin_unlock(&chip->lock);

	if (underrun) {
		if (READ_ONCE(runtime->state) == SNDRV_PCM_STATE_DRAINING)
			snd_pcm_period_elapsed(substream);
		else
			snd_pcm_stop_xrun(substream);
	} else {
		snd_pcm_period_elapsed(substream);
	}

	return IRQ_HANDLED;
}

static int snd_opna_pc98_playback_open(struct snd_pcm_substream *substream)
{
	struct snd_opna_pc98 *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;

	runtime->hw = snd_opna_pc98_playback;
	chip->substream = substream;

	return snd_pcm_hw_constraint_list(runtime, 0, SNDRV_PCM_HW_PARAM_RATE,
					  &snd_opna_pc98_rate_list);
}

static int snd_opna_pc98_playback_close(struct snd_pcm_substream *substream)
{
	struct snd_opna_pc98 *chip = snd_pcm_substream_chip(substream);
	unsigned long flags;

	spin_lock_irqsave(&chip->lock, flags);
	chip->running = false;
	outb(0, PC98_OPNA_PCM_CTRL);
	chip->substream = NULL;
	spin_unlock_irqrestore(&chip->lock, flags);

	return 0;
}

static int snd_opna_pc98_playback_hw_params(struct snd_pcm_substream *substream,
					    struct snd_pcm_hw_params *params)
{
	struct snd_opna_pc98 *chip = snd_pcm_substream_chip(substream);
	unsigned int i, threshold_val;

	switch (params_format(params)) {
	case SNDRV_PCM_FORMAT_S16_BE:
		chip->dac_format = 0x30;	/* 16-bit stereo */
		chip->frame_bytes = 4;
		break;
	case SNDRV_PCM_FORMAT_S8:
		chip->dac_format = 0x70;	/* 8-bit stereo */
		chip->frame_bytes = 2;
		break;
	default:
		return -EINVAL;
	}

	for (i = 0; i < ARRAY_SIZE(snd_opna_pc98_rates); i++)
		if (snd_opna_pc98_rates[i] == params_rate(params))
			break;
	if (i == ARRAY_SIZE(snd_opna_pc98_rates))
		return -EINVAL;
	chip->rate_sel = i;

	chip->period_frames = params_period_size(params);
	/* Threshold = (val + 1) * 128 bytes, i.e. a quarter period. */
	threshold_val = min(params_period_size(params) * chip->frame_bytes / 512,
			    0xfeu);
	chip->threshold_bytes = (threshold_val + 1) * 128;
	chip->threshold_frames = chip->threshold_bytes / chip->frame_bytes;

	return 0;
}

static int snd_opna_pc98_playback_prepare(struct snd_pcm_substream *substream)
{
	struct snd_opna_pc98 *chip = snd_pcm_substream_chip(substream);
	unsigned long flags;

	spin_lock_irqsave(&chip->lock, flags);
	chip->running = false;
	outb(PC98_PCM_CTRL_RESET, PC98_OPNA_PCM_CTRL);
	outb(0, PC98_OPNA_PCM_CTRL);
	/* DAC format is only visible while FIFO IRQ mode is off ... */
	outb(chip->dac_format, PC98_OPNA_PCM_DAC);
	chip->ctl = PC98_PCM_CTRL_IRQ | chip->rate_sel;
	outb(chip->ctl, PC98_OPNA_PCM_CTRL);
	/* ... and 0xa46a turns into the IRQ threshold once it is on. */
	outb(chip->threshold_bytes / 128 - 1, PC98_OPNA_PCM_DAC);
	spin_unlock_irqrestore(&chip->lock, flags);

	return 0;
}

static int snd_opna_pc98_playback_trigger(struct snd_pcm_substream *substream,
					  int cmd)
{
	struct snd_opna_pc98 *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;
	unsigned long flags;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
		spin_lock_irqsave(&chip->lock, flags);
		if (!chip->running) {
			unsigned long avail;

			avail = READ_ONCE(runtime->control->appl_ptr) -
				runtime->status->hw_ptr;
			avail = min_t(unsigned long, avail, runtime->buffer_size);
			chip->pushed = runtime->status->hw_ptr;
			chip->hwpos = chip->pushed;
			if (avail) {
				unsigned int frames;

				frames = min_t(unsigned long, avail,
					       chip->period_frames);
				snd_opna_pc98_push(chip, frames);
				chip->pushed += frames;
			}
			outb(chip->ctl | PC98_PCM_CTRL_RUN,
			     PC98_OPNA_PCM_CTRL);
			chip->running = true;
		}
		spin_unlock_irqrestore(&chip->lock, flags);
		return 0;
	case SNDRV_PCM_TRIGGER_STOP:
		spin_lock_irqsave(&chip->lock, flags);
		chip->running = false;
		outb(0, PC98_OPNA_PCM_CTRL);
		spin_unlock_irqrestore(&chip->lock, flags);
		return 0;
	case SNDRV_PCM_TRIGGER_DRAIN:
		return 0;
	default:
		return -EINVAL;
	}
}

static snd_pcm_uframes_t
snd_opna_pc98_playback_pointer(struct snd_pcm_substream *substream)
{
	struct snd_opna_pc98 *chip = snd_pcm_substream_chip(substream);
	struct snd_pcm_runtime *runtime = substream->runtime;

	return READ_ONCE(chip->hwpos) % runtime->buffer_size;
}

static const struct snd_pcm_ops snd_opna_pc98_playback_ops = {
	.open = snd_opna_pc98_playback_open,
	.close = snd_opna_pc98_playback_close,
	.hw_params = snd_opna_pc98_playback_hw_params,
	.prepare = snd_opna_pc98_playback_prepare,
	.trigger = snd_opna_pc98_playback_trigger,
	.pointer = snd_opna_pc98_playback_pointer,
};

static int snd_opna_pc98_vol_info(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_info *uinfo)
{
	uinfo->type = SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = 15;

	return 0;
}

static int snd_opna_pc98_vol_get(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_opna_pc98 *chip = snd_kcontrol_chip(kcontrol);

	ucontrol->value.integer.value[0] = READ_ONCE(chip->volume);

	return 0;
}

static int snd_opna_pc98_vol_put(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_opna_pc98 *chip = snd_kcontrol_chip(kcontrol);
	unsigned int val = ucontrol->value.integer.value[0];

	if (val > 15)
		return -EINVAL;
	if (val == READ_ONCE(chip->volume))
		return 0;
	WRITE_ONCE(chip->volume, val);
	outb(PC98_PCM_VOLUME_CMD | (15 - val), PC98_OPNA_PCM_CLOCK);

	return 1;
}

static const struct snd_kcontrol_new snd_opna_pc98_volume = {
	.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
	.name = "PC-9801-86 Playback Volume",
	.access = SNDRV_CTL_ELEM_ACCESS_READWRITE,
	.info = snd_opna_pc98_vol_info,
	.get = snd_opna_pc98_vol_get,
	.put = snd_opna_pc98_vol_put,
};

static int snd_opna_pc98_probe(struct device *dev, unsigned int n)
{
	static const unsigned int irqs[] = { 3, 5, 10, 12, 13 };
	struct snd_card *card;
	struct snd_opna_pc98 *chip;
	struct snd_pcm *pcm;
	unsigned int id_nibble;
	bool irq_ok = false;
	int i, err;

	if (!enable[n])
		return -ENODEV;

	id_nibble = inb(PC98_OPNA_ID_PORT) >> 4;
	if (id_nibble != PC98_OPNA_ID_86 && id_nibble != PC98_OPNA_ID_86A)
		return -ENODEV;

	for (i = 0; i < ARRAY_SIZE(irqs); i++)
		if (irqs[i] == irq)
			irq_ok = true;
	if (!irq_ok) {
		dev_err(dev, "invalid IRQ %d\n", irq);
		return -EINVAL;
	}

	err = snd_devm_card_new(dev, index[n], id[n], THIS_MODULE,
				sizeof(*chip), &card);
	if (err < 0)
		return err;
	chip = card->private_data;
	spin_lock_init(&chip->lock);
	chip->card = card;
	chip->volume = 15;

	strscpy(card->driver, DEV_NAME, sizeof(card->driver));
	strscpy(card->shortname, CRD_NAME, sizeof(card->shortname));
	snprintf(card->longname, sizeof(card->longname),
		 "%s (ID 0x%x, IRQ %d)", CRD_NAME, id_nibble, irq);

	if (!devm_request_region(dev, PC98_OPNA_ID_PORT, PC98_OPNA_IO_SIZE,
				 CRD_NAME))
		return -EBUSY;

	err = devm_request_irq(dev, irq, snd_opna_pc98_interrupt,
			       IRQF_SHARED, DEV_NAME, chip);
	if (err < 0) {
		dev_err(dev, "unable to grab IRQ %d\n", irq);
		return err;
	}

	err = snd_pcm_new(card, CRD_NAME, 0, 1, 0, &pcm);
	if (err < 0)
		return err;
	strscpy(pcm->name, CRD_NAME, sizeof(pcm->name));
	pcm->private_data = chip;
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK,
			&snd_opna_pc98_playback_ops);
	err = snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_CONTINUOUS,
					     NULL, 0,
					     snd_opna_pc98_playback.buffer_bytes_max);
	if (err < 0)
		return err;

	err = snd_ctl_add(card, snd_ctl_new1(&snd_opna_pc98_volume, chip));
	if (err < 0)
		return err;
	/* Set the power-on default volume of the board. */
	outb(PC98_PCM_VOLUME_CMD | (15 - chip->volume), PC98_OPNA_PCM_CLOCK);

	err = snd_card_register(card);
	if (err < 0)
		return err;

	return 0;
}

static int snd_opna_pc98_match(struct device *dev, unsigned int n)
{
	unsigned int id_nibble = inb(PC98_OPNA_ID_PORT) >> 4;

	return id_nibble == PC98_OPNA_ID_86 || id_nibble == PC98_OPNA_ID_86A;
}

static struct isa_driver snd_opna_pc98_driver = {
	.match = snd_opna_pc98_match,
	.probe = snd_opna_pc98_probe,
	.driver = {
		.name = DEV_NAME,
	},
};

module_isa_driver(snd_opna_pc98_driver, 1);

MODULE_DESCRIPTION("NEC PC-9801-86 (OPNA) PCM driver");
MODULE_LICENSE("GPL");
