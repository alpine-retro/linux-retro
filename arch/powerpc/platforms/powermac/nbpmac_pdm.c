/*
 * Interrupt handling for PDM NuBus Power Macs.
 *
 * Based on the MkLinux PDM interrupt implementation
 * (osfmk/src/mach_kernel/ppc/POWERMAC/interrupt_pdm.c) and the
 * modernized M2 interrupt controller in nbpmac_m2.c.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version
 * 2 of the License, or (at your option) any later version.
 */

#include <linux/align.h>
#include <linux/bitmap.h>
#include <linux/export.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/irqdomain.h>
#include <linux/memblock.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/spinlock.h>

#include <asm/cacheflush.h>
#include <asm/io.h>
#include <asm/machdep.h>
#include <asm/page.h>
#include <asm/pgtable.h>
#include <asm/prom.h>
#include <asm/synch.h>

#include "nbpmac.h"

/*
 * Flat interrupt numbering used by the device tree:
 *
 *   0 -  7 : PDM ICR bits (2 = SCC, 3 = Ethernet, 5 = NMI)
 *   8 - 14 : VIA1 bits 0-6 (10 = CUDA)
 *  16 - 22 : VIA2 bits 0-6 (17 is the slot cascade)
 *  24 - 30 : slot bits 0-6 (26-29 = NuBus, 30 = VBL)
 *  32 - 38 : DMA bits 0-6
 *  40 - 41 : audio DMA in/out
 */

#define PDM_MAX_IRQS		42
#define PDM_BITS_MASK		0x7f
#define PDM_VIA_SET		0x80
#define PDM_ACK			0x80

#define PDM_VIA1_BASE		8
#define PDM_VIA2_BASE		16
#define PDM_SLOT_BASE		24
#define PDM_DMA_BASE		32
#define PDM_AUDIO_IN		40
#define PDM_AUDIO_OUT		41

#define PDM_VIA2_SLOT_BIT	0x02
#define PDM_SLOT_VBL_BIT	0x40

#define PDM_ICR_VIA1		0x01
#define PDM_ICR_VIA2		0x02
#define PDM_ICR_SCC		0x04
#define PDM_ICR_ENET		0x08
#define PDM_ICR_DMA		0x10
#define PDM_ICR_NMI		0x20

struct pdm_irq_hw {
	u8 __iomem *icr;
	u8 __iomem *via1_ifr;
	u8 __iomem *via1_ier;
	u8 __iomem *via1_pcr;
	u8 __iomem *via2_ifr;
	u8 __iomem *via2_ier;
	u8 __iomem *slot_ifr;
	u8 __iomem *slot_ier;
	u8 __iomem *dma_ifr;
	u8 __iomem *dma_audio;
};

static struct pdm_irq_hw pdm_irq;
static struct irq_domain *pmac_pdm_host;
static DEFINE_SPINLOCK(pdm_lock);
static unsigned long pdm_enabled[BITS_TO_LONGS(PDM_MAX_IRQS)];

static phys_addr_t pdm_dma_phys;
static void __iomem *pdm_dma_virt;

phys_addr_t nbpmac_pdm_dma_phys(void)
{
	return pdm_dma_phys;
}

void __iomem *nbpmac_pdm_dma_virt(void)
{
	return pdm_dma_virt;
}
EXPORT_SYMBOL_GPL(nbpmac_pdm_dma_phys);
EXPORT_SYMBOL_GPL(nbpmac_pdm_dma_virt);

void __init nbpmac_pdm_dma_alloc(void)
{
	phys_addr_t phys, limit;
	unsigned long va, size = NBPMAC_PDM_DMA_SIZE;

	if (!of_machine_is_compatible("PDM") || pdm_dma_phys)
		return;

	limit = memblock_get_current_limit();
	if (limit < size) {
		pr_warn("PDM: no low memory for AMIC DMA buffer\n");
		return;
	}

	phys = memblock_phys_alloc_range(size, size, 0, limit);
	if (!phys) {
		pr_warn("PDM: failed to allocate AMIC DMA buffer\n");
		return;
	}

	flush_dcache_range((unsigned long)__va(phys),
			   (unsigned long)__va(phys) + size);

	va = ALIGN_DOWN(ioremap_bot - size - PAGE_SIZE, PAGE_SIZE);
	if (early_ioremap_range(va, phys, size, PAGE_KERNEL_NCG)) {
		pr_warn("PDM: failed to map AMIC DMA buffer\n");
		return;
	}

	ioremap_bot = va;
	pdm_dma_phys = phys;
	pdm_dma_virt = (void __iomem *)va;

	pr_info("PDM: AMIC DMA buffer at 0x%llx\n",
		(unsigned long long)phys);
}

