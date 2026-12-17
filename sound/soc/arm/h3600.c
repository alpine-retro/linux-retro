// SPDX-License-Identifier: GPL-2.0+
/*
 * ASoC machine driver for the Compaq iPAQ H3600: SA-1100 SSP driving a
 * Philips UDA1341 codec over a GPIO bit-banged L3 bus.
 *
 * Replaces drivers/sound/h3600-uda1341.c from the 2.4 Jornada patch
 * (Copyright (c) 2000 Nicolas Pitre).
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/slab.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>

SND_SOC_DAILINK_DEFS(uda134x,
	DAILINK_COMP_ARRAY(COMP_CPU("sa11x0-ssp")),
	DAILINK_COMP_ARRAY(COMP_CODEC("uda134x-gpio", "uda134x-hifi")),
	DAILINK_COMP_ARRAY(COMP_PLATFORM("sa11x0-ssp")));

static struct snd_soc_dai_link h3600_dai = {
	.name		= "UDA1341",
	.stream_name	= "UDA1341",
	/* The H3600 feeds LSB-justified 16-bit samples on the external SSP clock. */
	.dai_fmt	= SND_SOC_DAIFMT_LSB | SND_SOC_DAIFMT_NB_NF |
			  SND_SOC_DAIFMT_CBC_CFC,
	SND_SOC_DAILINK_REG(uda134x),
};

static struct snd_soc_card h3600_card = {
	.name		= "H3600",
	.owner		= THIS_MODULE,
	.dai_link	= &h3600_dai,
	.num_links	= 1,
};

static int h3600_audio_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &h3600_card;
	int ret;

	card->dev = &pdev->dev;
	platform_set_drvdata(pdev, card);

	ret = devm_snd_soc_register_card(&pdev->dev, card);
	if (ret)
		dev_err(&pdev->dev, "card registration failed (%d)\n", ret);
	return ret;
}

static struct platform_driver h3600_audio_driver = {
	.driver		= { .name = "h3600-audio" },
	.probe		= h3600_audio_probe,
};
module_platform_driver(h3600_audio_driver);

MODULE_AUTHOR("Nicolas Pitre (2.4 original); port by CodeBuddy");
MODULE_DESCRIPTION("ASoC machine driver for HP iPAQ H3600 audio");
MODULE_LICENSE("GPL");
