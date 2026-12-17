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
#include <linux/gpio.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>
#include <sound/tlv.h>
#include <sound/uda134x.h>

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
	struct uda134x_platdata gpio;
};

/* Bit-banged L3 for the iPAQ H3600, where no SA1111 hardware L3 exists. */
static void l3_gpio_byte(struct uda134x_priv *priv, u8 byte, int mode)
{
	int i;

	gpio_set_value(priv->gpio.gpio_mode, mode);
	for (i = 0; i < 8; i++) {
		gpio_set_value(priv->gpio.gpio_clock, 0);
		gpio_set_value(priv->gpio.gpio_data, !!(byte & 0x80));
		udelay(1);
		gpio_set_value(priv->gpio.gpio_clock, 1);
		udelay(1);
		byte <<= 1;
	}
}

static void l3_write(struct uda134x_priv *priv, u8 addr, u8 data)
{
	unsigned int timeout;

	if (priv->gpio.gpio_data > 0) {
		l3_gpio_byte(priv, addr, 0);
		l3_gpio_byte(priv, data, 1);
		return;
	}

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

static int uda134x_common_probe(struct platform_device *pdev, bool use_gpio)
{
	struct uda134x_platdata *pdata = dev_get_platdata(&pdev->dev);
	struct uda134x_priv *priv;
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	if (use_gpio) {
		if (!pdata)
			return -EINVAL;
		priv->gpio = *pdata;
		ret = devm_gpio_request(&pdev->dev, priv->gpio.gpio_data, "uda134x-l3-data");
		if (ret)
			return ret;
		ret = devm_gpio_request(&pdev->dev, priv->gpio.gpio_clock, "uda134x-l3-clock");
		if (ret)
			return ret;
		ret = devm_gpio_request(&pdev->dev, priv->gpio.gpio_mode, "uda134x-l3-mode");
		if (ret)
			return ret;
		gpio_direction_output(priv->gpio.gpio_data, 0);
		gpio_direction_output(priv->gpio.gpio_clock, 0);
		gpio_direction_output(priv->gpio.gpio_mode, 0);
	} else {
		struct resource *res;
		void __iomem *base;

		/* The SA1111 SAC region is also mapped by the CPU DAI driver,
		 * so use devm_ioremap() to avoid an exclusive region request.
		 */
		res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
		if (!res)
			return -ENXIO;
		base = devm_ioremap(&pdev->dev, res->start, resource_size(res));
		if (!base)
			return -ENOMEM;
		priv->l3_base = base;
		writeb(SACR1_L3EN, base + SA1111_SACR1);
	}

	dev_set_drvdata(&pdev->dev, priv);
	return devm_snd_soc_register_component(&pdev->dev, &uda134x_component,
					       &uda134x_dai, 1);
}

static int uda134x_platform_probe(struct platform_device *pdev)
{
	return uda134x_common_probe(pdev, false);
}

static int uda134x_gpio_platform_probe(struct platform_device *pdev)
{
	return uda134x_common_probe(pdev, true);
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

static struct platform_driver uda134x_gpio_driver = {
	.driver		= { .name = "uda134x-gpio" },
	.probe		= uda134x_gpio_platform_probe,
};

static int __init uda134x_modinit(void)
{
	int ret = platform_driver_register(&uda134x_driver);

	if (ret)
		return ret;
	return platform_driver_register(&uda134x_gpio_driver);
}
module_init(uda134x_modinit);

static void __exit uda134x_modexit(void)
{
	platform_driver_unregister(&uda134x_gpio_driver);
	platform_driver_unregister(&uda134x_driver);
}
module_exit(uda134x_modexit);

MODULE_AUTHOR("HP Jornada 720 community (2.4 original); modern port by CodeBuddy");
MODULE_DESCRIPTION("UDA1341/UDA1342 L3 codec ASoC driver");
MODULE_LICENSE("GPL");