static u8 pdm_enabled_mask(unsigned int base)
{
	u8 mask = 0;
	unsigned int i;

	for (i = 0; i < 7; i++) {
		if (test_bit(base + i, pdm_enabled))
			mask |= 1U << i;
	}
	return mask;
}

static bool pdm_is_slot_irq(unsigned int hw)
{
	return hw >= PDM_SLOT_BASE && hw < PDM_SLOT_BASE + 7;
}

static void pdm_hw_set_enable(unsigned int hw, bool enable)
{
	u8 bit;

	if (hw >= PDM_VIA1_BASE && hw < PDM_VIA1_BASE + 7) {
		bit = 1U << (hw - PDM_VIA1_BASE);
		out_8(pdm_irq.via1_ier, enable ? (PDM_VIA_SET | bit) : bit);
	} else if (hw >= PDM_VIA2_BASE && hw < PDM_VIA2_BASE + 7) {
		bit = 1U << (hw - PDM_VIA2_BASE);
		out_8(pdm_irq.via2_ier, enable ? (PDM_VIA_SET | bit) : bit);
	} else if (pdm_is_slot_irq(hw)) {
		bit = 1U << (hw - PDM_SLOT_BASE);
		if (enable) {
			out_8(pdm_irq.slot_ier, PDM_VIA_SET | bit);
			out_8(pdm_irq.via2_ier,
			      PDM_VIA_SET | PDM_VIA2_SLOT_BIT);
		} else {
			out_8(pdm_irq.slot_ier, bit);
			if (!pdm_enabled_mask(PDM_SLOT_BASE))
				out_8(pdm_irq.via2_ier, PDM_VIA2_SLOT_BIT);
		}
	}
}

static void pdm_hw_ack(unsigned int hw)
{
	if (hw >= PDM_VIA1_BASE && hw < PDM_VIA1_BASE + 7) {
		out_8(pdm_irq.via1_ifr, 1U << (hw - PDM_VIA1_BASE));
	} else if (hw >= PDM_VIA2_BASE && hw < PDM_VIA2_BASE + 7) {
		out_8(pdm_irq.via2_ifr, 1U << (hw - PDM_VIA2_BASE));
	} else if (hw == PDM_SLOT_BASE + 6) {
		out_8(pdm_irq.slot_ifr, PDM_SLOT_VBL_BIT);
	}
}

static void pdm_clear_slot_cascade(void)
{
	u8 pending = (~in_8(pdm_irq.slot_ifr)) &
		     (in_8(pdm_irq.slot_ier) & PDM_BITS_MASK) &
		     pdm_enabled_mask(PDM_SLOT_BASE);

	if (!pending && (in_8(pdm_irq.via2_ifr) & PDM_VIA2_SLOT_BIT))
		out_8(pdm_irq.via2_ifr, PDM_VIA2_SLOT_BIT);
}

static void pdm_irq_mask(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pdm_lock, flags);
	clear_bit(hw, pdm_enabled);
	pdm_hw_set_enable(hw, false);
	if (pdm_is_slot_irq(hw))
		pdm_clear_slot_cascade();
	spin_unlock_irqrestore(&pdm_lock, flags);
}

static void pdm_irq_unmask(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pdm_lock, flags);
	set_bit(hw, pdm_enabled);
	pdm_hw_set_enable(hw, true);
	if (pdm_is_slot_irq(hw))
		pdm_clear_slot_cascade();
	spin_unlock_irqrestore(&pdm_lock, flags);
}

static void pdm_irq_ack(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pdm_lock, flags);
	pdm_hw_ack(hw);
	spin_unlock_irqrestore(&pdm_lock, flags);
}

static void pdm_irq_mask_ack(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pdm_lock, flags);
	clear_bit(hw, pdm_enabled);
	pdm_hw_set_enable(hw, false);
	pdm_hw_ack(hw);
	if (pdm_is_slot_irq(hw))
		pdm_clear_slot_cascade();
	spin_unlock_irqrestore(&pdm_lock, flags);
}

static unsigned int pdm_irq_startup(struct irq_data *d)
{
	unsigned long flags;
	unsigned int hw = irqd_to_hwirq(d);

	spin_lock_irqsave(&pdm_lock, flags);
	if (!irqd_is_level_type(d))
		pdm_hw_ack(hw);
	set_bit(hw, pdm_enabled);
	pdm_hw_set_enable(hw, true);
	if (pdm_is_slot_irq(hw))
		pdm_clear_slot_cascade();
	spin_unlock_irqrestore(&pdm_lock, flags);

	return 0;
}

