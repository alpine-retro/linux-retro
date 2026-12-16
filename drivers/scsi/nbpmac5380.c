// SPDX-License-Identifier: GPL-2.0-only
/*
 * NuBus PowerMac NCR5380 SCSI driver
 *
 * Derived from the Generic Macintosh NCR5380 driver:
 *   Copyright 1998, Michael Schmitz <mschmitz@lbl.gov>
 *   Copyright 1995, Russell King
 *
 * The nubus-pmac port was written by Takashi Oe. This version is rebuilt
 * on top of the shared NCR5380 library in 6.12, following mac_scsi.c.
 */

#include <linux/delay.h>
#include <linux/types.h>
#include <linux/module.h>
#include <linux/init.h>
#include <linux/blkdev.h>
#include <linux/interrupt.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/io.h>

#include <asm/nubus.h>

#include <scsi/scsi_host.h>

/* Definitions for the core NCR5380 driver. */

#define NCR5380_implementation_fields	int pdma_residual

#define NCR5380_read(reg)		in_8(hostdata->io + ((reg) << 4))
#define NCR5380_write(reg, value)	out_8(hostdata->io + ((reg) << 4), value)

#define NCR5380_dma_xfer_len		nbpmacscsi_dma_xfer_len
#define NCR5380_dma_recv_setup		nbpmacscsi_pread
#define NCR5380_dma_send_setup		nbpmacscsi_pwrite
#define NCR5380_dma_residual		nbpmacscsi_dma_residual

#define NCR5380_intr			nbpmacscsi_intr
#define NCR5380_queue_command		nbpmacscsi_queue_command
#define NCR5380_abort			nbpmacscsi_abort
#define NCR5380_host_reset		nbpmacscsi_host_reset
#define NCR5380_info			nbpmacscsi_info

#include "NCR5380.h"

/*
 * The NuBus PowerBooks have a pseudo-DMA port: a data byte is transferred
 * by reading/writing a single byte at the DRQ register while BASR_DRQ is
 * set. The OF "reg" property supplies the register window and the DRQ
 * window; reads use the latter plus 0x60, as in the original driver.
 */
#define DRQ_READ_OFFSET		0x60

static inline int nbpmacscsi_wait_drq(struct NCR5380_hostdata *hostdata)
{
	unsigned int n = 10000;
	unsigned char basr;

	do {
		basr = NCR5380_read(BUS_AND_STATUS_REG);
		if (!(basr & BASR_PHASE_MATCH))
			return 1;
		if (basr & BASR_IRQ)
			return -1;
		if (basr & BASR_DRQ)
			return 0;
	} while (n--);

	return -1;
}

static inline int nbpmacscsi_pread(struct NCR5380_hostdata *hostdata,
				   unsigned char *dst, int len)
{
	u8 __iomem *io = hostdata->pdma_io + DRQ_READ_OFFSET;
	unsigned char *d = dst;

	hostdata->pdma_residual = len;

	while (hostdata->pdma_residual > 0) {
		int rc = nbpmacscsi_wait_drq(hostdata);

		if (rc < 0) {
			set_host_byte(hostdata->connected, DID_ERROR);
			break;
		}
		if (rc > 0)
			break;

		*d++ = in_8(io);
		hostdata->pdma_residual--;
	}

	return 0;
}

static inline int nbpmacscsi_pwrite(struct NCR5380_hostdata *hostdata,
				    unsigned char *src, int len)
{
	u8 __iomem *io = hostdata->pdma_io;
	unsigned char *s = src;

	hostdata->pdma_residual = len;

	while (hostdata->pdma_residual > 0) {
		int rc = nbpmacscsi_wait_drq(hostdata);

		if (rc < 0) {
			set_host_byte(hostdata->connected, DID_ERROR);
			break;
		}
		if (rc > 0)
			break;

		out_8(io, *s++);
		hostdata->pdma_residual--;
	}

	return 0;
}

static int nbpmacscsi_dma_xfer_len(struct NCR5380_hostdata *hostdata,
				   struct scsi_cmnd *cmd)
{
	int resid = NCR5380_to_ncmd(cmd)->this_residual;

	if (hostdata->flags & FLAG_NO_PSEUDO_DMA || resid < 512)
		return 0;

