// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Apple DFAC2 audio codec / PrimeTime III ASC support for NuBus PowerMacs
 */

#include <linux/init.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/minmax.h>
#include <linux/unaligned.h>
#include <sound/core.h>
#include <sound/tlv.h>
#include "pmac.h"

#define DFAC2_I2C_ADDR		0xde	/* 0x6f << 1; CUDA addresses are pre-shifted */
#define DFAC2_I2C_READ_ADDR	0xdf

/* ASC registers are offset 0x800 from the 8-bit FIFO window base */
#define ASC_R_VERSION		0x800
#define ASC_R_MODE		0x801
#define ASC_R_CONTROL		0x802
#define ASC_R_FIFOMODE		0x803
#define ASC_R_FIFOSTAT		0x804
#define ASC_R_VOLUME		0x806
#define ASC_R_PLAYRECA		0x80a

#define ASC_R_WRPTRA_H		0xf00
#define ASC_R_WRPTRA_L		0xf01
#define ASC_R_RDPTRA_H		0xf02
#define ASC_R_RDPTRA_L		0xf03
#define ASC_R_FIFOA_IRQCTRL	0xf09

#define ASC_R_WRPTRB_H		0xf20
#define ASC_R_WRPTRB_L		0xf21
#define ASC_R_RDPTRB_H		0xf22
#define ASC_R_RDPTRB_L		0xf23
#define ASC_R_FIFOB_IRQCTRL	0xf29

#define ASC_R_WRPTRPLAYA_H	0xf2a
#define ASC_R_WRPTRPLAYA_L	0xf2b
#define ASC_R_RDPTRPLAYA_H	0xf2c
#define ASC_R_RDPTRPLAYA_L	0xf2d

#define ASC_FIFO_B_OFFSET	0x400
#define ASC_FIFO_PTR_MASK	0x7ff
#define ASC_FIFO_TARGET		0x700	/* bytes per channel, above the 0x400 half mark */
#define ASC_FIFO_BYTES		0x800
#define ASC_FIFO_SAMPLES	(ASC_FIFO_BYTES / 2)

#define ASC_STAT_HALF_FULL_A	0x01
#define ASC_STAT_FULL_A		0x02

#define ASC_MODE_ON		0x01
#define ASC_CONTROL_STEREO	0x01
#define ASC_VOLUME_FULL		0xee

#ifdef CONFIG_ADB_CUDA
static int dfac2_i2c_write(struct snd_pmac *chip, u8 reg, u8 val)
{
	struct adb_request req;
	int i;

	(void)chip;
	if (cuda_request(&req, NULL, 5, CUDA_PACKET, CUDA_GET_SET_IIC,
			 DFAC2_I2C_ADDR, reg, val) < 0)
		return -EIO;
	for (i = 0; i < 1000000 && !req.complete; i++)
		cuda_poll();
	if (!req.complete)
		return -ETIMEDOUT;
	if (req.reply_len < 3 || req.reply[0] != CUDA_PACKET ||
	    req.reply[2] != CUDA_GET_SET_IIC)
		return -EIO;
	return 0;
}

static int dfac2_i2c_read(struct snd_pmac *chip, u8 reg, u8 *val)
{
	struct adb_request req;
	int i;

	(void)chip;
	if (cuda_request(&req, NULL, 5, CUDA_PACKET, CUDA_COMB_FMT_IIC,
			 DFAC2_I2C_ADDR, reg, DFAC2_I2C_READ_ADDR) < 0)
		return -EIO;
	for (i = 0; i < 1000000 && !req.complete; i++)
		cuda_poll();
	if (!req.complete)
		return -ETIMEDOUT;
	if (req.reply_len < 4)
		return -EIO;
	if (req.reply[0] == 2 || req.reply[0] != CUDA_PACKET ||
	    req.reply[2] != CUDA_COMB_FMT_IIC)
		return -EIO;
	*val = req.reply[3];
	return 0;
}
#else
static int dfac2_i2c_write(struct snd_pmac *chip, u8 reg, u8 val)
{
	(void)chip;
	return -ENODEV;
}

static int dfac2_i2c_read(struct snd_pmac *chip, u8 reg, u8 *val)
{
	(void)chip;
	return -ENODEV;
}
#endif

static const u8 dfac2_write_mask[0x11] = {
	0x3f, 0x00, 0x9f, 0x00, 0xff, 0x00, 0xff, 0x00,
	0x1f, 0x00, 0x1f, 0x00, 0xf7, 0xff, 0xc7, 0xf3,
	0x00
};

