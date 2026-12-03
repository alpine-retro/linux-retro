// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * NEC PC-9800 built-in WSS (Mate-X PCM) driver
 *
 * The later PC-9800 series machines carry a Windows Sound System
 * compatible PCM unit built around a Crystal CS4231A codec.  The codec
 * registers live at 0x0f44-0x0f47, while the PC-98 specific ports at
 * 0x0f40 (IRQ/DMA configuration latch) and 0x0f43 (Sound ID) identify
 * the board and route its interrupt and DMA channel.
 *
 * The CS4231A identification is forced: some machines emulate a chip
 * whose version register does not match the CS4231A datasheet and would
 * be misdetected as an AD1845.
 *
 * Based on the Linux 2.4.7 PC-9800 ad1848 support.
 */

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/isa.h>
#include <linux/module.h>
#include <sound/core.h>
#include <sound/initval.h>
#include <sound/opl3.h>
#include <sound/wss.h>

#define CRD_NAME "NEC PC-9800 WSS"
#define DEV_NAME "pc98_wss"

#define PC98_WSS_CONFIG_PORT	0x0f40
#define PC98_WSS_ID_PORT	0x0f43
#define PC98_WSS_CODEC_PORT	0x0f44
#define PC98_WSS_CANBE_PORT	0x0f4a
#define PC98_WSS_IRQ		12
#define PC98_WSS_DMA		1

#define PC98_SOUND_ID_PORT	0xa460
#define PC98_SOUND_ID_XMATE	0x7
#define PC98_SOUND_ID_118	0x8

#define PC98_FM_PORT		0x28d2
#define PC98_FM_PORT_SIZE	8

/*
 * IRQ field 4 selects IRQ12 and DMA field 2 selects DMA channel 1.
 * Bit 6 must stay clear: it is not latched on the Mate-X PCM.
 */
#define PC98_WSS_CONFIG		((4 << 3) | 2)

MODULE_DESCRIPTION(CRD_NAME);
MODULE_LICENSE("GPL");

static int index[SNDRV_CARDS] = SNDRV_DEFAULT_IDX;
static char *id[SNDRV_CARDS] = SNDRV_DEFAULT_STR;
static bool enable[SNDRV_CARDS] = SNDRV_DEFAULT_ENABLE;

module_param_array(index, int, NULL, 0444);
MODULE_PARM_DESC(index, "Index value for " CRD_NAME " soundcard.");
module_param_array(id, charp, NULL, 0444);
MODULE_PARM_DESC(id, "ID string for " CRD_NAME " soundcard.");
module_param_array(enable, bool, NULL, 0444);
MODULE_PARM_DESC(enable, "Enable " CRD_NAME " soundcard.");

/* Sound Functions ID, as decoded by the Linux 2.4.7 PC-9800 patches. */
static unsigned int pc98_sound_id(void)
{
	return (inb(PC98_SOUND_ID_PORT) >> 4) & 0x0f;
}

static void pc98_fm_write(unsigned int port, u8 reg, u8 val)
{
	int i;

	outb(reg, port);
	for (i = 0; i < 30; i++)
		inb(port);
	outb(val, port + 1);
	udelay(30);
}

/*
 * The PC-9801-118 and the X-Mate keep OPL3 at 0x28d2 with the data
 * ports at +1.  They need the 0xa460 function bits and the vendor
 * sequence from pc9800_118_opl3_init() before the chip answers.
 */
static void pc98_118_opl3_init(void)
{
	outb(0x00, PC98_FM_PORT + 6);
	inb(PC98_FM_PORT + 7);
	outb(inb(PC98_SOUND_ID_PORT) | 0x03, PC98_SOUND_ID_PORT);

	pc98_fm_write(PC98_FM_PORT + 2, 0x05, 0x05);
	pc98_fm_write(PC98_FM_PORT + 2, 0x08, 0x04);
	pc98_fm_write(PC98_FM_PORT + 2, 0x08, 0x00);
	pc98_fm_write(PC98_FM_PORT, 0xf7, 0x00);
	pc98_fm_write(PC98_FM_PORT, 0x04, 0x60);
	pc98_fm_write(PC98_FM_PORT, 0x04, 0x80);
	inb(PC98_FM_PORT);

	pc98_fm_write(PC98_FM_PORT, 0x02, 0xff);
	pc98_fm_write(PC98_FM_PORT, 0x04, 0x21);
	inb(PC98_FM_PORT);

	pc98_fm_write(PC98_FM_PORT, 0x04, 0x60);
	pc98_fm_write(PC98_FM_PORT, 0x04, 0x80);
}

