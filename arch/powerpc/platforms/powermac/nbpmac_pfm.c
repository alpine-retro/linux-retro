/*
 * Interrupt handling routines for Performa 5/6200.
 * These routines are roughly based on arch/ppc/kernel/pmac_pic.c
 * which, I believe, was written mainly by Paul Mackerras.
 *
 * Performa 5/6200's hardware is convoluted and this code wouldn't have
 * existed without hardware information decoded for MkLinux by
 * David Gatwood.
 *
 * Copyright (C) 2001 Takashi Oe (toe@users.sourceforge.net)
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version
 * 2 of the License, or (at your option) any later version.
 *
 */

/*

	via1 (0 - 7)
	------------
	00| slot1
	01|
	02| via cuda
	03|
	04|
	05|
	06|
	07|

	via2
	------------------
	08| scsi1
	09| slot2
	10|
	11| scsi0
	12| audio out
	13|
	14|
	15|

	slot1
	------------------
	16|
	17|
	18|
	19|
	20|
	21|
	22|
	23| scc A

	slot2
	------------------
	24| nubus0
	25|
	26|
	27|
	28|
	29| pds
	30| f108
	31|

	f108 (0 - 6)
	---------------
	32|
	33|
	34| IR
	35| CC
	36| ATA1
	37| ATA0
	38| vbl
	39|
	39|
	40 possible irq sources

*/

#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/irqdomain.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/spinlock.h>

#include <asm/io.h>
#include <asm/machdep.h>
#include <asm/prom.h>

#include "nbpmac.h"

struct pfm_irq_hw {
	u8 __iomem *icr1;
	u8 __iomem *icr2;
	u8 __iomem *via1_flag;
	u8 __iomem *via1_ena;
	u8 __iomem *via1_pcr;
	u8 __iomem *slt1_flag;
	u8 __iomem *via2_flag;
	u8 __iomem *via2_ena;
	u8 __iomem *slt2_flag;
	u8 __iomem *f108_flag;
	u16 __iomem *f108_ack;
};

#define PFM_MAX_IRQS	40

#define VIA1_DEV	0x04
#define VIA1_SLOT	0x01
#define VIA2_SLOT	0x02
#define SLOT2_DEV	0x61
#define AMIC_SET	0x80
#define AMIC_CLR	0x00
#define AMIC_MASK(a)	((a) & 0x7f)
#define PFM_F108_MASK	0x7c

static struct pfm_irq_hw pfm_irq;
static struct irq_domain *pmac_pfm_host;
static DEFINE_SPINLOCK(pfm_lock);

static u8 __iomem *serial;
static u8 __iomem *scsi;

/* Software enable masks for the cascaded slot and f108 inputs. */
static u8 slot1_enabled;
static u8 slot2_enabled;
static u8 f108_enabled;

static u8 pfm_via1_pending(void)
{
	u8 ena = AMIC_MASK(in_8(pfm_irq.via1_ena));
	u8 pend = AMIC_MASK(in_8(pfm_irq.via1_flag));

	return pend & ena;
}

static u8 pfm_via2_pending(void)
{
	u8 ena = AMIC_MASK(in_8(pfm_irq.via2_ena));
	u8 pend = AMIC_MASK(in_8(pfm_irq.via2_flag)) & ena;

	out_8(serial, 3);
	if ((ena & 0x08) && (in_8(scsi) & 0x80))
		pend |= 0x08;
	return pend;
}

static u8 pfm_slot1_pending(void)
{
	u8 pend = ~in_8(pfm_irq.slt1_flag);
	u8 scc;

	out_8(serial, 3);
	scc = in_8(serial);
	if (scc & 0x3f)
		pend |= 0x80;
	return pend & 0x80 & slot1_enabled;
}

static u8 pfm_slot2_pending(void)
{
	u8 pend = AMIC_MASK(~in_8(pfm_irq.slt2_flag));

	return pend & SLOT2_DEV & slot2_enabled;
}

static u8 pfm_f108_raw_pending(void)
{
	u8 pend = in_8(pfm_irq.f108_flag);

	pend &= ~((~pend & 0x3) << 2);
	return pend & PFM_F108_MASK;
}

static u8 pfm_f108_pending(void)
{
	return pfm_f108_raw_pending() & f108_enabled;
}

static void pfm_f108_ack(u8 bits)
{
	bits &= PFM_F108_MASK;
	if (bits) {
		out_be16(pfm_irq.f108_ack, bits);
		out_be16(pfm_irq.f108_ack, 0);
	}
}

static void pfm_clear_slot1_cascade(void)
{
	if ((in_8(pfm_irq.via1_flag) & VIA1_SLOT) && !pfm_slot1_pending())
		out_8(pfm_irq.via1_flag, VIA1_SLOT);
}

static void pfm_clear_slot2_cascade(void)
{
	if ((in_8(pfm_irq.via2_flag) & VIA2_SLOT) &&
	    !pfm_slot2_pending() && !pfm_f108_pending())
		out_8(pfm_irq.via2_flag, VIA2_SLOT);
}

