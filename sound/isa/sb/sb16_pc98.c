// SPDX-License-Identifier: GPL-2.0-or-later
/*
 *  ALSA driver for Sound Blaster 16 compatible cards of the
 *  NEC PC-9800 series (PC-9801-118 and compatibles)
 *
 *  The PC-98 SB16 decodes its registers in a sparse window: every
 *  classic SB register offset is shifted left by 8 bits, and the
 *  OPL3 data ports sit 0x100 above their address ports.  The DSP and
 *  mixer themselves are CT1741/CT1745 compatible, but the interrupt
 *  and DMA channel numbers are encoded in the PC-98 native format.
 */

#include <linux/init.h>
#include <linux/isa.h>
#include <linux/module.h>
#include <linux/ioport.h>
#include <sound/core.h>
#include <sound/initval.h>
#include <sound/sb.h>
#include <sound/opl3.h>

MODULE_DESCRIPTION("Sound Blaster 16 (PC-9800)");
MODULE_LICENSE("GPL");

#define SB16_PC98_PORT	0x20d2
#define SB16_PC98_IRQ	5
#define SB16_PC98_DMA	3

static int index[SNDRV_CARDS] = SNDRV_DEFAULT_IDX;
static char *id[SNDRV_CARDS] = SNDRV_DEFAULT_STR;
static bool enable[SNDRV_CARDS] = SNDRV_DEFAULT_ENABLE;
static long port[SNDRV_CARDS] = { [0 ... (SNDRV_CARDS - 1)] = SB16_PC98_PORT };
static int irq[SNDRV_CARDS] = { [0 ... (SNDRV_CARDS - 1)] = SB16_PC98_IRQ };
static int dma[SNDRV_CARDS] = { [0 ... (SNDRV_CARDS - 1)] = SB16_PC98_DMA };

module_param_array(index, int, NULL, 0444);
MODULE_PARM_DESC(index, "Index value for the PC-9800 SB16 soundcard.");
module_param_array(id, charp, NULL, 0444);
MODULE_PARM_DESC(id, "ID string for the PC-9800 SB16 soundcard.");
module_param_array(enable, bool, NULL, 0444);
MODULE_PARM_DESC(enable, "Enable the PC-9800 SB16 soundcard.");
module_param_hw_array(port, long, ioport, NULL, 0444);
MODULE_PARM_DESC(port, "Port # for the PC-9800 SB16 driver.");
module_param_hw_array(irq, int, irq, NULL, 0444);
MODULE_PARM_DESC(irq, "IRQ # for the PC-9800 SB16 driver.");
module_param_hw_array(dma, int, dma, NULL, 0444);
MODULE_PARM_DESC(dma, "8-bit DMA # for the PC-9800 SB16 driver.");

/*
 * Every register window is decoded as a single byte at base + (offset << 8).
 */
static const unsigned int sb16_pc98_windows[] = {
	0x000,	/* OPL3 left address */
	0x100,	/* OPL3 left data */
	0x200,	/* OPL3 right address */
	0x300,	/* OPL3 right data */
	0x400,	/* mixer address */
	0x500,	/* mixer data */
	0x600,	/* DSP reset */
	0xa00,	/* DSP read data */
	0xc00,	/* DSP write command/data, write status */
	0xe00,	/* DSP read status */
	0xf00,	/* DSP read status 16-bit */
};

static int sb16_pc98_request_regions(struct snd_card *card, unsigned long base)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(sb16_pc98_windows); i++) {
		unsigned long p = base + sb16_pc98_windows[i];

		if (!devm_request_region(card->dev, p, 1,
					 "SoundBlaster 16 (PC-98)")) {
			dev_err(card->dev, "sb16: can't grab port 0x%lx\n", p);
			return -EBUSY;
		}
	}
	return 0;
}

/*
 * The mixer interrupt and DMA setup registers use the PC-98 native
 * channel encoding instead of the ISA PnP one used by snd_sb16dsp_configure.
 */
static int sb16_pc98_encode_irq(int irq)
{
	switch (irq) {
	case 3:
		return 0x01;	/* INT0 */
	case 5:
		return 0x08;	/* INT1 */
	case 10:
		return 0x02;	/* INT41 */
	case 12:
		return 0x04;	/* INT5 */
	default:
		return -1;
	}
}

