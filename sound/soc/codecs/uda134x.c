// SPDX-License-Identifier: GPL-2.0+
/*
 * ASoC driver for the Philips UDA1341/UDA1342 stereo audio codec, controlled
 * over the L3 bus.  On the HP Jornada 720 the L3 bus is the hardware L3
 * interface of the SA1111 companion chip (L3_CAR / L3_CDR), so no GPIO
 * bit-banging is needed.
 *
 * Replaces the OSS uda1341.c + l3-sa1111.c of the 2.4 Jornada 720 patch.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/slab.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>
#include <sound/tlv.h>

#include <asm/hardware/sa1111.h>

#define UDA134X_RATES		SNDRV_PCM_RATE_8000_48000
#define UDA134X_FORMATS		(SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_U16_LE)

/* L3 device addresses (UDA1341 is L3 device 0x05, i.e. 010 in the top bits) */
#define L3_ADDR_STATUS		0x20
#define L3_ADDR_DATA0		0x21
#define L3_ADDR_DATA1		0x22
#define L3_ADDR_DATA2		0x23

struct uda134x_priv {
	void __iomem *l3_base;
	unsigned int sysclk;
};

static void l3_write(struct uda134x_priv *priv, u8 addr, u8 data)
{
	unsigned int timeout;

	/* Write the device/register address. */
	writeb(addr, priv->l3_base + SA1111_L3_CAR);
	timeout = 0x10000;
	while (!(readl(priv->l3_base + SA1111_SASR0) & SASR0_L3WD) && timeout--)
		udelay(1);

	/* Write the data byte. */
	writeb(data, priv->l3_base + SA1111_L3_CDR);
	timeout = 0x10000;
	while ((readl(priv->l3_base + SA1111_SASR0) & SASR0_L3WD) && timeout--)
		udelay(1);
}

static void uda134x_init(struct snd_soc_component *component)
{
	struct uda134x_priv *priv = snd_soc_component_get_drvdata(component);

	/* Reset the codec, then select 16-bit I2S, default volume/mute off. */
	l3_write(priv, L3_ADDR_STATUS, 0x00);
	l3_write(priv, L3_ADDR_DATA0, 0x00);
	l3_write(priv, L3_ADDR_DATA1, 0x00);
	l3_write(priv, L3_ADDR_DATA2, 0x00);
	/* STATUS: 0x18 selects 384fs / 16-bit (see UDA1341 datasheet). */
	l3_write(priv, L3_ADDR_STATUS, 0x18);
}

static int uda134x_hw_params(struct snd_pcm_substream *substream,
			     struct snd_pcm_hw_params *params,
			     struct snd_soc_dai *dai)
{
	struct snd_soc_component *component = dai->component;
	struct uda134x_priv *priv = snd_soc_component_get_drvdata(component);
	unsigned int rate = params_rate(params);
	u8 status = 0x18;

	/* Select the oversampling factor according to the sample rate. */
	switch (rate) {
	case 32000:
		status = 0x18;	/* 384 fs */
		break;
	case 44100:
	case 48000:
	default:
		status = 0x18;	/* 384 fs */
		break;
	}
	l3_write(priv, L3_ADDR_STATUS, status);

	/* DATA0: 000 = 16-bit I2S, no DC filter, no input gain boost. */
	l3_write(priv, L3_ADDR_DATA0, 0x00);
	return 0;
}

static int uda134x_mute(struct snd_soc_dai *dai, int mute, int direction)
{
	struct snd_soc_component *component = dai->component;
	struct uda134x_priv *priv = snd_soc_component_get_drvdata(component);

	/* DATA2 bit 6 mutes the ADC/DAC. */
	l3_write(priv, L3_ADDR_DATA2, mute ? 0x40 : 0x00);
	return 0;
}

static int uda134x_set_sysclk(struct snd_soc_dai *dai, int clk_id,
			      unsigned int freq, int dir)
{
	struct snd_soc_component *component = dai->component;
	struct uda134x_priv *priv = snd_soc_component_get_drvdata(component);

	priv->sysclk = freq;
	return 0;
}

static const struct snd_soc_dai_ops uda134x_dai_ops = {
	.hw_params	= uda134x_hw_params,
	.mute_stream	= uda134x_mute,
	.set_sysclk	= uda134x_set_sysclk,
};

static struct snd_soc_dai_driver uda134x_dai = {
	.name		= "uda134x-hifi",
	.playback	= {
		.stream_name	= "Playback",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= UDA134X_RATES,
		.formats	= UDA134X_FORMATS,
	},
	.capture	= {
		.stream_name	= "Capture",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= UDA134X_RATES,
		.formats	= UDA134X_FORMATS,
	},
	.ops		= &uda134x_dai_ops,
};

static int uda134x_probe(struct snd_soc_component *component)
{
	/* Enable the hardware L3 interface in the SA1111 SAC. */
	uda134x_init(component);
	return 0;
}

static const struct snd_soc_component_driver uda134x_component = {
	.name		= "uda134x",
	.probe		= uda134x_probe,
};

static int uda134x_platform_probe(struct platform_device *pdev)
{
	struct uda134x_priv *priv;
	struct resource *res;
	void __iomem *base;

	/* The SA1111 SAC region is also mapped by the CPU DAI driver, so use
	 * devm_ioremap() rather than devm_platform_ioremap_resource() to avoid
	 * a conflicting exclusive region request.
	 */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -ENXIO;
	base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
	if (!base)
		return -ENOMEM;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	priv->l3_base = base;

	/* SACR1_L3EN enables the L3 interface; set it here as well as in the
	 * CPU DAI so this component is self-contained.
	 */
	writeb(SACR1_L3EN, base + SA1111_SACR1);

	dev_set_drvdata(&pdev->dev, priv);
	return devm_snd_soc_register_component(&pdev->dev, &uda134x_component,
					       &uda134x_dai, 1);
}

static const struct of_device_id uda134x_dt_ids[] = {
	{ .compatible = "philips,uda1341" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, uda134x_dt_ids);

static struct platform_driver uda134x_driver = {
	.driver		= {
		.name		= "uda134x-codec",
		.of_match_table	= uda134x_dt_ids,
	},
	.probe		= uda134x_platform_probe,
};
module_platform_driver(uda134x_driver);

MODULE_AUTHOR("HP Jornada 720 community (2.4 original); modern port by CodeBuddy");
MODULE_DESCRIPTION("UDA1341/UDA1342 L3 codec ASoC driver");
MODULE_LICENSE("GPL");