static void pfm_clear_cascade(unsigned int hw)
{
	if ((hw >> 3) == 2)
		pfm_clear_slot1_cascade();
	else if ((hw >> 3) == 3 || (hw >> 3) == 4)
		pfm_clear_slot2_cascade();
}

static void pfm_hw_set_enable(unsigned int hw, bool enable)
{
	u8 bit = 1U << (hw & 7);

	switch (hw >> 3) {
	case 0:
		out_8(pfm_irq.via1_ena, (enable ? AMIC_SET : AMIC_CLR) | bit);
		break;
	case 1:
		out_8(pfm_irq.via2_ena, (enable ? AMIC_SET : AMIC_CLR) | bit);
		break;
	case 2:
		if (enable) {
			slot1_enabled |= bit;
			out_8(pfm_irq.via1_ena, AMIC_SET | VIA1_SLOT);
		} else {
			slot1_enabled &= ~bit;
			if (!slot1_enabled)
				out_8(pfm_irq.via1_ena, AMIC_CLR | VIA1_SLOT);
		}
		break;
	case 3:
		if (enable) {
			slot2_enabled |= bit;
			out_8(pfm_irq.via2_ena, AMIC_SET | VIA2_SLOT);
		} else {
			slot2_enabled &= ~bit;
			if (!(slot2_enabled | f108_enabled))
				out_8(pfm_irq.via2_ena, AMIC_CLR | VIA2_SLOT);
		}
		break;
	case 4:
		if (enable) {
			f108_enabled |= bit;
			out_8(pfm_irq.via2_ena, AMIC_SET | VIA2_SLOT);
		} else {
			f108_enabled &= ~bit;
			if (!(slot2_enabled | f108_enabled))
				out_8(pfm_irq.via2_ena, AMIC_CLR | VIA2_SLOT);
		}
		break;
	default:
		break;
	}
}

static void pfm_hw_ack(unsigned int hw)
{
	switch (hw >> 3) {
	case 0:
		out_8(pfm_irq.via1_flag, 1U << (hw & 7));
		break;
	case 1:
		out_8(pfm_irq.via2_flag, 1U << (hw & 7));
		break;
	case 4:
		pfm_f108_ack(1U << (hw & 7));
		break;
	default:
		break;
	}
}

static void pfm_irq_mask(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pfm_lock, flags);
	pfm_hw_set_enable(hw, false);
	pfm_clear_cascade(hw);
	spin_unlock_irqrestore(&pfm_lock, flags);
}

static void pfm_irq_unmask(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pfm_lock, flags);
	pfm_hw_set_enable(hw, true);
	pfm_clear_cascade(hw);
	spin_unlock_irqrestore(&pfm_lock, flags);
}

static void pfm_irq_ack(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pfm_lock, flags);
	pfm_hw_ack(hw);
	spin_unlock_irqrestore(&pfm_lock, flags);
}

static void pfm_irq_mask_ack(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pfm_lock, flags);
	pfm_hw_set_enable(hw, false);
	pfm_hw_ack(hw);
	pfm_clear_cascade(hw);
	spin_unlock_irqrestore(&pfm_lock, flags);
}

static unsigned int pfm_irq_startup(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pfm_lock, flags);
	pfm_hw_set_enable(hw, true);
	pfm_clear_cascade(hw);
	spin_unlock_irqrestore(&pfm_lock, flags);

	return 0;
}

static void pfm_irq_shutdown(struct irq_data *d)
{
	pfm_irq_mask(d);
}

static int pfm_irq_retrigger(struct irq_data *d)
{
	return 0;
}

static struct irq_chip pmac_pfm = {
	.name		= "Performa",
	.irq_startup	= pfm_irq_startup,
	.irq_shutdown	= pfm_irq_shutdown,
	.irq_enable	= pfm_irq_unmask,
	.irq_disable	= pfm_irq_mask,
	.irq_unmask	= pfm_irq_unmask,
	.irq_mask	= pfm_irq_mask,
	.irq_ack	= pfm_irq_ack,
	.irq_mask_ack	= pfm_irq_mask_ack,
	.irq_retrigger	= pfm_irq_retrigger,
};

static int pmac_pfm_host_match(struct irq_domain *h, struct device_node *node,
			       enum irq_domain_bus_token bus_token)
{
	/* We match all, we don't always have a node anyway. */
	return 1;
}

static int pmac_pfm_host_map(struct irq_domain *h, unsigned int virq,
			     irq_hw_number_t hw)
{
	if (hw >= PFM_MAX_IRQS)
		return -EINVAL;

	irq_set_chip_and_handler(virq, &pmac_pfm, handle_edge_irq);
	return 0;
}

static int pmac_pfm_host_xlate(struct irq_domain *h, struct device_node *ct,
			       const u32 *intspec, unsigned int intsize,
			       irq_hw_number_t *out_hwirq,
			       unsigned int *out_type)
{
	if (intsize == 0)
		return -EINVAL;

	*out_type = IRQ_TYPE_NONE;
	*out_hwirq = intspec[0];
	return 0;
}

static const struct irq_domain_ops pmac_pfm_host_ops = {
	.match = pmac_pfm_host_match,
	.map = pmac_pfm_host_map,
	.xlate = pmac_pfm_host_xlate,
};