static void pdm_irq_shutdown(struct irq_data *d)
{
	pdm_irq_mask(d);
}

static int pdm_irq_retrigger(struct irq_data *d)
{
	return 0;
}

static struct irq_chip pmac_pdm = {
	.name		= "PDM",
	.irq_startup	= pdm_irq_startup,
	.irq_shutdown	= pdm_irq_shutdown,
	.irq_enable	= pdm_irq_unmask,
	.irq_disable	= pdm_irq_mask,
	.irq_unmask	= pdm_irq_unmask,
	.irq_mask	= pdm_irq_mask,
	.irq_ack	= pdm_irq_ack,
	.irq_mask_ack	= pdm_irq_mask_ack,
	.irq_retrigger	= pdm_irq_retrigger,
};

static int pmac_pdm_host_match(struct irq_domain *h, struct device_node *node,
			       enum irq_domain_bus_token bus_token)
{
	/* Oldworld IRQ parsing gives us no device node. */
	return 1;
}

static int pmac_pdm_host_map(struct irq_domain *h, unsigned int virq,
			     irq_hw_number_t hw)
{
	if (hw >= PDM_MAX_IRQS)
		return -EINVAL;

	irq_set_chip_and_handler(virq, &pmac_pdm,
				 hw <= 7 ? handle_edge_irq : handle_level_irq);
	return 0;
}