struct pmac_dfac2 {
	u8 regs[0x11];
};

static int dfac2_write_reg(struct snd_pmac *chip, struct pmac_dfac2 *mix,
			   u8 reg, u8 val)
{
	int err;

	err = dfac2_i2c_write(chip, reg, val);
	if (err < 0)
		return err;
	mix->regs[reg] = (mix->regs[reg] & ~dfac2_write_mask[reg]) |
			 (val & dfac2_write_mask[reg]);
	return 0;
}

static int dfac2_refresh_reg(struct snd_pmac *chip, struct pmac_dfac2 *mix,
			     u8 reg)
{
	u8 val;
	int err;

	err = dfac2_i2c_read(chip, reg, &val);
	if (err < 0)
		return err;
	mix->regs[reg] = val;
	return 0;
}

struct dfac2_ctl {
	u8 reg;
	u8 mask;
	u8 shift;
	u8 max;
	u8 invert;
};

static const struct dfac2_ctl dfac2_ctl_master_vol = {
	.reg = 0x0c, .mask = 0x07, .shift = 0, .max = 7,
};
static const struct dfac2_ctl dfac2_ctl_master_sw = {
	.reg = 0x0e, .mask = 0x01, .shift = 7, .max = 1, .invert = 1,
};
static const struct dfac2_ctl dfac2_ctl_capture_vol = {
	.reg = 0x08, .mask = 0x1f, .shift = 0, .max = 31,
};
static const struct dfac2_ctl dfac2_ctl_input_gain = {
	.reg = 0x0a, .mask = 0x1f, .shift = 0, .max = 31,
};
static const struct dfac2_ctl dfac2_ctl_right_atten = {
	.reg = 0x0c, .mask = 0x01, .shift = 7, .max = 1,
};
static const struct dfac2_ctl dfac2_ctl_sixdb_sw = {
	.reg = 0x0d, .mask = 0x01, .shift = 3, .max = 1,
};
static const struct dfac2_ctl dfac2_ctl_playthrough_sw = {
	.reg = 0x0d, .mask = 0x01, .shift = 2, .max = 1,
};
static const struct dfac2_ctl dfac2_ctl_filter_sw = {
	.reg = 0x0f, .mask = 0x01, .shift = 7, .max = 1,
};

static const DECLARE_TLV_DB_SCALE(dfac2_capture_tlv, -800, 150, 0);

static int dfac2_info_int(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_info *uinfo)
{
	const struct dfac2_ctl *ctl =
		(const struct dfac2_ctl *)(unsigned long)kcontrol->private_value;

	uinfo->type = ctl->max == 1 ? SNDRV_CTL_ELEM_TYPE_BOOLEAN :
		SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = 1;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = ctl->max;
	return 0;
}

static int dfac2_get_int(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_pmac *chip = snd_kcontrol_chip(kcontrol);
	struct pmac_dfac2 *mix = chip->mixer_data;
	const struct dfac2_ctl *ctl =
		(const struct dfac2_ctl *)(unsigned long)kcontrol->private_value;
	unsigned int val;

	if (!mix)
		return -ENODEV;
	val = (mix->regs[ctl->reg] >> ctl->shift) & ctl->mask;
	if (ctl->invert)
		val = !val;
	ucontrol->value.integer.value[0] = val;
	return 0;
}

static int dfac2_put_int(struct snd_kcontrol *kcontrol,
			 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_pmac *chip = snd_kcontrol_chip(kcontrol);
	struct pmac_dfac2 *mix = chip->mixer_data;
	const struct dfac2_ctl *ctl =
		(const struct dfac2_ctl *)(unsigned long)kcontrol->private_value;
	unsigned int val = ucontrol->value.integer.value[0];
	unsigned int fieldmask = ctl->mask << ctl->shift;
	u8 newval;
	int err;

	if (!mix)
		return -ENODEV;
	if (val > ctl->max)
		return -EINVAL;
	if (ctl->invert)
		val = !val;
	newval = (mix->regs[ctl->reg] & ~fieldmask) |
		 ((val & ctl->mask) << ctl->shift);
	if (newval == mix->regs[ctl->reg])
		return 0;
	err = dfac2_write_reg(chip, mix, ctl->reg, newval);
	if (err < 0)
		return err;
	return 1;
}

static const unsigned int dfac2_capture_src_values[] = {
	7, 4, 3, 2, 5, 6
};