	return resid;
}

static int nbpmacscsi_dma_residual(struct NCR5380_hostdata *hostdata)
{
	return hostdata->pdma_residual;
}

#include "NCR5380.c"

#define DRV_MODULE_NAME		"nbpmac5380"
#define PFX			DRV_MODULE_NAME ": "

static struct scsi_host_template nbpmac_scsi_template = {
	.module			= THIS_MODULE,
	.proc_name		= DRV_MODULE_NAME,
	.name			= "NuBus PowerMac NCR5380 SCSI",
	.info			= nbpmacscsi_info,
	.queuecommand		= nbpmacscsi_queue_command,
	.eh_abort_handler	= nbpmacscsi_abort,
	.eh_host_reset_handler	= nbpmacscsi_host_reset,
	.can_queue		= 16,
	.this_id		= 7,
	.sg_tablesize		= SG_ALL,
	.cmd_per_lun		= 2,
	.cmd_size		= sizeof(struct NCR5380_cmd),
	.max_sectors		= 128,
};

static struct Scsi_Host *nbpmac_scsi_host;

static int __init nbpmac_scsi_probe(void)
{
	struct Scsi_Host *instance;
	struct NCR5380_hostdata *hostdata;
	struct device_node *dp;
	void __iomem *mem;
	int irq, err;

	dp = of_find_node_by_name(NULL, "5380");
	if (!dp)
		return -ENODEV;

	if (!of_get_property(dp, "reg", NULL)) {
		pr_err(PFX "missing reg property\n");
		of_node_put(dp);
		return -ENODEV;
	}

	/*
	 * TODO: the DT node also describes a third register range and a
	 * second interrupt; neither is mapped or requested here.
	 */
	mem = of_iomap(dp, 0);
	if (!mem) {
		of_node_put(dp);
		return -ENODEV;
	}

	instance = scsi_host_alloc(&nbpmac_scsi_template,
				   sizeof(struct NCR5380_hostdata));
	if (!instance) {
		iounmap(mem);
		of_node_put(dp);
		return -ENOMEM;
	}

	hostdata = shost_priv(instance);
	hostdata->io = (u8 __iomem *)mem;
	hostdata->pdma_io = (u8 __iomem *)of_iomap(dp, 1);
	if (!hostdata->pdma_io)
		hostdata->flags |= FLAG_NO_PSEUDO_DMA;

	irq = irq_of_parse_and_map(dp, 0);
	instance->irq = irq;

	err = NCR5380_init(instance, FLAG_LATE_DMA_SETUP);
	if (err)
		goto fail_init;

	if (instance->irq) {
		err = request_irq(instance->irq, nbpmacscsi_intr, IRQF_SHARED,
				  "NCR5380", instance);
		if (err)
			goto fail_irq;
	}

	NCR5380_maybe_reset_bus(instance);

	err = scsi_add_host(instance, NULL);
	if (err)
		goto fail_host;

	nbpmac_scsi_host = instance;
	of_node_put(dp);
	scsi_scan_host(instance);
	return 0;

fail_host:
	if (instance->irq)
		free_irq(instance->irq, instance);
fail_irq:
	NCR5380_exit(instance);
fail_init:
	scsi_host_put(instance);
	iounmap(mem);
	of_node_put(dp);
	return err;
}

static void __exit nbpmac_scsi_remove(void)
{
	struct Scsi_Host *instance = nbpmac_scsi_host;

	if (!instance)
		return;

	scsi_remove_host(instance);
	if (instance->irq)
		free_irq(instance->irq, instance);
	NCR5380_exit(instance);
	scsi_host_put(instance);
}

static int __init nbpmac_scsi_init(void)
{
	return nbpmac_scsi_probe();
}

static void __exit nbpmac_scsi_done(void)
{
	nbpmac_scsi_remove();
}

module_init(nbpmac_scsi_init);
module_exit(nbpmac_scsi_done);

MODULE_DESCRIPTION("NuBus PowerMac NCR5380 SCSI driver");
MODULE_AUTHOR("Takashi Oe (nubus-pmac); rebuilt on the 6.12 NCR5380 library");
MODULE_LICENSE("GPL");
