// SPDX-License-Identifier: GPL-2.0-only
/*
 * NuBus PowerMac 53C94 SCSI driver for the Performa mac-esp controller
 *
 * Copyright (C) 2001 Takashi Oe <toe@users.sourceforge.net>
 *
 * Based on the nubus-pmac nbpmac_esp.c driver, which in turn was
 * heavily based on mac_esp.c by David Weis. Rebuilt on top of the
 * shared esp_scsi PIO engine.
 */

#include <linux/delay.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>

#include <asm/macio.h>

#include <scsi/scsi_host.h>

#include "esp_scsi.h"

#define DRV_MODULE_NAME		"nbpmac_esp"

#define NBPMAC_ESP_REG_SPACING	16
#define NBPMAC_ESP_REG_SIZE	0x100
#define NBPMAC_ESP_CLOCK	18750000

static void nbpmac_esp_write8(struct esp *esp, u8 val, unsigned long reg)
{
	writeb(val, esp->regs + reg * NBPMAC_ESP_REG_SPACING);
}

static u8 nbpmac_esp_read8(struct esp *esp, unsigned long reg)
{
	return readb(esp->regs + reg * NBPMAC_ESP_REG_SPACING);
}

static bool nbpmac_esp_test(struct esp *esp)
{
	nbpmac_esp_write8(esp, ESP_CMD_FLUSH, ESP_CMD);
	udelay(100);
	nbpmac_esp_write8(esp, 0x5a, ESP_FDATA);
	nbpmac_esp_write8(esp, 0xc7, ESP_FDATA);
	if ((nbpmac_esp_read8(esp, ESP_FFLAGS) & ESP_FF_FBYTES) != 2)
		return false;
	if (nbpmac_esp_read8(esp, ESP_FDATA) != 0x5a)
		return false;
	if (nbpmac_esp_read8(esp, ESP_FDATA) != 0xc7)
		return false;

	return true;
}

static int nbpmac_esp_irq_pending(struct esp *esp)
{
	return nbpmac_esp_read8(esp, ESP_STATUS) & ESP_STAT_INTR;
}

static u32 nbpmac_esp_dma_length_limit(struct esp *esp, u32 dma_addr,
				       u32 dma_len)
{
	return dma_len > 0xffff ? 0xffff : dma_len;
}

static void nbpmac_esp_reset_dma(struct esp *esp)
{
}

static void nbpmac_esp_dma_drain(struct esp *esp)
{
}

static void nbpmac_esp_dma_invalidate(struct esp *esp)
{
}

static int nbpmac_esp_dma_error(struct esp *esp)
{
	return esp->send_cmd_error;
}

static const struct esp_driver_ops nbpmac_esp_ops = {
	.esp_write8		= nbpmac_esp_write8,
	.esp_read8		= nbpmac_esp_read8,
	.irq_pending		= nbpmac_esp_irq_pending,
	.dma_length_limit	= nbpmac_esp_dma_length_limit,
	.reset_dma		= nbpmac_esp_reset_dma,
	.dma_drain		= nbpmac_esp_dma_drain,
	.dma_invalidate		= nbpmac_esp_dma_invalidate,
	.send_dma_cmd		= esp_send_pio_cmd,
	.dma_error		= nbpmac_esp_dma_error,
};

