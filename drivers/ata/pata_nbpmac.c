// SPDX-License-Identifier: GPL-2.0
/*
 * NuBus PowerMac PATA driver
 *
 * Based on drivers/ide/nbpmacide.c by Michael Schmitz.
 */

#include <linux/ata.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irqdomain.h>
#include <linux/kernel.h>
#include <linux/libata.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <scsi/scsi_host.h>

#include <asm/nubus.h>

#define DRV_NAME		"pata_nbpmac"
#define NBPMAC_REG_SHIFT	2
#define NBPMAC_CONTROL		0x38
#define NBPMAC_IFR_OFFSET	0x9

struct pata_nbpmac_platform_data {
	bool baboon;
};

static const struct scsi_host_template pata_nbpmac_sht = {
	ATA_PIO_SHT(DRV_NAME),
};

static int pata_nbpmac_set_mode(struct ata_link *link,
				struct ata_device **unused)
{
	struct ata_device *dev;

	ata_for_each_dev(dev, link, ENABLED) {
		dev->pio_mode = dev->xfer_mode = XFER_PIO_0;
		dev->xfer_shift = ATA_SHIFT_PIO;
		dev->flags |= ATA_DFLAG_PIO;
		ata_dev_info(dev, "configured for PIO\n");
	}

	return 0;
}

static bool pata_nbpmac_irq_check(struct ata_port *ap)
{
	u8 __iomem *ifr = ap->private_data;
	u8 flag = ap->port_no ? 0x1 : 0x2;

	return in_8(ifr) & flag;
}

static void pata_nbpmac_irq_clear(struct ata_port *ap)
{
	u8 __iomem *ifr = ap->private_data;
	u8 flag = ap->port_no ? 0x1 : 0x2;
	u8 val = in_8(ifr);

	out_8(ifr, val & ~flag);
}

static struct ata_port_operations pata_nbpmac_ops = {
	.inherits	= &ata_sff_port_ops,
	.cable_detect	= ata_cable_unknown,
	.set_mode	= pata_nbpmac_set_mode,
};

static struct ata_port_operations pata_nbpmac_baboon_ops = {
	.inherits	= &ata_sff_port_ops,
	.sff_irq_check	= pata_nbpmac_irq_check,
	.sff_irq_clear	= pata_nbpmac_irq_clear,
	.cable_detect	= ata_cable_unknown,
	.set_mode	= pata_nbpmac_set_mode,
};

static void pata_nbpmac_setup_port(struct ata_port *ap, void __iomem *base)
{
	struct ata_ioports *ioaddr = &ap->ioaddr;

	ioaddr->cmd_addr	= base;
	ioaddr->data_addr	= base + (ATA_REG_DATA << NBPMAC_REG_SHIFT);
	ioaddr->error_addr	= base + (ATA_REG_ERR << NBPMAC_REG_SHIFT);
	ioaddr->feature_addr	= base + (ATA_REG_FEATURE << NBPMAC_REG_SHIFT);
	ioaddr->nsect_addr	= base + (ATA_REG_NSECT << NBPMAC_REG_SHIFT);
	ioaddr->lbal_addr	= base + (ATA_REG_LBAL << NBPMAC_REG_SHIFT);
	ioaddr->lbam_addr	= base + (ATA_REG_LBAM << NBPMAC_REG_SHIFT);
	ioaddr->lbah_addr	= base + (ATA_REG_LBAH << NBPMAC_REG_SHIFT);
	ioaddr->device_addr	= base + (ATA_REG_DEVICE << NBPMAC_REG_SHIFT);
	ioaddr->status_addr	= base + (ATA_REG_STATUS << NBPMAC_REG_SHIFT);
	ioaddr->command_addr	= base + (ATA_REG_CMD << NBPMAC_REG_SHIFT);
	ioaddr->altstatus_addr	= base + NBPMAC_CONTROL;
	ioaddr->ctl_addr	= base + NBPMAC_CONTROL;
}

static int pata_nbpmac_activate_performa(struct ata_host *host,
					 struct platform_device *pdev,
					 const unsigned int *irqs)
{
	int i, requested = 0;
	int rc;

	rc = ata_host_start(host);
	if (rc)
		return rc;

	for (i = 0; i < host->n_ports; i++) {
		rc = devm_request_irq(&pdev->dev, irqs[i], ata_sff_interrupt,
				      IRQF_SHARED, DRV_NAME, host);
		if (rc)
			break;
		requested++;
		ata_port_desc_misc(host->ports[i], irqs[i]);
	}

	if (!rc)
		rc = ata_host_register(host, &pata_nbpmac_sht);

	if (rc) {
		while (requested > 0)
			devm_free_irq(&pdev->dev, irqs[--requested], host);
		ata_host_undo_start(host);
	}

	return rc;
}

