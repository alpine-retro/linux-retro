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
#include <linux/notifier.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <scsi/scsi_host.h>

#include <asm/mediabay.h>
#include <asm/nubus.h>

#define DRV_NAME		"pata_nbpmac"
#define NBPMAC_REG_SHIFT	2
#define NBPMAC_CONTROL		0x38

struct pata_nbpmac_platform_data {
	bool baboon;
};

struct pata_nbpmac_port_irq {
	struct ata_port *ap;
};

struct pata_nbpmac_priv {
	struct ata_host *host;
	unsigned int irqs[2];
	int nr_irq;
	bool mediabay;
#ifdef CONFIG_PMAC_MEDIABAY
	struct notifier_block mb_nb;
	bool mb_registered;
#endif
	struct pata_nbpmac_port_irq port_irq[2];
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

static struct ata_port_operations pata_nbpmac_ops = {
	.inherits	= &ata_sff_port_ops,
	.cable_detect	= ata_cable_unknown,
	.set_mode	= pata_nbpmac_set_mode,
};

static int pata_nbpmac_bay_prereset(struct ata_link *link,
				    unsigned long deadline)
{
#ifdef CONFIG_PMAC_MEDIABAY
	if (media_bay_content() != MB_CD)
		return -ENOENT;
#endif
	return ata_sff_prereset(link, deadline);
}

static struct ata_port_operations pata_nbpmac_bay_ops = {
	.inherits	= &pata_nbpmac_ops,
	.prereset	= pata_nbpmac_bay_prereset,
};

#ifdef CONFIG_PMAC_MEDIABAY
static int pata_nbpmac_media_bay_event(struct notifier_block *nb,
				       unsigned long event, void *data)
{
	struct pata_nbpmac_priv *priv =
		container_of(nb, struct pata_nbpmac_priv, mb_nb);
	struct ata_port *ap = priv->host->ports[1];
	struct ata_eh_info *ehi;
	struct ata_device *dev;
	unsigned long flags;

	spin_lock_irqsave(ap->lock, flags);
	ehi = &ap->link.eh_info;
	if (event == MB_CD) {
		ata_ehi_push_desc(ehi, "mediabay plug");
		ata_ehi_hotplugged(ehi);
		ata_port_freeze(ap);
	} else {
		ata_ehi_push_desc(ehi, "mediabay unplug");
		ata_for_each_dev(dev, &ap->link, ALL)
			dev->flags |= ATA_DFLAG_DETACH;
		ata_port_abort(ap);
	}
	spin_unlock_irqrestore(ap->lock, flags);

	return NOTIFY_OK;
}
#endif

static irqreturn_t pata_nbpmac_interrupt(int irq, void *dev_id)
{
	struct pata_nbpmac_port_irq *port_irq = dev_id;
	struct ata_port *ap = port_irq->ap;
	struct ata_queued_cmd *qc;
	unsigned long flags;
	unsigned int handled = 0;

	spin_lock_irqsave(&ap->host->lock, flags);
	qc = ata_qc_from_tag(ap, ap->link.active_tag);
	if (qc && !(qc->tf.flags & ATA_TFLAG_POLLING))
		handled = ata_sff_port_intr(ap, qc);
	spin_unlock_irqrestore(&ap->host->lock, flags);

	return IRQ_RETVAL(handled);
}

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

static int pata_nbpmac_activate(struct ata_host *host,
				struct platform_device *pdev,
				struct pata_nbpmac_priv *priv,
				bool use_irq)
{
	int i, requested = 0;
	int rc;

	rc = ata_host_start(host);
	if (rc)
		return rc;

	if (use_irq) {
		for (i = 0; i < host->n_ports; i++) {
			priv->port_irq[i].ap = host->ports[i];
			rc = devm_request_irq(&pdev->dev, priv->irqs[i],
					      pata_nbpmac_interrupt,
					      IRQF_SHARED, DRV_NAME,
					      &priv->port_irq[i]);
			if (rc)
				goto err_free_irq;
			requested++;
			ata_port_desc_misc(host->ports[i], priv->irqs[i]);
		}
		priv->nr_irq = requested;
	}

#ifdef CONFIG_PMAC_MEDIABAY
	if (priv->mediabay) {
		priv->mb_nb.notifier_call = pata_nbpmac_media_bay_event;
		rc = media_bay_register_notifier(&priv->mb_nb);
		if (rc)
			goto err_free_irq;
		priv->mb_registered = true;
	}
#endif

	rc = ata_host_register(host, &pata_nbpmac_sht);
	if (rc) {
#ifdef CONFIG_PMAC_MEDIABAY
		if (priv->mb_registered) {
			media_bay_unregister_notifier(&priv->mb_nb);
			priv->mb_registered = false;
		}
#endif
		goto err_free_irq;
	}

#ifdef CONFIG_PMAC_MEDIABAY
	if (priv->mb_registered && media_bay_content() == MB_CD)
		pata_nbpmac_media_bay_event(&priv->mb_nb, MB_CD, NULL);
#endif

	return 0;

err_free_irq:
	while (requested > 0) {
		requested--;
		devm_free_irq(&pdev->dev, priv->irqs[requested],
			      &priv->port_irq[requested]);
	}
	priv->nr_irq = 0;
	ata_host_undo_start(host);
	return rc;
}

static int pata_nbpmac_probe(struct platform_device *pdev)
{
	const struct pata_nbpmac_platform_data *pdata;
	struct pata_nbpmac_priv *priv;
	struct resource *mem_res[2];
	struct ata_host *host;
	void __iomem *base[2];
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

	if (pdata->baboon)
		nr_ports = 2;
	else
		nr_ports = hwreg_present(base[1]) ? 2 : 1;

	for (i = 0; i < 2; i++) {
		struct resource *irq_res;

		irq_res = platform_get_resource(pdev, IORESOURCE_IRQ, i);
		if (irq_res)
			irqs[i] = irq_res->start;
	}

	for (i = 0; i < nr_ports; i++) {
		if (!irqs[i]) {
			use_irq = false;
			break;
		}
	}

	host = ata_host_alloc(&pdev->dev, nr_ports);
	if (!host)
		return -ENOMEM;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;
	priv->host = host;
	priv->mediabay = pdata->baboon;
	for (i = 0; i < 2; i++)
		priv->irqs[i] = irqs[i];
	host->private_data = priv;

	for (i = 0; i < nr_ports; i++) {
		struct ata_port *ap = host->ports[i];

		if (pdata->baboon && i == 1)
			ap->ops = &pata_nbpmac_bay_ops;
		else
			ap->ops = &pata_nbpmac_ops;

		ap->pio_mask = ATA_PIO4;
		ap->flags |= ATA_FLAG_SLAVE_POSS;
		if (!use_irq)
			ap->flags |= ATA_FLAG_PIO_POLLING;

		pata_nbpmac_setup_port(ap, base[i]);

		ata_port_desc(ap, "mmio cmd 0x%llx ctl 0x%llx",
			      (unsigned long long)mem_res[i]->start,
			      (unsigned long long)(mem_res[i]->start +
						   NBPMAC_CONTROL));
		if (!use_irq)
			ata_port_desc(ap, "no IRQ, using PIO polling");
	}

	return pata_nbpmac_activate(host, pdev, priv, use_irq);
}

static void pata_nbpmac_remove(struct platform_device *pdev)
{
	struct ata_host *host = dev_get_drvdata(&pdev->dev);
	struct pata_nbpmac_priv *priv;
	int i;

	if (!host)
		return;
	priv = host->private_data;
	if (!priv) {
		ata_host_detach(host);
		return;
	}
#ifdef CONFIG_PMAC_MEDIABAY
	if (priv->mb_registered) {
		media_bay_unregister_notifier(&priv->mb_nb);
		priv->mb_registered = false;
	}
#endif
	for (i = 0; i < priv->nr_irq; i++)
		devm_free_irq(&pdev->dev, priv->irqs[i], &priv->port_irq[i]);
	priv->nr_irq = 0;
	host->private_data = NULL;
	ata_host_detach(host);
}

static struct platform_driver pata_nbpmac_driver = {
	.probe		= pata_nbpmac_probe,
	.remove		= pata_nbpmac_remove,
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
	struct resource res[3] = { };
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

	if (irq_get_default_host()) {
		for (i = 0; i < 2; i++) {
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
