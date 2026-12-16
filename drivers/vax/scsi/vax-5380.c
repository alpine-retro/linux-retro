// SPDX-License-Identifier: GPL-2.0
/*
 * NCR 53C80 SCSI controller on the VAXstation and MicroVAX 3100 family.
 *
 * The chip is an NCR 5380 wired to the VAXstation system bus, so the
 * eight registers sit four bytes apart in the bus address space and the
 * driver can use the generic 5380 core in drivers/scsi to talk to it.
 * Transfers are done by polling the chip: the DMA engine of the 3100
 * needs the disk data buffer and the scattered transfer list that go
 * with it, which none of the 5380 code knows about, and the machines
 * this runs on are slow enough that programmed I/O is not the bottleneck.
 *
 * Copyright 2000, 2004 Kenn Humborg <kenn@linux.ie>
 */

#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>

#include <scsi/scsi_host.h>

#include <asm/bus/vsbus.h>

/* The registers are four bytes apart on the VAXstation bus */
#define NCR5380_read(reg)		\
	readb((void __iomem *)(hostdata->base + ((reg) << 2)))
#define NCR5380_write(reg, value)	\
	writeb(value, (void __iomem *)(hostdata->base + ((reg) << 2)))

#define NCR5380_dma_xfer_len		NCR5380_dma_xfer_none
#define NCR5380_dma_recv_setup		NCR5380_dma_setup_none
#define NCR5380_dma_send_setup		NCR5380_dma_setup_none
#define NCR5380_dma_residual		NCR5380_dma_residual_none

#define NCR5380_implementation_fields	/* none */

#include "../../scsi/NCR5380.h"
#include "../../scsi/NCR5380.c"

#define VAX_5380_NAME	"vax-5380"

/* The adapter is SCSI ID 6 on the machines that have it */
#define VAX_5380_ID	6

static const struct scsi_host_template vax_5380_template = {
	.module			= THIS_MODULE,
	.proc_name		= VAX_5380_NAME,
	.name			= "VAXstation 3100 SCSI",
	.info			= NCR5380_info,
	.queuecommand		= NCR5380_queue_command,
	.eh_abort_handler	= NCR5380_abort,
	.eh_host_reset_handler	= NCR5380_host_reset,
	.can_queue		= 32,
	.this_id		= VAX_5380_ID,
	.sg_tablesize		= SG_ALL,
	.cmd_per_lun		= 2,
	.dma_boundary		= PAGE_SIZE - 1,
	.cmd_size		= sizeof(struct NCR5380_cmd),
};

static int vax_5380_probe(struct vsbus_device *vsbus_dev)
{
	struct Scsi_Host *shost;
	struct NCR5380_hostdata *hostdata;
	void __iomem *regs;
	int error;

	regs = ioremap(vsbus_dev->phys_base, 0x20);
	if (!regs)
		return -ENOMEM;

	shost = scsi_host_alloc(&vax_5380_template,
				sizeof(struct NCR5380_hostdata));
	if (!shost) {
		error = -ENOMEM;
		goto out_unmap;
	}

	hostdata = shost_priv(shost);
	hostdata->base = (unsigned long)regs;

	shost->irq = vsbus_irqindex_to_irq(vsbus_dev->vsbus_irq);

	error = NCR5380_init(shost, 0);
	if (error)
		goto out_host_put;

	/*
	 * The interrupt is shared by all the devices behind the adapter,
	 * so the core gets it and works out what to do from the chip.
	 */
	error = vsbus_request_irq(vsbus_dev->vsbus_irq, NCR5380_intr, 0,
				  VAX_5380_NAME, shost);
	if (error) {
		pr_err("vax-5380: unable to get irq %d\n", shost->irq);
		goto out_exit;
	}

	NCR5380_maybe_reset_bus(shost);

	dev_set_drvdata(&vsbus_dev->dev, shost);

	error = scsi_add_host(shost, &vsbus_dev->dev);
	if (error)
		goto out_free_irq;

	scsi_scan_host(shost);

	return 0;

out_free_irq:
	vsbus_free_irq(vsbus_dev->vsbus_irq);
out_exit:
	NCR5380_exit(shost);
out_host_put:
	scsi_host_put(shost);
out_unmap:
	iounmap(regs);
	return error;
}

static void vax_5380_remove(struct vsbus_device *vsbus_dev)
{
	struct Scsi_Host *shost = dev_get_drvdata(&vsbus_dev->dev);
	struct NCR5380_hostdata *hostdata = shost_priv(shost);

	scsi_remove_host(shost);
	vsbus_free_irq(vsbus_dev->vsbus_irq);
	NCR5380_exit(shost);
	iounmap((void __iomem *)hostdata->base);
	scsi_host_put(shost);
}

static struct vsbus_driver vax_5380_driver = {
	.probe	= vax_5380_probe,
	.remove	= vax_5380_remove,
	.drv	= {
		.name	= VAX_5380_NAME,
	},
};

static int __init vax_5380_init(void)
{
	return vsbus_register_driver(&vax_5380_driver);
}

static void __exit vax_5380_exit(void)
{
	vsbus_unregister_driver(&vax_5380_driver);
}

module_init(vax_5380_init);
module_exit(vax_5380_exit);

MODULE_AUTHOR("Kenn Humborg");
MODULE_DESCRIPTION("NCR 53C80 SCSI driver for the VAXstation 3100");
MODULE_LICENSE("GPL");