static int pata_nbpmac_probe(struct platform_device *pdev)
{
	const struct pata_nbpmac_platform_data *pdata;
	struct resource *mem_res[2], *ifr_res;
	struct ata_host *host;
	void __iomem *base[2];
	u8 __iomem *ifr = NULL;
	unsigned int irqs[2] = { 0, 0 };
	unsigned int nr_ports;
	bool use_irq = true;
	int i;

	pdata = dev_get_platdata(&pdev->dev);
	if (!pdata)
		return -EINVAL;

	for (i = 0; i < 2; i++) {
		mem_res[i] = platform_get_resource(pdev, IORESOURCE_MEM, i);
		if (!mem_res[i])
			return -EINVAL;

		base[i] = devm_ioremap(&pdev->dev, mem_res[i]->start,
				       resource_size(mem_res[i]));
		if (!base[i])
			return -ENOMEM;
	}

	nr_ports = hwreg_present(base[1]) ? 2 : 1;

	if (pdata->baboon) {
		ifr_res = platform_get_resource(pdev, IORESOURCE_MEM, 2);
		if (!ifr_res)
			return -EINVAL;

		ifr = devm_ioremap(&pdev->dev, ifr_res->start,
				   resource_size(ifr_res));
		if (!ifr)
			return -ENOMEM;
		ifr += NBPMAC_IFR_OFFSET;
	}

	for (i = 0; i < 2; i++) {
		struct resource *irq_res;

		irq_res = platform_get_resource(pdev, IORESOURCE_IRQ, i);
		if (irq_res)
			irqs[i] = irq_res->start;
	}

	if (pdata->baboon) {
		use_irq = irqs[0] > 0;
	} else {
		for (i = 0; i < nr_ports; i++) {
			if (!irqs[i]) {
				use_irq = false;
				break;
			}
		}
	}

	host = ata_host_alloc(&pdev->dev, nr_ports);
	if (!host)
		return -ENOMEM;

	for (i = 0; i < nr_ports; i++) {
		struct ata_port *ap = host->ports[i];

		if (pdata->baboon)
			ap->ops = &pata_nbpmac_baboon_ops;
		else
			ap->ops = &pata_nbpmac_ops;

		ap->pio_mask = ATA_PIO4;
		ap->flags |= ATA_FLAG_SLAVE_POSS;
		if (!use_irq)
			ap->flags |= ATA_FLAG_PIO_POLLING;

		pata_nbpmac_setup_port(ap, base[i]);

		if (pdata->baboon)
			ap->private_data = ifr;

		ata_port_desc(ap, "mmio cmd 0x%llx ctl 0x%llx",
			      (unsigned long long)mem_res[i]->start,
			      (unsigned long long)(mem_res[i]->start +
						   NBPMAC_CONTROL));
		if (!use_irq)
			ata_port_desc(ap, "no IRQ, using PIO polling");
	}

	if (!use_irq)
		return ata_host_activate(host, 0, NULL, 0, &pata_nbpmac_sht);

	if (pdata->baboon)
		return ata_host_activate(host, irqs[0], ata_sff_interrupt,
					 IRQF_SHARED, &pata_nbpmac_sht);

	return pata_nbpmac_activate_performa(host, pdev, irqs);
}

static struct platform_driver pata_nbpmac_driver = {
	.probe		= pata_nbpmac_probe,
	.remove		= ata_platform_remove_one,
	.driver		= {
		.name	= DRV_NAME,
	},
};

static struct platform_device *pata_nbpmac_pdev;

static int __init pata_nbpmac_init(void)
{
	struct pata_nbpmac_platform_data pdata = { };
	struct platform_device_info pdevinfo = { };
	struct device_node *np;
	struct resource res[4] = { };
	unsigned int nres = 0;
	int i, ret;

	if (of_machine_is_compatible("M2")) {
		pdata.baboon = true;
		np = of_find_node_by_name(NULL, "baboon");
	} else if (of_machine_is_compatible("Performa")) {
		np = of_find_node_by_name(NULL, "f108");
	} else {
		return -ENODEV;
	}

	if (!np)
		return -ENODEV;

	for (i = 0; i < 2; i++) {
		ret = of_address_to_resource(np, i, &res[nres]);
		if (ret)
			goto err_put;
		nres++;
	}

	if (pdata.baboon) {
		ret = of_address_to_resource(np, 2, &res[nres]);
		if (ret)
			goto err_put;
		nres++;
	}

	if (irq_get_default_host()) {
		int nr_irqs = pdata.baboon ? 1 : 2;

		for (i = 0; i < nr_irqs; i++) {
			unsigned int irq;

			irq = irq_of_parse_and_map(np, i);
			if (!irq)
				continue;

			res[nres].start = irq;
			res[nres].end = irq;
			res[nres].flags = IORESOURCE_IRQ;
			nres++;
		}
	}

	pdevinfo.name = DRV_NAME;
	pdevinfo.id = PLATFORM_DEVID_NONE;
	pdevinfo.fwnode = of_fwnode_handle(np);
	pdevinfo.res = res;
	pdevinfo.num_res = nres;
	pdevinfo.data = &pdata;
	pdevinfo.size_data = sizeof(pdata);

	pata_nbpmac_pdev = platform_device_register_full(&pdevinfo);
	if (IS_ERR(pata_nbpmac_pdev)) {
		ret = PTR_ERR(pata_nbpmac_pdev);
		pata_nbpmac_pdev = NULL;
		goto err_put;
	}

	of_node_put(np);

	ret = platform_driver_register(&pata_nbpmac_driver);
	if (ret) {
		platform_device_unregister(pata_nbpmac_pdev);
		pata_nbpmac_pdev = NULL;
	}

	return ret;

err_put:
	of_node_put(np);
	return ret;
}

static void __exit pata_nbpmac_exit(void)
{
	platform_driver_unregister(&pata_nbpmac_driver);
	platform_device_unregister(pata_nbpmac_pdev);
	pata_nbpmac_pdev = NULL;
}

module_init(pata_nbpmac_init);
module_exit(pata_nbpmac_exit);

MODULE_AUTHOR("Michael Schmitz");
MODULE_DESCRIPTION("NuBus PowerMac PATA driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
