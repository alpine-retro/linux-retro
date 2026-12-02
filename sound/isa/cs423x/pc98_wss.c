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

#include <linux/init.h>
#include <linux/io.h>
#include <linux/isa.h>
#include <linux/module.h>
#include <sound/core.h>
#include <sound/initval.h>
#include <sound/wss.h>

#define CRD_NAME "NEC PC-9800 WSS"
#define DEV_NAME "pc98_wss"

#define PC98_WSS_CONFIG_PORT	0x0f40
#define PC98_WSS_ID_PORT	0x0f43
#define PC98_WSS_CODEC_PORT	0x0f44
#define PC98_WSS_IRQ		12
#define PC98_WSS_DMA		1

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
	int error;

	if (!devm_request_region(dev, PC98_WSS_CONFIG_PORT, 4, CRD_NAME))
		return -EBUSY;

	outb(PC98_WSS_CONFIG, PC98_WSS_CONFIG_PORT);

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