static const char * const dfac2_capture_src_names[] = {
	"None", "CD", "Sound Input", "Video Input",
	"Left Output Loopback", "Right Output Loopback"
};

static int dfac2_info_capture_src(struct snd_kcontrol *kcontrol,
				  struct snd_ctl_elem_info *uinfo)
{
	return snd_ctl_enum_info(uinfo, 1, ARRAY_SIZE(dfac2_capture_src_names),
				 dfac2_capture_src_names);
}

static int dfac2_get_capture_src(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_pmac *chip = snd_kcontrol_chip(kcontrol);
	struct pmac_dfac2 *mix = chip->mixer_data;
	unsigned int src, i;

	if (!mix)
		return -ENODEV;
	src = mix->regs[0x0e] & 0x07;
	ucontrol->value.enumerated.item[0] = 0;
	for (i = 0; i < ARRAY_SIZE(dfac2_capture_src_values); i++) {
		if (dfac2_capture_src_values[i] == src) {
			ucontrol->value.enumerated.item[0] = i;
			break;
		}
	}
	return 0;
}

static int dfac2_put_capture_src(struct snd_kcontrol *kcontrol,
				 struct snd_ctl_elem_value *ucontrol)
{
	struct snd_pmac *chip = snd_kcontrol_chip(kcontrol);
	struct pmac_dfac2 *mix = chip->mixer_data;
	unsigned int idx = ucontrol->value.enumerated.item[0];
	u8 newval;
	int err;

	if (!mix)
		return -ENODEV;
	if (idx >= ARRAY_SIZE(dfac2_capture_src_values))
		return -EINVAL;
	newval = (mix->regs[0x0e] & ~0x07) |
		 dfac2_capture_src_values[idx];
	if (newval == mix->regs[0x0e])
		return 0;
	err = dfac2_write_reg(chip, mix, 0x0e, newval);
	if (err < 0)
		return err;
	return 1;
}

static int dfac2_get_jack(struct snd_kcontrol *kcontrol,
			  struct snd_ctl_elem_value *ucontrol)
{
	struct snd_pmac *chip = snd_kcontrol_chip(kcontrol);
	struct pmac_dfac2 *mix = chip->mixer_data;
	unsigned int shift = kcontrol->private_value;

	if (!mix)
		return -ENODEV;
	dfac2_refresh_reg(chip, mix, 0x10);
	ucontrol->value.integer.value[0] = (mix->regs[0x10] >> shift) & 1;
	return 0;
}

#define DFAC2_INT_CTL(ctlname, ctl) \
	{ .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = ctlname, \
	  .info = dfac2_info_int, \
	  .get = dfac2_get_int, .put = dfac2_put_int, \
	  .private_value = (unsigned long)&ctl }

#define DFAC2_BOOL_CTL(ctlname, ctl) \
	DFAC2_INT_CTL(ctlname, ctl)

static const struct snd_kcontrol_new dfac2_controls[] = {
	DFAC2_BOOL_CTL("Master Playback Volume", dfac2_ctl_master_vol),
	DFAC2_BOOL_CTL("Master Playback Switch", dfac2_ctl_master_sw),
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Capture Volume",
		.access = SNDRV_CTL_ELEM_ACCESS_READWRITE |
			  SNDRV_CTL_ELEM_ACCESS_TLV_READ,
		.info = dfac2_info_int,
		.get = dfac2_get_int,
		.put = dfac2_put_int,
		.private_value = (unsigned long)&dfac2_ctl_capture_vol,
		.tlv.p = dfac2_capture_tlv,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Capture Source",
		.info = dfac2_info_capture_src,
		.get = dfac2_get_capture_src,
		.put = dfac2_put_capture_src,
	},
	DFAC2_BOOL_CTL("Input Gain Volume", dfac2_ctl_input_gain),
	DFAC2_BOOL_CTL("Right -9dB Attenuation Switch", dfac2_ctl_right_atten),
	DFAC2_BOOL_CTL("Both Channels -6dB Switch", dfac2_ctl_sixdb_sw),
	DFAC2_BOOL_CTL("Playthrough Switch", dfac2_ctl_playthrough_sw),
	DFAC2_BOOL_CTL("7kHz Output Filter Switch", dfac2_ctl_filter_sw),
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Line Out Jack",
		.access = SNDRV_CTL_ELEM_ACCESS_READ,
		.info = snd_pmac_boolean_mono_info,
		.get = dfac2_get_jack,
		.private_value = 5,
	},
	{
		.iface = SNDRV_CTL_ELEM_IFACE_MIXER,
		.name = "Line In Jack",
		.access = SNDRV_CTL_ELEM_ACCESS_READ,
		.info = snd_pmac_boolean_mono_info,
		.get = dfac2_get_jack,
		.private_value = 7,
	},
};