static int sb16_pc98_encode_dma(int dma)
{
	switch (dma) {
	case 0:
		return 0x01;
	case 3:
		return 0x02;
	default:
		return -1;
	}
}

static int sb16_pc98_configure(struct snd_sb *chip, unsigned char irqval,
			       unsigned char dmaval)
{
	unsigned long flags;
	unsigned char rirq, rdma;

	spin_lock_irqsave(&chip->mixer_lock, flags);
	snd_sbmixer_write(chip, SB_DSP4_IRQSETUP, irqval);
	rirq = snd_sbmixer_read(chip, SB_DSP4_IRQSETUP);
	snd_sbmixer_write(chip, SB_DSP4_DMASETUP, dmaval);
	rdma = snd_sbmixer_read(chip, SB_DSP4_DMASETUP);
	spin_unlock_irqrestore(&chip->mixer_lock, flags);

	if ((rirq & 0x0f) != irqval || (rdma & 0x03) != dmaval) {
		dev_err(chip->card->dev,
			"SB16 [0x%lx]: unable to set IRQ & DMA (got 0x%x/0x%x)\n",
			chip->port, rirq, rdma);
		return -ENODEV;
	}
	return 0;
}

static int snd_sb16_pc98_probe(struct device *pdev, unsigned int dev)
{
	struct snd_card *card;
	struct snd_sb *chip;
	struct snd_opl3 *opl3;
	unsigned long base = port[dev];
	int irqval, dmaval;
	int err;

	if (base == SNDRV_AUTO_PORT)
		base = SB16_PC98_PORT;
	if (irq[dev] == SNDRV_AUTO_IRQ)
		irq[dev] = SB16_PC98_IRQ;
	if (dma[dev] == SNDRV_AUTO_DMA)
		dma[dev] = SB16_PC98_DMA;

	irqval = sb16_pc98_encode_irq(irq[dev]);
	dmaval = sb16_pc98_encode_dma(dma[dev]);
	if (irqval < 0 || dmaval < 0) {
		dev_err(pdev, "unsupported IRQ %d or DMA %d\n",
			irq[dev], dma[dev]);
		return -EINVAL;
	}

	err = snd_devm_card_new(pdev, index[dev], id[dev], THIS_MODULE, 0, &card);
	if (err < 0)
		return err;

	err = sb16_pc98_request_regions(card, base);
	if (err < 0)
		return err;

	/*
	 * dma16 is deliberately -1: the PC-98 card wires the SB16 16-bit
	 * transfers to the same 8-bit DMA channel as the 8-bit ones.
	 */
	err = snd_sbdsp_create(card, base, irq[dev], snd_sb16dsp_interrupt,
			       dma[dev], -1, SB_HW_AUTO, 8, &chip);
	if (err < 0)
		return err;
	if (chip->hardware != SB_HW_16) {
		dev_err(card->dev, "SB16 was not detected at 0x%lx\n", base);
		return -ENODEV;
	}

	err = sb16_pc98_configure(chip, irqval, dmaval);
	if (err < 0)
		return err;

	err = snd_sb16dsp_pcm(chip, 0);
	if (err < 0)
		return err;

	strcpy(card->driver, "SB16-PC98");
	strcpy(card->shortname, chip->name);
	snprintf(card->longname, sizeof(card->longname),
		 "%s at 0x%lx, irq %d, dma %d",
		 chip->name, chip->port, chip->irq, chip->dma8);

	if (snd_opl3_create_shifted(card, base, base + 0x200, OPL3_HW_OPL3,
				    1, 8, &opl3) < 0) {
		dev_err(card->dev, "no OPL3 device at 0x%lx/0x%lx\n",
			base, base + 0x200);
	} else {
		err = snd_opl3_hwdep_new(opl3, 0, 1, NULL);
		if (err < 0)
			return err;
	}

	err = snd_sbmixer_new(chip);
	if (err < 0)
		return err;

	err = snd_card_register(card);
	if (err < 0)
		return err;

	dev_set_drvdata(pdev, card);
	return 0;
}

static int snd_sb16_pc98_match(struct device *pdev, unsigned int dev)
{
	return enable[dev];
}

static struct isa_driver snd_sb16_pc98_driver = {
	.match		= snd_sb16_pc98_match,
	.probe		= snd_sb16_pc98_probe,
	.driver		= {
		.name	= "sb16pc98",
	},
};

module_isa_driver(snd_sb16_pc98_driver, SNDRV_CARDS);