static int pmac_pdm_host_xlate(struct irq_domain *h, struct device_node *ct,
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

static const struct irq_domain_ops pmac_pdm_host_ops = {
	.match	= pmac_pdm_host_match,
	.map	= pmac_pdm_host_map,
	.xlate	= pmac_pdm_host_xlate,
};

static unsigned int pdm_get_irq(void)
{
	unsigned long flags;
	unsigned int hw = 0;
	u8 icr, pend;
	int i;

	spin_lock_irqsave(&pdm_lock, flags);

	icr = in_8(pdm_irq.icr) & PDM_BITS_MASK;

	if ((icr & PDM_ICR_VIA1) && !hw) {
		pend = in_8(pdm_irq.via1_ifr) &
		       in_8(pdm_irq.via1_ier) & PDM_BITS_MASK;
		pend &= pdm_enabled_mask(PDM_VIA1_BASE);
		for (i = 0; i < 7; i++) {
			if (pend & (1U << i)) {
				hw = PDM_VIA1_BASE + i;
				break;
			}
		}
	}

	if ((icr & PDM_ICR_VIA2) && !hw) {
		pend = in_8(pdm_irq.via2_ifr) &
		       in_8(pdm_irq.via2_ier) & PDM_BITS_MASK;

		for (i = 0; i < 7; i++) {
			if (!(pend & (1U << i)))
				continue;
			if (i == 1) {
				u8 slot_pend = (~in_8(pdm_irq.slot_ifr)) &
					       (in_8(pdm_irq.slot_ier) &
						PDM_BITS_MASK);
				int j;

				slot_pend &= pdm_enabled_mask(PDM_SLOT_BASE);
				for (j = 0; j < 7; j++) {
					if (slot_pend & (1U << j)) {
						hw = PDM_SLOT_BASE + j;
						break;
					}
				}
				if (!hw)
					pdm_clear_slot_cascade();
			} else if (test_bit(PDM_VIA2_BASE + i,
					    pdm_enabled)) {
				hw = PDM_VIA2_BASE + i;
			}
			if (hw)
				break;
		}
	}

	if ((icr & PDM_ICR_SCC) && !hw && test_bit(2, pdm_enabled))
		hw = 2;

	if ((icr & PDM_ICR_ENET) && !hw && test_bit(3, pdm_enabled))
		hw = 3;

	if ((icr & PDM_ICR_DMA) && !hw) {
		pend = in_8(pdm_irq.dma_audio) & 0x03;
		for (i = 0; i < 2; i++) {
			if ((pend & (1U << i)) &&
			    test_bit(PDM_AUDIO_IN + i, pdm_enabled)) {
				hw = PDM_AUDIO_IN + i;
				break;
			}
		}
		if (!hw) {
			pend = in_8(pdm_irq.dma_ifr) & PDM_BITS_MASK;
			pend &= pdm_enabled_mask(PDM_DMA_BASE);
			for (i = 0; i < 7; i++) {
				if (pend & (1U << i)) {
					hw = PDM_DMA_BASE + i;
					break;
				}
			}
		}
	}

	if ((icr & PDM_ICR_NMI) && !hw && test_bit(5, pdm_enabled))
		hw = 5;

	if (!hw) {
		pdm_clear_slot_cascade();
	}

	out_8(pdm_irq.icr, PDM_ACK);

	spin_unlock_irqrestore(&pdm_lock, flags);

	if (!hw)
		return 0;
	return irq_linear_revmap(pmac_pdm_host, hw);
}

static void __init pdm_amic_dma_init(void)
{
	struct device_node *np;
	const u32 *reg;
	u8 __iomem *ctrl;
	u32 addr;
	int len;

	if (!pdm_dma_phys) {
		pr_warn("PDM: AMIC DMA buffer unavailable, DMA disabled\n");
		return;
	}

	np = of_find_node_by_name(NULL, "amic-dma");
	if (!np) {
		pr_warn("PDM: no amic-dma node\n");
		return;
	}
	reg = of_get_property(np, "reg", &len);
	if (!reg || len < 2 * sizeof(u32)) {
		pr_warn("PDM: invalid amic-dma reg property\n");
		of_node_put(np);
		return;
	}

	ctrl = ioremap((phys_addr_t)reg[0], 0x10);
	of_node_put(np);
	if (!ctrl) {
		pr_warn("PDM: failed to map amic-dma register\n");
		return;
	}

	addr = (u32)pdm_dma_phys;
	out_8(ctrl + 0, addr >> 24);
	out_8(ctrl + 1, addr >> 16);
	out_8(ctrl + 2, addr >> 8);
	out_8(ctrl + 3, addr);
	eieio();
	iounmap(ctrl);

	np = of_find_node_by_name(NULL, "mace-amic");
	if (!np)
		return;
	reg = of_get_property(np, "reg", &len);
	if (!reg || len < 4 * sizeof(u32)) {
		pr_warn("PDM: invalid mace-amic reg property\n");
		of_node_put(np);
		return;
	}

	ctrl = ioremap((phys_addr_t)reg[2] + 0x408, 0x10);
	of_node_put(np);
	if (!ctrl) {
		pr_warn("PDM: failed to map MACE RxDMA reset register\n");
		return;
	}

	out_8(ctrl, 1);
	eieio();
	iounmap(ctrl);
}

void __init pmac_pdm_init(void)
{
	struct device_node *irqctrler;
	const u32 *reg;
	void __iomem *maps[10];
	int len, i, j;

	irqctrler = of_find_node_by_name(NULL, "amic");
	if (!irqctrler)
		panic("Failed to obtain PDM irq addresses/interrupts\n");

	reg = of_get_property(irqctrler, "reg", &len);
	if (!reg || len < 20 * sizeof(u32)) {
		of_node_put(irqctrler);
		panic("Invalid PDM irq register property\n");
	}

	for (i = 0; i < 10; i++)
		maps[i] = ioremap((phys_addr_t)reg[i * 2], reg[i * 2 + 1]);

	for (i = 0; i < 10; i++) {
		if (maps[i])
			continue;
		for (j = 0; j < 10; j++) {
			if (maps[j])
				iounmap(maps[j]);
		}
		of_node_put(irqctrler);
		panic("Failed to map PDM irq registers\n");
	}

	pdm_irq.icr = maps[0];
	pdm_irq.via1_ifr = maps[1];
	pdm_irq.via1_ier = maps[2];
	pdm_irq.via1_pcr = maps[3];
	pdm_irq.via2_ifr = maps[4];
	pdm_irq.via2_ier = maps[5];
	pdm_irq.slot_ifr = maps[6];
	pdm_irq.slot_ier = maps[7];
	pdm_irq.dma_ifr = maps[8];
	pdm_irq.dma_audio = maps[9];

	spin_lock_init(&pdm_lock);
	bitmap_zero(pdm_enabled, PDM_MAX_IRQS);

	ppc_md.get_irq = pdm_get_irq;

	pmac_pdm_host = irq_domain_add_linear(irqctrler, PDM_MAX_IRQS,
					      &pmac_pdm_host_ops, NULL);
	BUG_ON(pmac_pdm_host == NULL);
	irq_set_default_host(pmac_pdm_host);

	of_node_put(irqctrler);

	/* Disable all interrupts and clear any pending state. */
	out_8(pdm_irq.icr, PDM_ACK);
	out_8(pdm_irq.via1_pcr, 0x00);
	out_8(pdm_irq.via1_ier, PDM_BITS_MASK);
	out_8(pdm_irq.via1_ifr, PDM_BITS_MASK);
	out_8(pdm_irq.via2_ier, PDM_BITS_MASK);
	out_8(pdm_irq.via2_ifr, PDM_BITS_MASK);
	out_8(pdm_irq.slot_ier, PDM_BITS_MASK);
	out_8(pdm_irq.slot_ifr, PDM_BITS_MASK);

	pdm_amic_dma_init();
}