static void dfac2_mixer_free(struct snd_pmac *chip)
{
	kfree(chip->mixer_data);
	chip->mixer_data = NULL;
}

int snd_pmac_dfac2_init(struct snd_pmac *chip)
{
	struct pmac_dfac2 *mix;
	int i, err;

	mix = kzalloc(sizeof(*mix), GFP_KERNEL);
	if (!mix)
		return -ENOMEM;
	chip->mixer_data = mix;
	chip->mixer_free = dfac2_mixer_free;

	/* Power-on register state, matching a Performa 6200CD */
	mix->regs[0x00] = 0x20;
	mix->regs[0x02] = 0x16;
	mix->regs[0x04] = 0x1a;
	mix->regs[0x06] = 0x16;
	mix->regs[0x08] = 0x00;
	mix->regs[0x0a] = 0x10;
	mix->regs[0x10] = 0x10;

	/* Enable the line output path, unattenuated, with no capture source */
	err = dfac2_write_reg(chip, mix, 0x0d, 0x02);
	if (!err)
		err = dfac2_write_reg(chip, mix, 0x0c, 0x07);
	if (!err)
		err = dfac2_write_reg(chip, mix, 0x0e, 0x07);
	if (err < 0)
		dev_warn(chip->card->dev,
			 "pmac: DFAC2 codec not responding on CUDA I2C\n");

	for (i = 0; i < ARRAY_SIZE(dfac2_controls); i++) {
		err = snd_ctl_add(chip->card,
				  snd_ctl_new1(&dfac2_controls[i], chip));
		if (err < 0)
			return err;
	}
	return 0;
}

/* PrimeTime III ASC */

static inline u8 asc_read_reg(struct snd_pmac *chip, unsigned int reg)
{
	return in_8(chip->asc_base + reg);
}

static inline void asc_write_reg(struct snd_pmac *chip, unsigned int reg,
				 u8 val)
{
	out_8(chip->asc_base + reg, val);
	eieio();
}

static u16 asc_read_ptr16(struct snd_pmac *chip, unsigned int reg)
{
	u16 prev = 0, val;
	int i;

	for (i = 0; i < 4; i++) {
		u8 hi = asc_read_reg(chip, reg);
		u8 lo = asc_read_reg(chip, reg + 1);

		val = ((hi & 0x07) << 8) | lo;
		if (i && val == prev)
			break;
		prev = val;
	}
	return val & ASC_FIFO_PTR_MASK;
}

void snd_pmac_asc_init(struct snd_pmac *chip)
{
	if (!chip->asc_base)
		return;
	out_8(chip->asc_base + ASC_R_MODE, 0);
	out_8(chip->asc_base + ASC_R_PLAYRECA, 0);
	out_8(chip->asc_base + ASC_R_FIFOMODE, 0x80);
	out_8(chip->asc_base + ASC_R_FIFOA_IRQCTRL, 1);
	out_8(chip->asc_base + ASC_R_FIFOB_IRQCTRL, 1);
	out_8(chip->asc_base + ASC_R_CONTROL, ASC_CONTROL_STEREO);
	out_8(chip->asc_base + ASC_R_VOLUME, ASC_VOLUME_FULL);
	eieio();
}

static unsigned int asc_advance_pos(struct pmac_stream *rec,
				    unsigned int done)
{
	unsigned int periods = 0;

	if (!rec->dma_size)
		return 0;
	rec->pdm_pos += done;
	while (rec->pdm_pos >= (unsigned int)rec->dma_size)
		rec->pdm_pos -= rec->dma_size;

	if (rec->period_size > 0) {
		rec->pdm_period_pos += done;
		while (rec->pdm_period_pos >= (unsigned int)rec->period_size) {
			rec->pdm_period_pos -= rec->period_size;
			periods++;
			if (rec->nperiods > 0 &&
			    ++rec->cur_period >= rec->nperiods)
				rec->cur_period = 0;
		}
	}
	return periods;
}

