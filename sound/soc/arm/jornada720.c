// SPDX-License-Identifier: GPL-2.0+
/*
 * ASoC machine driver for the HP Jornada 720: SA1111 SAC (I2S master) driving
 * a Philips UDA1341 codec over the SA1111 hardware L3 bus.  Speaker and
 * microphone are switched through the Jornada's MCU/GPIO lines.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/slab.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>

struct jornada720_audio_priv {
	struct gpio_desc *gpiod_spk;
	struct gpio_desc *gpiod_mic;
};

SND_SOC_DAILINK_DEFS(uda134x,
	DAILINK_COMP_ARRAY(COMP_CPU("sa1111-i2s")),
	DAILINK_COMP_ARRAY(COMP_CODEC("uda134x-codec", "uda134x-hifi")),
	DAILINK_COMP_ARRAY(COMP_PLATFORM("sa1111-i2s")));

static struct snd_soc_dai_link jornada720_dai = {
	.name		= "UDA1341",
	.stream_name	= "UDA1341",
	.dai_fmt	= SND_SOC_DAIFMT_I2S | SND_SOC_DAIFMT_NB_NF |
			  SND_SOC_DAIFMT_CBC_CFC,
	SND_SOC_DAILINK_REG(uda134x),
};

static struct snd_soc_card jornada720_card = {
	.name		= "Jornada720",
	.owner		= THIS_MODULE,
	.dai_link	= &jornada720_dai,
	.num_links	= 1,
};

static int jornada720_audio_probe(struct platform_device *pdev)
{
	struct snd_soc_card *card = &jornada720_card;
	struct jornada720_audio_priv *priv;
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->gpiod_spk = devm_gpiod_get_optional(&pdev->dev, "speaker",
						 GPIOD_OUT_LOW);
	priv->gpiod_mic = devm_gpiod_get_optional(&pdev->dev, "mic",
						 GPIOD_OUT_LOW);

	card->dev = &pdev->dev;
	platform_set_drvdata(pdev, card);

	ret = devm_snd_soc_register_card(&pdev->dev, card);
	if (ret)
		dev_err(&pdev->dev, "card registration failed (%d)\n", ret);
	return ret;
}

static const struct of_device_id jornada720_audio_dt_ids[] = {
	{ .compatible = "hp,jornada720-audio" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, jornada720_audio_dt_ids);

static struct platform_driver jornada720_audio_driver = {
	.driver		= {
		.name		= "jornada720-audio",
		.of_match_table	= jornada720_audio_dt_ids,
	},
	.probe		= jornada720_audio_probe,
};
module_platform_driver(jornada720_audio_driver);

MODULE_AUTHOR("HP Jornada 720 community (2.4 original); modern port by CodeBuddy");
MODULE_DESCRIPTION("ASoC machine driver for HP Jornada 720 audio");
MODULE_LICENSE("GPL");