static int snd_pc98_wss_match(struct device *dev, unsigned int n)
{
	u8 sid = inb(PC98_WSS_ID_PORT) & 0x3f;

	/* 0x05 is reported by PC-9801-86 style boards. */
	return enable[n] && (sid == 0x04 || sid == 0x05);
}

static int snd_pc98_wss_probe(struct device *dev, unsigned int n)
{
	struct snd_card *card;
	struct snd_wss *chip;
	unsigned int sid;
	int error;

	if (!devm_request_region(dev, PC98_WSS_CONFIG_PORT, 4, CRD_NAME))
		return -EBUSY;

	outb(PC98_WSS_CONFIG, PC98_WSS_CONFIG_PORT);

	sid = pc98_sound_id();
	if (sid == PC98_SOUND_ID_118 &&
	    devm_request_region(dev, PC98_WSS_CANBE_PORT, 2,
				CRD_NAME " CanBe")) {
		outb(0x01, PC98_WSS_CANBE_PORT);
		outb(0x00, PC98_WSS_CANBE_PORT + 1);	/* IRQ 12 */
	}

	error = snd_devm_card_new(dev, index[n], id[n], THIS_MODULE, 0, &card);
	if (error < 0)
		return error;

	error = snd_wss_create(card, PC98_WSS_CODEC_PORT, -1,
			       PC98_WSS_IRQ, PC98_WSS_DMA, -1,
			       WSS_HW_CS4231A, 0, &chip);
	if (error < 0)
		return error;

	card->private_data = chip;

	error = snd_wss_pcm(chip, 0);
	if (error < 0)
		return error;

	strscpy(card->driver, "PC98-WSS", sizeof(card->driver));
	strscpy(card->shortname, CRD_NAME, sizeof(card->shortname));
	scnprintf(card->longname, sizeof(card->longname),
		  "%s at 0x%x, irq %d, dma %d", CRD_NAME,
		  PC98_WSS_CODEC_PORT, PC98_WSS_IRQ, PC98_WSS_DMA);

	error = snd_wss_mixer(chip);
	if (error < 0)
		return error;

	error = snd_wss_timer(chip, 0);
	if (error < 0)
		return error;

	if ((sid == PC98_SOUND_ID_XMATE || sid == PC98_SOUND_ID_118) &&
	    devm_request_region(dev, PC98_FM_PORT, PC98_FM_PORT_SIZE,
				CRD_NAME " OPL3")) {
		struct snd_opl3 *opl3;

		pc98_118_opl3_init();
		if (snd_opl3_create(card, PC98_FM_PORT, PC98_FM_PORT + 2,
				    OPL3_HW_OPL3, 1, &opl3) < 0)
			dev_warn(dev, "no OPL3 at 0x%x\n", PC98_FM_PORT);
		else if (snd_opl3_hwdep_new(opl3, 0, 1, NULL) < 0)
			dev_warn(dev, "cannot create the OPL3 hwdep\n");
	}

	error = snd_card_register(card);
	if (error < 0)
		return error;

	dev_set_drvdata(dev, card);
	dev_info(dev, "PC-9800 WSS at 0x%x, irq %d, dma %d\n",
		 PC98_WSS_CODEC_PORT, PC98_WSS_IRQ, PC98_WSS_DMA);
	return 0;
}

static struct isa_driver snd_pc98_wss_driver = {
	.match		= snd_pc98_wss_match,
	.probe		= snd_pc98_wss_probe,
	.driver		= {
		.name	= DEV_NAME
	}
};

module_isa_driver(snd_pc98_wss_driver, 1);