static int nbpmac_esp_probe(struct macio_dev *mdev,
			    const struct of_device_id *match)
{
	struct device *dev = &mdev->ofdev.dev;
	struct Scsi_Host *host;
	struct esp *esp;
	void __iomem *regs;
	unsigned long reglen;
	int err;

	if (macio_resource_count(mdev) < 1 || macio_irq_count(mdev) < 1) {
		dev_err(dev, "expected 1 addr and 1 intr (got %d/%d)\n",
			macio_resource_count(mdev), macio_irq_count(mdev));
		return -ENODEV;
	}

	err = macio_request_resources(mdev, DRV_MODULE_NAME);
	if (err) {
		dev_err(dev, "unable to request memory resources\n");
		return err;
	}

	reglen = macio_resource_len(mdev, 0);
	if (reglen < NBPMAC_ESP_REG_SIZE)
		reglen = NBPMAC_ESP_REG_SIZE;
	regs = ioremap(macio_resource_start(mdev, 0), reglen);
	if (!regs) {
		dev_err(dev, "ioremap failed\n");
		err = -ENOMEM;
		goto out_release;
	}

	host = scsi_host_alloc(&scsi_esp_template, sizeof(struct esp));
	if (!host) {
		err = -ENOMEM;
		goto out_unmap;
	}

	host->max_id = 8;
	host->dma_boundary = PAGE_SIZE - 1;
	host->irq = macio_irq(mdev, 0);

	esp = shost_priv(host);
	esp->host = host;
	esp->dev = dev;
	esp->regs = regs;
	esp->fifo_reg = regs + ESP_FDATA * NBPMAC_ESP_REG_SPACING;
	esp->ops = &nbpmac_esp_ops;

	if (!nbpmac_esp_test(esp)) {
		dev_err(dev, "53C94 not found\n");
		err = -ENODEV;
		goto out_put_host;
	}

	esp->command_block = kzalloc(16, GFP_KERNEL);
	if (!esp->command_block) {
		err = -ENOMEM;
		goto out_put_host;
	}
	esp->command_block_dma = (dma_addr_t)esp->command_block;

	esp->scsi_id = 7;
	host->this_id = esp->scsi_id;
	esp->scsi_id_mask = 1 << esp->scsi_id;
	esp->cfreq = NBPMAC_ESP_CLOCK;
	esp->flags = ESP_FLAG_NO_DMA_MAP | ESP_FLAG_DISABLE_SYNC;

	nbpmac_esp_write8(esp, 0, ESP_TCLOW);
	nbpmac_esp_write8(esp, 0, ESP_TCMED);

	macio_set_drvdata(mdev, esp);

	err = request_irq(host->irq, scsi_esp_intr, 0, DRV_MODULE_NAME, esp);
	if (err) {
		dev_err(dev, "can't get irq %d\n", host->irq);
		macio_set_drvdata(mdev, NULL);
		goto out_free_command_block;
	}

	err = scsi_esp_register(esp);
	if (err) {
		macio_set_drvdata(mdev, NULL);
		goto out_free_irq;
	}

	return 0;

out_free_irq:
	free_irq(host->irq, esp);
out_free_command_block:
	kfree(esp->command_block);
out_put_host:
	scsi_host_put(host);
out_unmap:
	iounmap(regs);
out_release:
	macio_release_resources(mdev);
	return err;
}

static void nbpmac_esp_remove(struct macio_dev *mdev)
{
	struct esp *esp = macio_get_drvdata(mdev);
	struct Scsi_Host *host = esp->host;

	scsi_esp_unregister(esp);
	free_irq(host->irq, esp);
	kfree(esp->command_block);
	iounmap(esp->regs);
	macio_release_resources(mdev);
	scsi_host_put(host);
}

static const struct of_device_id nbpmac_esp_match[] = {
	{ .name = "mac-esp" },
	{ }
};
MODULE_DEVICE_TABLE(of, nbpmac_esp_match);

static struct macio_driver nbpmac_esp_driver = {
	.driver = {
		.name		= DRV_MODULE_NAME,
		.owner		= THIS_MODULE,
		.of_match_table	= nbpmac_esp_match,
	},
	.probe	= nbpmac_esp_probe,
	.remove	= nbpmac_esp_remove,
};

static int __init nbpmac_esp_init(void)
{
	return macio_register_driver(&nbpmac_esp_driver);
}

static void __exit nbpmac_esp_exit(void)
{
	macio_unregister_driver(&nbpmac_esp_driver);
}

module_init(nbpmac_esp_init);
module_exit(nbpmac_esp_exit);

MODULE_DESCRIPTION("NuBus PowerMac 53C94 SCSI driver");
MODULE_AUTHOR("Takashi Oe");
MODULE_LICENSE("GPL");