static void asc_play_fill(struct snd_pmac *chip, struct pmac_stream *rec)
{
	struct snd_pcm_runtime *runtime = rec->substream->runtime;
	unsigned int dma_size = rec->dma_size;
	unsigned int target, wr, rd, occ;
	unsigned char __iomem *base = chip->asc16_base;

	if (!dma_size)
		return;
	target = min_t(unsigned int, ASC_FIFO_TARGET, dma_size / 2);
	target &= ~1U;
	if (target <= 2)
		return;

	wr = asc_read_ptr16(chip, ASC_R_WRPTRPLAYA_H);
	rd = asc_read_ptr16(chip, ASC_R_RDPTRPLAYA_H);
	occ = (wr - rd) & ASC_FIFO_PTR_MASK;

	while (occ + 2 <= target) {
		unsigned int off = rec->pdm_fetch_offset;
		u16 l = get_unaligned_be16(runtime->dma_area + off);
		u16 r = get_unaligned_be16(runtime->dma_area + off + 2);

		out_be16((u16 __iomem *)base, l);
		out_be16((u16 __iomem *)(base + ASC_FIFO_B_OFFSET), r);
		rec->pdm_fetch_offset += 4;
		if (rec->pdm_fetch_offset >= dma_size)
			rec->pdm_fetch_offset = 0;
		occ += 2;
	}
	eieio();
}

static void asc_stop_locked(struct snd_pmac *chip)
{
	if (!chip->asc_base)
		return;
	out_8(chip->asc_base + ASC_R_MODE, 0);
	out_8(chip->asc_base + ASC_R_PLAYRECA, 0);
	out_8(chip->asc_base + ASC_R_FIFOA_IRQCTRL, 1);
	out_8(chip->asc_base + ASC_R_FIFOB_IRQCTRL, 1);
	out_8(chip->asc_base + ASC_R_FIFOMODE, 0x80);
	eieio();
}

void snd_pmac_asc_stop(struct snd_pmac *chip, struct pmac_stream *rec)
{
	unsigned long flags;

	spin_lock_irqsave(&chip->reg_lock, flags);
	rec->running = 0;
	asc_stop_locked(chip);
	spin_unlock_irqrestore(&chip->reg_lock, flags);
}

static void asc_reset_stream(struct pmac_stream *rec)
{
	rec->pdm_pos = 0;
	rec->pdm_period_pos = 0;
	rec->pdm_fetch_offset = 0;
	rec->asc_rdptr = 0;
	rec->cur_period = 0;
	rec->pdm_slot_valid[0] = 0;
	rec->pdm_slot_valid[1] = 0;
	rec->pdm_slot_len[0] = 0;
	rec->pdm_slot_len[1] = 0;
}

int snd_pmac_asc_prepare(struct snd_pmac *chip, struct pmac_stream *rec,
			 struct snd_pcm_substream *subs)
{
	unsigned long flags;

	(void)subs;
	spin_lock_irqsave(&chip->reg_lock, flags);
	rec->running = 0;
	asc_stop_locked(chip);
	asc_reset_stream(rec);
	asc_write_reg(chip, ASC_R_CONTROL, ASC_CONTROL_STEREO);
	asc_write_reg(chip, ASC_R_VOLUME, ASC_VOLUME_FULL);
	spin_unlock_irqrestore(&chip->reg_lock, flags);
	return 0;
}

int snd_pmac_asc_trigger(struct snd_pmac *chip, struct pmac_stream *rec,
			 struct snd_pcm_substream *subs, int cmd)
{
	unsigned long flags;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		if (rec->running)
			return -EBUSY;
		spin_lock_irqsave(&chip->reg_lock, flags);
		asc_stop_locked(chip);
		asc_reset_stream(rec);
		asc_write_reg(chip, ASC_R_CONTROL, ASC_CONTROL_STEREO);
		asc_write_reg(chip, ASC_R_VOLUME, ASC_VOLUME_FULL);
		if (rec->stream == SNDRV_PCM_STREAM_PLAYBACK) {
			asc_play_fill(chip, rec);
			asc_write_reg(chip, ASC_R_PLAYRECA, 0);
			asc_write_reg(chip, ASC_R_MODE, ASC_MODE_ON);
			asc_write_reg(chip, ASC_R_FIFOB_IRQCTRL, 1);
			asc_write_reg(chip, ASC_R_FIFOB_IRQCTRL, 0);
		} else {
			asc_write_reg(chip, ASC_R_PLAYRECA, 1);
			asc_write_reg(chip, ASC_R_MODE, ASC_MODE_ON);
			asc_write_reg(chip, ASC_R_FIFOA_IRQCTRL, 1);
			asc_write_reg(chip, ASC_R_FIFOA_IRQCTRL, 0);
		}
		rec->running = 1;
		spin_unlock_irqrestore(&chip->reg_lock, flags);
		return 0;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		spin_lock_irqsave(&chip->reg_lock, flags);
		rec->running = 0;
		asc_stop_locked(chip);
		spin_unlock_irqrestore(&chip->reg_lock, flags);
		return 0;
	default:
		return -EINVAL;
	}
}

