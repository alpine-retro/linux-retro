// SPDX-License-Identifier: GPL-2.0+
/*
 * SA-1101 companion chip support (HP Jornada 820).
 *
 * Ported from the 2.4 Jornada 820 driver (Copyright (C) 2004 George Almasi),
 * modelled after sa1111.c.  The original
 * used the global irq_desc array; this uses a linear irqdomain chained from
 * SA-1100 GPIO14.
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/slab.h>

#include <mach/hardware.h>
#include <mach/irqs.h>
#include <mach/sa1101.h>

static struct sa1101_data *sa1101;

struct sa1101_data *sa1101_get(void)
{
	return sa1101;
}
EXPORT_SYMBOL_GPL(sa1101_get);

static void sa1101_irq_mask(struct irq_data *d)
{
	struct sa1101_data *sd = irq_data_get_irq_chip_data(d);
	unsigned int hw = d->hwirq;

	if (hw < 32)
		writel(readl(sd->base + SA1101_INTENABLE0) &
		       ~SA1101_IRQMASK_LO(hw), sd->base + SA1101_INTENABLE0);
	else
		writel(readl(sd->base + SA1101_INTENABLE1) &
		       ~SA1101_IRQMASK_HI(hw), sd->base + SA1101_INTENABLE1);
}

static void sa1101_irq_unmask(struct irq_data *d)
{
	struct sa1101_data *sd = irq_data_get_irq_chip_data(d);
	unsigned int hw = d->hwirq;

	if (hw < 32)
		writel(readl(sd->base + SA1101_INTENABLE0) |
		       SA1101_IRQMASK_LO(hw), sd->base + SA1101_INTENABLE0);
	else
		writel(readl(sd->base + SA1101_INTENABLE1) |
		       SA1101_IRQMASK_HI(hw), sd->base + SA1101_INTENABLE1);
}

static void sa1101_irq_ack(struct irq_data *d)
{
	struct sa1101_data *sd = irq_data_get_irq_chip_data(d);
	unsigned int hw = d->hwirq;

	/* The SA-1101 clears an interrupt by writing its bit to STATCLR. */
	if (hw < 32)
		writel(SA1101_IRQMASK_LO(hw), sd->base + SA1101_INTSTATCLR0);
	else
		writel(SA1101_IRQMASK_HI(hw), sd->base + SA1101_INTSTATCLR1);
}

static struct irq_chip sa1101_irq_chip = {
	.name		= "SA-1101",
	.irq_mask	= sa1101_irq_mask,
	.irq_unmask	= sa1101_irq_unmask,
	.irq_ack	= sa1101_irq_ack,
};

static int sa1101_irq_map(struct irq_domain *domain, unsigned int virq,
			  irq_hw_number_t hwirq)
{
	irq_set_chip_and_handler(virq, &sa1101_irq_chip, handle_level_irq);
	irq_set_chip_data(virq, domain->host_data);
	irq_set_probe(virq);
	return 0;
}

static const struct irq_domain_ops sa1101_irq_domain_ops = {
	.map	= sa1101_irq_map,
};

static void sa1101_chained_irq(struct irq_desc *desc)
{
	struct sa1101_data *sd = irq_desc_get_handler_data(desc);
	unsigned long stat0, stat1;
	unsigned int hw;

	stat0 = readl(sd->base + SA1101_INTSTATCLR0);
	stat1 = readl(sd->base + SA1101_INTSTATCLR1);

	for_each_set_bit(hw, &stat0, 32)
		generic_handle_domain_irq(sd->domain, hw);
	for_each_set_bit(hw, &stat1, 32)
		generic_handle_domain_irq(sd->domain, hw + 32);

	if (stat0 || stat1)
		desc->irq_data.chip->irq_ack(&desc->irq_data);
}

