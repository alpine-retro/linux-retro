// SPDX-License-Identifier: GPL-2.0+
/*
 * ASoC CPU DAI and PIO PCM driver for the SA1111 Serial Audio Controller
 * (SAC) found on the HP Jornada 720.  The SAC is an I2S master and its data
 * is moved through the 16x32-bit SADR FIFO.
 *
 * The 2.4 driver used sa1111_sac_request_dma(); mainline has no SA1111 SAC
 * DMA channel (drivers/dma/sa11x0-dma.c only exposes the SA1100-internal
 * "ssp" and "ir" channels), so this port uses a hrtimer to service the FIFO
 * in PIO mode.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/hrtimer.h>
#include <linux/uio.h>

#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>

#include <asm/hardware/sa1111.h>

#define SA11X0_I2S_RATES	SNDRV_PCM_RATE_8000_48000
#define SA11X0_I2S_FORMATS	(SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_U16_LE)

/* Service the FIFO every 100 microseconds. */
#define SA11X0_PCM_PERIOD_NS	100000

struct sa11x0_i2s_priv {
	void __iomem		*base;
	struct hrtimer		timer;
	ktime_t			timer_interval;
	struct snd_pcm_substream *substream;
	unsigned int		sysclk;
	unsigned int		fmt;
	unsigned int		rate;
	unsigned int		channels;
	snd_pcm_uframes_t	pointer;
	snd_pcm_uframes_t	period_frames;
	unsigned long		last_period_pos;
	bool			playback;
	bool			running;
};

static inline unsigned int sa11x0_sac_read(struct sa11x0_i2s_priv *priv,
					   unsigned int reg)
{
	return readl(priv->base + reg);
}

static inline void sa11x0_sac_write(struct sa11x0_i2s_priv *priv,
				    unsigned int reg, unsigned int val)
{
	writel(val, priv->base + reg);
}

/* Software reset of the serial audio controller. */
static void sa11x0_sac_reset(struct sa11x0_i2s_priv *priv)
{
	sa11x0_sac_write(priv, SA1111_SACR0, SACR0_RST);
	udelay(10);
	sa11x0_sac_write(priv, SA1111_SACR0, 0);
}

/* -------------------------------------------------------------------------- */
/* PIO PCM								      */
/* -------------------------------------------------------------------------- */

static int sa11x0_pcm_hw_params(struct snd_pcm_substream *substream,
				struct snd_pcm_hw_params *params,
				struct snd_soc_dai *dai)
{
	struct snd_soc_component *component = dai->component;
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(component);

	priv->rate = params_rate(params);
	priv->channels = params_channels(params);
	priv->period_frames = params_period_size(params);
	priv->playback = substream->stream == SNDRV_PCM_STREAM_PLAYBACK;

	/* Program the bit clock divider (384 fs for the common rates). */
	if (priv->sysclk && priv->rate)
		sa11x0_sac_write(priv, SA1111_SACR2,
				 priv->sysclk / (384 * priv->rate) - 1);
	return 0;
}

static int sa11x0_pcm_prepare(struct snd_soc_component *component,
			      struct snd_pcm_substream *substream)
{
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(component);

	priv->pointer = 0;
	priv->last_period_pos = 0;
	sa11x0_sac_reset(priv);
	/* SACR1: I2S mode, L3 interface enabled, normal polarity. */
	sa11x0_sac_write(priv, SA1111_SACR1, SACR1_L3EN);
	return 0;
}

static int sa11x0_pcm_trigger(struct snd_soc_component *component,
			      struct snd_pcm_substream *substream, int cmd)
{
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(component);
	unsigned int val;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		priv->substream = substream;
		priv->running = true;
		val = sa11x0_sac_read(priv, SA1111_SACR0);
		sa11x0_sac_write(priv, SA1111_SACR0, val | SACR0_ENB);
		hrtimer_start(&priv->timer, priv->timer_interval,
			      HRTIMER_MODE_REL);
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		priv->running = false;
		hrtimer_cancel(&priv->timer);
		val = sa11x0_sac_read(priv, SA1111_SACR0);
		sa11x0_sac_write(priv, SA1111_SACR0, val & ~SACR0_ENB);
		priv->substream = NULL;
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static snd_pcm_uframes_t sa11x0_pcm_pointer(struct snd_soc_component *component,
					    struct snd_pcm_substream *substream)
{
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(component);

	return priv->pointer;
}

static int sa11x0_pcm_copy(struct snd_soc_component *component,
			   struct snd_pcm_substream *substream, int channel,
			   unsigned long hwoff, struct iov_iter *iter,
			   unsigned long bytes)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	char *dma_ptr = runtime->dma_area + hwoff;

	if (substream->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		if (copy_from_iter(dma_ptr, bytes, iter) != bytes)
			return -EFAULT;
	} else {
		if (copy_to_iter(dma_ptr, bytes, iter) != bytes)
			return -EFAULT;
	}
	return bytes;
}

static int sa11x0_pcm_construct(struct snd_soc_component *component,
				struct snd_soc_pcm_runtime *rtd)
{
	snd_pcm_set_managed_buffer_all(rtd->pcm, SNDRV_DMA_TYPE_DEV,
				       rtd->card->snd_card->dev,
				       64 * 1024, 64 * 1024);
	return 0;
}

