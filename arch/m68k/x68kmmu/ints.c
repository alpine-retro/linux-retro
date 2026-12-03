// SPDX-License-Identifier: GPL-2.0
/*
 * ints.c - Sharp X68030 (MMU) interrupt controller support
 *
 * Copyright 2026 Yuichi Nakamura (@yunkya2)
 */

#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/irq.h>

#include <asm/io.h>
#include <asm/irq.h>
#include <asm/machdep.h>
#include <asm/traps.h>
#include <asm/x68k.h>

static inline u8 mfp_readb(unsigned int reg)
{
	return readb((void __iomem *)(X68K_MFP_BASE + reg));
}

static inline void mfp_writeb(u8 val, unsigned int reg)
{
	writeb(val, (void __iomem *)(X68K_MFP_BASE + reg));
}

static void intc_mfp_irq_unmask(struct irq_data *d)
{
	unsigned int ch = d->irq - IRQ_USER;
	unsigned int ier = ch < 8 ? X68K_MFP_IERB : X68K_MFP_IERA;
	unsigned int imr = ch < 8 ? X68K_MFP_IMRB : X68K_MFP_IMRA;

	mfp_writeb(mfp_readb(ier) | (1 << (ch & 7)), ier);
	mfp_writeb(mfp_readb(imr) | (1 << (ch & 7)), imr);
}

static void intc_mfp_irq_mask(struct irq_data *d)
{
	unsigned int ch = d->irq - IRQ_USER;
	unsigned int ier = ch < 8 ? X68K_MFP_IERB : X68K_MFP_IERA;
	unsigned int imr = ch < 8 ? X68K_MFP_IMRB : X68K_MFP_IMRA;

	mfp_writeb(mfp_readb(ier) | (1 << (ch & 7)), ier);
	mfp_writeb(mfp_readb(imr) & ~(1 << (ch & 7)), imr);
}

static unsigned int intc_mfp_irq_startup(struct irq_data *d)
{
	m68k_irq_startup(d);
	intc_mfp_irq_unmask(d);
	return 0;
}

static void intc_mfp_irq_shutdown(struct irq_data *d)
{
	intc_mfp_irq_mask(d);
	m68k_irq_shutdown(d);
}

static struct irq_chip intc_mfp_irq = {
	.name		= "X68K-MFP",
	.irq_startup	= intc_mfp_irq_startup,
	.irq_shutdown	= intc_mfp_irq_shutdown,
	.irq_mask	= intc_mfp_irq_mask,
	.irq_unmask	= intc_mfp_irq_unmask,
};

void __init x68kmmu_init_IRQ(void)
{
	/*
	 * Mask every MFP source; drivers unmask their channel from
	 * request_irq().  Human68k leaves Timer C running at 1kHz, so
	 * only its IMR bit needs restoring in the timer startup.
	 */
	mfp_writeb(0, X68K_MFP_IERA);
	mfp_writeb(0, X68K_MFP_IERB);
	mfp_writeb(0, X68K_MFP_IMRA);
	mfp_writeb(0, X68K_MFP_IMRB);

	/* Vector base $40 with automatic EOI, as set up by Human68k */
	mfp_writeb(0x40, X68K_MFP_VR);

	m68k_setup_user_interrupt(VEC_USER, 16);
	m68k_setup_irq_controller(&intc_mfp_irq, handle_level_irq,
				  IRQ_USER, 16);
}