/* Wake the SA-1101 from reset and program its clocks, as the WinCE loader did. */
void sa1101_wake(struct sa1101_data *sd)
{
	void __iomem *base = sd->base;

	writel(SKCR_VCOON | SKCR_PLLEn | SKCR_IRefEn, base + SA1101_SKCR);
	mdelay(100);
	writel(readl(base + SA1101_SKCR) | SKCR_BCLKEn, base + SA1101_SKCR);
	udelay(100);

	writel(readl(base + SA1101_SNPR) & ~SNPR_SnoopEn, base + SA1101_SNPR);

	writel(readl(base + SA1101_SKPCR) &
	       ~(SKPCR_UCLKEn | SKPCR_VCLKEn | SKPCR_PICLKEn), base + SA1101_SKPCR);
	writel(readl(base + SA1101_SKPCR) |
	       (SKPCR_PCLKEn | SKPCR_ICLKEn | SKPCR_nKPADEn | SKPCR_DCLKEn),
	       base + SA1101_SKPCR);

	writel(0x30000027, base + SA1101_SKCDR);
	writel(0x100, base + SA1101_VMCCR);
	writel(SMCR_ColAdrBits(10) | SMCR_RowAdrBits(12) | SMCR_ArbiterBias,
	       base + SA1101_SMCR);
	writel(0x1e, base + SA1101_SMCR);

	writel(readl(base + SA1101_USBRESET) |
	       (USBReset_ForceIfReset | USBReset_ForceHcReset),
	       base + SA1101_USBRESET);
}
EXPORT_SYMBOL_GPL(sa1101_wake);

u32 sa1101_pcmcia_status(struct sa1101_data *sd)
{
	return readl(sd->base + SA1101_PCSR);
}
EXPORT_SYMBOL_GPL(sa1101_pcmcia_status);

void sa1101_pcmcia_configure(struct sa1101_data *sd, u32 clear, u32 set)
{
	u32 val = readl(sd->base + SA1101_PCCR);

	val &= ~clear;
	val |= set;
	writel(val, sd->base + SA1101_PCCR);
}
EXPORT_SYMBOL_GPL(sa1101_pcmcia_configure);

void sa1101_set_dac(struct sa1101_data *sd, unsigned int contrast,
		    unsigned int brightness)
{
	writel(contrast & DACDR_DACCount, sd->base + SA1101_DACDR1);
	writel(brightness & DACDR_DACCount, sd->base + SA1101_DACDR2);
}
EXPORT_SYMBOL_GPL(sa1101_set_dac);

struct sa1101_data * __init sa1101_init(unsigned long phys_base, int parent_irq)
{
	struct sa1101_data *sd;

	sd = kzalloc(sizeof(*sd), GFP_KERNEL);
	if (!sd)
		return ERR_PTR(-ENOMEM);

	sd->base = ioremap(phys_base, SA1101_MAP_SIZE);
	if (!sd->base) {
		kfree(sd);
		return ERR_PTR(-ENOMEM);
	}

	/* Disable all interrupt sources and clear pending state. */
	writel(0, sd->base + SA1101_INTENABLE0);
	writel(0, sd->base + SA1101_INTENABLE1);
	writel(0, sd->base + SA1101_INTPOL0);
	/* Errata: S0/S1 ready interrupts must be rising edge. */
	writel(SA1101_IRQMASK_HI(IRQ_SA1101_S0_READY_NIREQ) |
	       SA1101_IRQMASK_HI(IRQ_SA1101_S1_READY_NIREQ),
	       sd->base + SA1101_INTPOL1);
	writel(~0, sd->base + SA1101_INTSTATCLR0);
	writel(~0, sd->base + SA1101_INTSTATCLR1);

	sd->parent_irq = parent_irq;
	sd->domain = irq_domain_add_linear(NULL, IRQ_SA1101_NR,
					   &sa1101_irq_domain_ops, sd);
	if (!sd->domain) {
		iounmap(sd->base);
		kfree(sd);
		return ERR_PTR(-ENOMEM);
	}

	irq_set_chained_handler_and_data(parent_irq, sa1101_chained_irq, sd);
	sa1101 = sd;
	pr_info("SA-1101: %d chained IRQs from parent %d\n",
		IRQ_SA1101_NR, parent_irq);

	return sd;
}

void sa1101_exit(struct sa1101_data *sd)
{
	if (!sd)
		return;
	irq_set_chained_handler_and_data(sd->parent_irq, NULL, NULL);
	irq_domain_remove(sd->domain);
	iounmap(sd->base);
	kfree(sd);
}