static enum hrtimer_restart sa11x0_pcm_timer(struct hrtimer *timer)
{
	struct sa11x0_i2s_priv *priv = container_of(timer, struct sa11x0_i2s_priv,
						   timer);
	struct snd_pcm_substream *substream = priv->substream;
	struct snd_pcm_runtime *runtime;
	unsigned int status, frame_bytes, words;

	if (!priv->running || !substream)
		return HRTIMER_NORESTART;

	runtime = substream->runtime;
	frame_bytes = priv->channels * 2; /* 16-bit samples */
	status = sa11x0_sac_read(priv, SA1111_SASR0);

	if (priv->playback) {
		words = 0;
		while ((status & SASR0_TNF) && words++ < 16) {
			unsigned long offset =
				(priv->pointer % runtime->buffer_size) * frame_bytes;
			u16 sample = *(u16 *)(runtime->dma_area + offset);

			sa11x0_sac_write(priv, SA1111_SADR, sample);
			priv->pointer++;
			status = sa11x0_sac_read(priv, SA1111_SASR0);
		}
	} else {
		words = 0;
		while ((status & SASR0_RNE) && words++ < 16) {
			unsigned long offset =
				(priv->pointer % runtime->buffer_size) * frame_bytes;
			u16 sample = sa11x0_sac_read(priv, SA1111_SADR);
			*(u16 *)(runtime->dma_area + offset) = sample;
			priv->pointer++;
			status = sa11x0_sac_read(priv, SA1111_SASR0);
		}
	}

	if (priv->pointer - priv->last_period_pos >= priv->period_frames) {
		priv->last_period_pos = priv->pointer;
		snd_pcm_period_elapsed(substream);
	}

	hrtimer_forward_now(timer, priv->timer_interval);
	return HRTIMER_RESTART;
}

/* -------------------------------------------------------------------------- */
/* CPU DAI								      */
/* -------------------------------------------------------------------------- */

static int sa11x0_i2s_set_fmt(struct snd_soc_dai *dai, unsigned int fmt)
{
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(dai->component);

	switch (fmt & SND_SOC_DAIFMT_FORMAT_MASK) {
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

static int sa11x0_i2s_set_sysclk(struct snd_soc_dai *dai, int clk_id,
				unsigned int freq, int dir)
{
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(dai->component);

	priv->sysclk = freq;
	return 0;
}

static int sa11x0_i2s_startup(struct snd_pcm_substream *substream,
			      struct snd_soc_dai *dai)
{
	struct sa11x0_i2s_priv *priv = snd_soc_component_get_drvdata(dai->component);

	sa11x0_sac_reset(priv);
	return 0;
}

static const struct snd_soc_dai_ops sa11x0_i2s_dai_ops = {
	.set_fmt	= sa11x0_i2s_set_fmt,
	.set_sysclk	= sa11x0_i2s_set_sysclk,
	.startup	= sa11x0_i2s_startup,
	.hw_params	= sa11x0_pcm_hw_params,
};

static struct snd_soc_dai_driver sa11x0_i2s_dai = {
	.name		= "sa1111-i2s",
	.playback	= {
		.stream_name	= "I2S Playback",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= SA11X0_I2S_RATES,
		.formats	= SA11X0_I2S_FORMATS,
	},
	.capture	= {
		.stream_name	= "I2S Capture",
		.channels_min	= 1,
		.channels_max	= 2,
		.rates		= SA11X0_I2S_RATES,
		.formats	= SA11X0_I2S_FORMATS,
	},
	.ops		= &sa11x0_i2s_dai_ops,
};

static const struct snd_soc_component_driver sa11x0_i2s_component = {
	.name			= "sa1111-i2s",
	.pcm_construct		= sa11x0_pcm_construct,
	.open			= NULL,
	.prepare		= sa11x0_pcm_prepare,
	.trigger		= sa11x0_pcm_trigger,
	.pointer		= sa11x0_pcm_pointer,
	.copy			= sa11x0_pcm_copy,
	.legacy_dai_naming	= 1,
};

static int sa11x0_i2s_probe(struct platform_device *pdev)
{
	struct sa11x0_i2s_priv *priv;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(priv->base))
		return PTR_ERR(priv->base);

	priv->timer_interval = ns_to_ktime(SA11X0_PCM_PERIOD_NS);
	hrtimer_init(&priv->timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	priv->timer.function = sa11x0_pcm_timer;

	dev_set_drvdata(&pdev->dev, priv);
	return devm_snd_soc_register_component(&pdev->dev, &sa11x0_i2s_component,
					       &sa11x0_i2s_dai, 1);
}

static const struct of_device_id sa11x0_i2s_dt_ids[] = {
	{ .compatible = "thumb,sa1111-sac" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, sa11x0_i2s_dt_ids);

static struct platform_driver sa11x0_i2s_driver = {
	.driver		= {
		.name		= "sa1111-i2s",
		.of_match_table	= sa11x0_i2s_dt_ids,
	},
	.probe		= sa11x0_i2s_probe,
};
module_platform_driver(sa11x0_i2s_driver);

MODULE_AUTHOR("HP Jornada 720 community (2.4 original); modern port by CodeBuddy");
MODULE_DESCRIPTION("SA1111 SAC I2S CPU DAI and PIO PCM driver");
MODULE_LICENSE("GPL");