static unsigned int pfm_get_irq(void)
{
	unsigned long flags;
	unsigned int hw = 0;
	u8 pend;

	spin_lock_irqsave(&pfm_lock, flags);

	pend = pfm_via1_pending();
	if (pend & VIA1_DEV)
		hw = 2;

	if (!hw) {
		pend = pfm_via2_pending();
		if (pend & 0x10)
			hw = 12;
		else if (pend & 0x08)
			hw = 11;
		else if (pend & 0x01)
			hw = 8;
	}

	if (!hw) {
		pend = pfm_f108_raw_pending();
		if (pend) {
			if (pend & ~f108_enabled)
				pfm_f108_ack(pend & ~f108_enabled);
			pend &= f108_enabled;
		}
		if (pend & 0x20)
			hw = 37;
		else if (pend & 0x10)
			hw = 36;
		else if (pend & 0x08)
			hw = 35;
		else if (pend & 0x04)
			hw = 34;
	}

	if (!hw && pfm_slot1_pending())
		hw = 23;

	if (!hw) {
		pend = pfm_slot2_pending();
		if (pend & 0x20)
			hw = 29;
		else if (pend & 0x01)
			hw = 24;
	}

	if (!hw) {
		pfm_clear_slot1_cascade();
		pfm_clear_slot2_cascade();
	}

	spin_unlock_irqrestore(&pfm_lock, flags);

	if (!hw)
		return 0;
	return irq_linear_revmap(pmac_pfm_host, hw);
}

void __init pmac_pfm_init(void)
{
	struct device_node *irqctrler;
	const u32 *reg;
	void __iomem *maps[10];
	u8 __iomem *f108_map;
	int len, i, j;

	irqctrler = of_find_node_by_name(NULL, "performa-intr");
	if (!irqctrler)
		panic("Failed to obtain Performa irq addresses/interrupts\n");

	reg = of_get_property(irqctrler, "reg", &len);
	if (!reg || len < 20 * sizeof(u32)) {
		of_node_put(irqctrler);
		panic("Invalid Performa irq register property\n");
	}

	for (i = 0; i < 9; i++)
		maps[i] = ioremap((phys_addr_t)reg[i * 2], reg[i * 2 + 1]);
	f108_map = ioremap((phys_addr_t)(reg[18] & ~3), reg[19]);
	maps[9] = f108_map;

	for (i = 0; i < 10; i++) {
		if (maps[i])
			continue;
		for (j = 0; j < 10; j++) {
			if (maps[j])
				iounmap(maps[j]);
		}
		of_node_put(irqctrler);
		panic("Failed to map Performa irq registers\n");
	}

	pfm_irq.icr1 = maps[0];
	pfm_irq.icr2 = maps[1];
	pfm_irq.via1_flag = maps[2];
	pfm_irq.via1_ena = maps[3];
	pfm_irq.via1_pcr = maps[4];
	pfm_irq.slt1_flag = maps[5];
	pfm_irq.via2_flag = maps[6];
	pfm_irq.via2_ena = maps[7];
	pfm_irq.slt2_flag = maps[8];
	pfm_irq.f108_ack = (u16 __iomem *)f108_map;
	pfm_irq.f108_flag = f108_map + 1;

	serial = (u8 __iomem *)ioremap(0x50f0c002, 0x10);
	scsi = (u8 __iomem *)ioremap(0x50f10040, 0x10);
	if (!serial || !scsi) {
		if (serial)
			iounmap(serial);
		if (scsi)
			iounmap(scsi);
		for (i = 0; i < 10; i++)
			iounmap(maps[i]);
		of_node_put(irqctrler);
		panic("Failed to map Performa serial/SCSI registers\n");
	}

	spin_lock_init(&pfm_lock);

	pmac_pfm_host = irq_domain_add_linear(irqctrler, PFM_MAX_IRQS,
					      &pmac_pfm_host_ops, NULL);
	BUG_ON(pmac_pfm_host == NULL);
	irq_set_default_host(pmac_pfm_host);

	of_node_put(irqctrler);

	/* Disable all interrupts. */
	out_be32((u32 __iomem *)pfm_irq.icr1, 1);
	in_8(pfm_irq.icr1);
	out_8(pfm_irq.icr1, 1);
	in_8(pfm_irq.icr1);
	out_8(pfm_irq.icr2, 7);
	in_8(pfm_irq.icr2);

	out_8(pfm_irq.via1_pcr, 0);
	out_8(pfm_irq.via1_ena, 0x7f);
	out_8(pfm_irq.via1_flag, 0x7f);
	out_8(pfm_irq.via2_ena, 0x7f);
	out_8(pfm_irq.via2_flag, 0x7f);

	out_8(pfm_irq.f108_flag, 3);
	out_8(pfm_irq.f108_flag, 0xfc);

	slot1_enabled = slot2_enabled = f108_enabled = 0;

	ppc_md.get_irq = pfm_get_irq;

	pr_info("System has %d possible interrupts\n", PFM_MAX_IRQS);
}