static void asc_playback_update(struct snd_pmac *chip)
{
	struct pmac_stream *rec = &chip->playback;
	unsigned int rd, delta, done, periods = 0;
	unsigned long flags;

	spin_lock_irqsave(&chip->reg_lock, flags);
	if (!rec->running) {
		out_8(chip->asc_base + ASC_R_FIFOB_IRQCTRL, 1);
		eieio();
		spin_unlock_irqrestore(&chip->reg_lock, flags);
		return;
	}
	rd = asc_read_ptr16(chip, ASC_R_RDPTRPLAYA_H);
	delta = (rd - rec->asc_rdptr) & ASC_FIFO_PTR_MASK;
	if (delta) {
		rec->asc_rdptr = rd;
		done = delta * 2;
		periods = asc_advance_pos(rec, done);
	}
	asc_play_fill(chip, rec);
	asc_write_reg(chip, ASC_R_FIFOB_IRQCTRL, 1);
	asc_write_reg(chip, ASC_R_FIFOB_IRQCTRL, 0);
	spin_unlock_irqrestore(&chip->reg_lock, flags);

	while (periods--)
		snd_pcm_period_elapsed(rec->substream);
}

static void asc_capture_update(struct snd_pmac *chip)
{
	struct pmac_stream *rec = &chip->capture;
	struct snd_pcm_runtime *runtime;
	unsigned int wr, rd, avail, samples, periods = 0;
	unsigned int pos, dma_size;
	unsigned long flags;

	spin_lock_irqsave(&chip->reg_lock, flags);
	if (!rec->running) {
		out_8(chip->asc_base + ASC_R_FIFOA_IRQCTRL, 1);
		eieio();
		spin_unlock_irqrestore(&chip->reg_lock, flags);
		return;
	}

	wr = asc_read_ptr16(chip, ASC_R_WRPTRA_H);
	rd = asc_read_ptr16(chip, ASC_R_RDPTRA_H);
	avail = (wr - rd) & ASC_FIFO_PTR_MASK;
	if (!avail && (asc_read_reg(chip, ASC_R_FIFOSTAT) & ASC_STAT_FULL_A))
		avail = ASC_FIFO_BYTES;
	samples = avail / 2;
	if (samples > ASC_FIFO_SAMPLES)
		samples = ASC_FIFO_SAMPLES;

	if (samples) {
		runtime = rec->substream->runtime;
		dma_size = rec->dma_size;
		pos = rec->pdm_pos;
		for (;;) {
			u16 raw = in_be16((u16 __iomem *)chip->asc16_base);
			u16 smp = raw ^ 0x8000;

			put_unaligned_be16(smp, runtime->dma_area + pos);
			put_unaligned_be16(smp, runtime->dma_area + pos + 2);
			pos += 4;
			if (pos >= dma_size)
				pos = 0;
			if (!--samples)
				break;
		}
		rec->pdm_pos = pos;
		periods = asc_advance_pos(rec, avail * 2);
	}

	asc_write_reg(chip, ASC_R_FIFOA_IRQCTRL, 1);
	asc_write_reg(chip, ASC_R_FIFOA_IRQCTRL, 0);
	spin_unlock_irqrestore(&chip->reg_lock, flags);

	while (periods--)
		snd_pcm_period_elapsed(rec->substream);
}

irqreturn_t snd_pmac_asc_intr(int irq, void *devid)
{
	struct snd_pmac *chip = devid;
	unsigned long flags;

	(void)irq;
	if (!chip->playback.running && !chip->capture.running) {
		spin_lock_irqsave(&chip->reg_lock, flags);
		if (chip->asc_base) {
			out_8(chip->asc_base + ASC_R_FIFOA_IRQCTRL, 1);
			out_8(chip->asc_base + ASC_R_FIFOB_IRQCTRL, 1);
			eieio();
		}
		spin_unlock_irqrestore(&chip->reg_lock, flags);
		return IRQ_HANDLED;
	}
	if (chip->playback.running)
		asc_playback_update(chip);
	if (chip->capture.running)
		asc_capture_update(chip);
	return IRQ_HANDLED;
}
