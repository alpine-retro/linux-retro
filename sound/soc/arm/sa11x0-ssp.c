// SPDX-License-Identifier: GPL-2.0+
/*
 * ASoC CPU DAI for the SA-1100 SSP port (Compaq iPAQ H3600).
 *
 * The H3600 feeds a Philips UDA1341 from the SA-1100 SSP (Ser4) using an
 * external clock selected by GPIO12/13.  Data moves over the sa11x0-dma
 * "sa11x0-ssp" channels, so unlike the Jornada 720 SA1111 SAC path this
 * driver can use the generic dmaengine PCM.
 *
 * Based on sound/soc/arm/sa11x0-i2s.c and the 2.4 h3600-uda1341.c
 * (Copyright (c) 2000 Nicolas Pitre).
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/delay.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>
#include <sound/dmaengine_pcm.h>

#include <mach/hardware.h>
#include <mach/SA-1100.h>

#define SA11X0_SSP_RATES	(SNDRV_PCM_RATE_8000_48000)
#define SA11X0_SSP_FORMATS	(SNDRV_PCM_FMTBIT_S16_LE)

#define GPIO_H3600_CLK_SET0	GPIO_GPIO(12)
#define GPIO_H3600_CLK_SET1	GPIO_GPIO(13)

struct sa11x0_ssp_priv {
	unsigned int sysclk;
	unsigned int fmt;
	unsigned int rate;
};

static struct sa11x0_ssp_priv *ssp_priv;

static void h3600_set_audio_clock(unsigned int rate)
{
	switch (rate) {
	case 24000: case 32000: case 48000:	/* 12.288 MHz */
		GPCR = GPIO_H3600_CLK_SET0 | GPIO_H3600_CLK_SET1;
		break;
	case 22050: case 29400: case 44100:	/* 11.2896 MHz */
		GPSR = GPIO_H3600_CLK_SET0;
		GPCR = GPIO_H3600_CLK_SET1;
		break;
	case 8000: case 10666: case 16000:	/* 4.096 MHz */
		GPCR = GPIO_H3600_CLK_SET0;
		GPSR = GPIO_H3600_CLK_SET1;
		break;
	case 10985: case 14647: case 21970:	/* 5.6245 MHz */
		GPSR = GPIO_H3600_CLK_SET0 | GPIO_H3600_CLK_SET1;
		break;
	}
}

static int sa11x0_ssp_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params,
				struct snd_soc_dai *dai)
{
	struct sa11x0_ssp_priv *priv = ssp_priv;
	unsigned int rate = params_rate(params);
	u32 div;

	if (rate >= 48000)
		rate = 48000;
	else if (rate >= 44100)
		rate = 44100;
	else if (rate >= 32000)
		rate = 32000;
	else if (rate >= 24000)
		rate = 24000;
	else if (rate >= 22050)
		rate = 22050;
	else if (rate >= 16000)
		rate = 16000;
	else if (rate >= 11025)
		rate = 10985;
	else
		rate = 8000;

	h3600_set_audio_clock(rate);

	switch (rate) {
	case 8000: case 10985: case 22050: case 24000:
		div = SSCR0_SerClkDiv(16);
		break;
	case 16000: case 21970: case 44100: case 48000:
		div = SSCR0_SerClkDiv(8);
		break;
	default:
		div = SSCR0_SerClkDiv(12);
		break;
	}

	Ser4SSCR0 &= ~SSCR0_SSE;
	udelay(125);
	Ser4SSCR0 = (Ser4SSCR0 & ~0xff00) | div | SSCR0_SSE;
	priv->rate = rate;
	return 0;
}

static int sa11x0_ssp_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct sa11x0_ssp_priv *priv = ssp_priv;

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
	case SND_SOC_DAIFMT_MSB:
	case SND_SOC_DAIFMT_LSB:
	case SND_SOC_DAIFMT_I2S:
		break;
	default:
		return -EINVAL;
	}
	if ((fmt & SND_SOC_DAIFMT_CLOCK_PROVIDER_MASK) != SND_SOC_DAIFMT_CBC_CFC)
		return -EINVAL;

	priv->fmt = fmt;
	return 0;
}

static int sa11x0_ssp_set_sysclk(struct snd_soc_dai *dai, int clk_id,
				 unsigned int freq, int dir)
{
	struct sa11x0_ssp_priv *priv = ssp_priv;

	priv->sysclk = freq;
	return 0;
}

static int sa11x0_ssp_startup(struct snd_pcm_substream *substream,
			      struct snd_soc_dai *dai)
{
	Ser4SSDR = 0;	/* flip the WS latch so L/R are not swapped */
	return 0;
}

static const struct snd_soc_dai_ops sa11x0_ssp_dai_ops = {
	.hw_params	= sa11x0_ssp_hw_params,
	.set_fmt	= sa11x0_ssp_set_fmt,
	.set_sysclk	= sa11x0_ssp_set_sysclk,
	.startup	= sa11x0_ssp_startup,
};

static struct snd_soc_dai_driver sa11x0_ssp_dai = {
	.name		= "sa11x0-ssp",
	.playback	= {
		.stream_name	= "SSP Playback",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= SA11X0_SSP_RATES,
		.formats	= SA11X0_SSP_FORMATS,
	},
	.capture	= {
		.stream_name	= "SSP Capture",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= SA11X0_SSP_RATES,
		.formats	= SA11X0_SSP_FORMATS,
	},
	.ops		= &sa11x0_ssp_dai_ops,
};

static const struct snd_soc_component_driver sa11x0_ssp_component = {
	.name			= "sa11x0-ssp",
	.legacy_dai_naming	= 1,
};

static int sa11x0_ssp_probe(struct platform_device *pdev)
{
	struct sa11x0_ssp_priv *priv;
	struct snd_dmaengine_pcm_config *config;
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	/* 16-bit TI format, external clock, inactive-low SCLK. */
	GAFR |= GPIO_SSP_CLK;
	GPDR &= ~GPIO_SSP_CLK;
	Ser4SSCR0 = SSCR0_DataSize(16) | SSCR0_TI | SSCR0_SerClkDiv(8);
	Ser4SSCR1 = SSCR1_SClkIactL | SSCR1_SClk1P | SSCR1_ExtClk;
	Ser4SSCR0 |= SSCR0_SSE;

	dev_set_drvdata(&pdev->dev, priv);
	ssp_priv = priv;

	ret = devm_snd_soc_register_component(&pdev->dev, &sa11x0_ssp_component,
					      &sa11x0_ssp_dai, 1);
	if (ret)
		return ret;

	config = devm_kzalloc(&pdev->dev, sizeof(*config), GFP_KERNEL);
	if (!config)
		return -ENOMEM;
	config->chan_names[0] = "tx";
	config->chan_names[1] = "rx";

	return devm_snd_dmaengine_pcm_register(&pdev->dev, config, 0);
}

static const struct of_device_id sa11x0_ssp_dt_ids[] = {
	{ .compatible = "thumb,sa11x0-ssp" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, sa11x0_ssp_dt_ids);

static struct platform_driver sa11x0_ssp_driver = {
	.driver		= {
		.name		= "sa11x0-ssp",
		.of_match_table	= sa11x0_ssp_dt_ids,
	},
	.probe		= sa11x0_ssp_probe,
};
module_platform_driver(sa11x0_ssp_driver);

MODULE_AUTHOR("Nicolas Pitre (2.4 original); port by CodeBuddy");
MODULE_DESCRIPTION("SA-1100 SSP ASoC CPU DAI");
MODULE_LICENSE("GPL");
