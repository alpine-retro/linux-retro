/* SPDX-License-Identifier: GPL-2.0+
 *
 * Register definitions for the SA-1101 companion chip (HP Jornada 820).
 *
 * Transcribed from the historical SA-1101.h (Copyright (c) Peter Danielsson
 * 1999) as used by the 2.4 Jornada 820 patch.  Register offsets are relative
 * to the SA-1101 physical base (0x18000000) and are used with readl/writel on
 * the ioremap'ed window.
 */

#ifndef __MACH_SA1101_H
#define __MACH_SA1101_H

#include <mach/irqs.h>

#define SA1101_PHYS_BASE	0x18000000
#define SA1101_MAP_SIZE		SZ_4M

/* Memory map */
#define SA1101_SYSTEM_CONTROL1	0x00000400
#define SA1101_SYSTEM_CONTROL2	0x00040000
#define SA1101_SYSTEM_CONTROL3	0x00060000
#define SA1101_VIDMEM_CONTROL	0x00100000
#define SA1101_SHMEM_CONTROL1	0x00140000
#define SA1101_INTERRUPT_CONTROL 0x00160000
#define SA1101_USB_CONTROL	0x00180000
#define SA1101_PCMCIA_INTERFACE	0x001e0000
#define SA1101_GPIO_INTERFACE	0x00300000

/* System control */
#define SA1101_SKCR		0x00000000
#define SA1101_SKPCR		SA1101_SYSTEM_CONTROL1
#define SA1101_SKCDR		SA1101_SYSTEM_CONTROL2
#define SA1101_DACDR1		SA1101_SYSTEM_CONTROL3
#define SA1101_DACDR2		(SA1101_SYSTEM_CONTROL3 + 0x400)

#define SKCR_PLLEn		0x0001
#define SKCR_BCLKEn		0x0002
#define SKCR_Sleep		0x0004
#define SKCR_IRefEn		0x0008
#define SKCR_VCOON		0x0010

#define SKPCR_UCLKEn		0x01
#define SKPCR_PCLKEn		0x02
#define SKPCR_ICLKEn		0x04
#define SKPCR_VCLKEn		0x08
#define SKPCR_PICLKEn		0x10
#define SKPCR_DCLKEn		0x20
#define SKPCR_nKPADEn		0x40

#define DACDR_DACCount		0xff

/* Video memory controller */
#define SA1101_VMCCR		SA1101_VIDMEM_CONTROL

/* Shared memory controller */
#define SA1101_SMCR		SA1101_SHMEM_CONTROL1
#define SA1101_SNPR		(SA1101_SHMEM_CONTROL1 + 0x400)

#define SMCR_ArbiterBias	0x0008
#define SMCR_ColAdrBits(x)	(((x) - 8) << 0)
#define SMCR_RowAdrBits(x)	(((x) - 9) << 2)
#define SNPR_SnoopEn		(1 << 31)

/* Interrupt controller */
#define SA1101_INTENABLE0	(SA1101_INTERRUPT_CONTROL + 0x2000)
#define SA1101_INTENABLE1	(SA1101_INTERRUPT_CONTROL + 0x2400)
#define SA1101_INTPOL0		(SA1101_INTERRUPT_CONTROL + 0x3000)
#define SA1101_INTPOL1		(SA1101_INTERRUPT_CONTROL + 0x3400)
#define SA1101_INTSTATCLR0	(SA1101_INTERRUPT_CONTROL + 0x6000)
#define SA1101_INTSTATCLR1	(SA1101_INTERRUPT_CONTROL + 0x6400)

/* USB reset (clock/reset control lives in the USB block) */
#define SA1101_USBRESET		(SA1101_USB_CONTROL + 0x11c00)
#define USBReset_ForceIfReset	0x01
#define USBReset_ForceHcReset	0x02

/* PCMCIA — the Jornada 820 patch remaps these three relative to mainline */
#define SA1101_PCCR		(SA1101_PCMCIA_INTERFACE + 0x0000)
#define SA1101_PCSSR		(SA1101_PCMCIA_INTERFACE + 0x0400)
#define SA1101_PCSR		(SA1101_PCMCIA_INTERFACE + 0x0800)

#define PCSR_S0_ready		0x0001
#define PCSR_S1_ready		0x0002
#define PCSR_S0_detected	0x0004
#define PCSR_S1_detected	0x0008
#define PCSR_S0_VS1		0x0010
#define PCSR_S0_VS2		0x0020
#define PCSR_S1_VS1		0x0040
#define PCSR_S1_VS2		0x0080
#define PCSR_S0_WP		0x0100
#define PCSR_S1_WP		0x0200
#define PCSR_S0_BVD1		0x0400
#define PCSR_S0_BVD2		0x0800
#define PCSR_S1_BVD1		0x1000
#define PCSR_S1_BVD2		0x2000

#define PCCR_S0_VPP0		0x0001
#define PCCR_S0_VPP1		0x0002
#define PCCR_S0_VCC0		0x0004
#define PCCR_S0_VCC1		0x0008
#define PCCR_S1_VPP0		0x0010
#define PCCR_S1_VPP1		0x0020
#define PCCR_S1_VCC0		0x0040
#define PCCR_S1_VCC1		0x0080
#define PCCR_S0_reset		0x0100
#define PCCR_S1_reset		0x0200
#define PCCR_S0_float		0x0400
#define PCCR_S1_float		0x0800

/* General purpose I/O */
#define SA1101_PADRR		(SA1101_GPIO_INTERFACE + 0x0000)
#define SA1101_PBDRR		(SA1101_GPIO_INTERFACE + 0x0400)

/* 64 chained interrupt sources, cascaded from SA-1100 GPIO14.
 * These are hardware IRQ numbers (0..63) within the SA-1101 irqdomain;
 * Linux virtual IRQs are allocated with irq_create_mapping().
 */
#define IRQ_SA1101_NR		64

#define IRQ_SA1101_GPAIN0		0
#define IRQ_SA1101_GPAIN7		7
#define IRQ_SA1101_KPYIN7		23
#define IRQ_SA1101_KPYIN8		32
#define IRQ_SA1101_USBRESUME		63

#define IRQ_SA1101_S0_READY_NIREQ	57
#define IRQ_SA1101_S1_READY_NIREQ	58
#define IRQ_SA1101_S0_CDVALID		59
#define IRQ_SA1101_S1_CDVALID		60
#define IRQ_SA1101_S0_BVD1_STSCHG	61
#define IRQ_SA1101_S1_BVD1_STSCHG	62

#define SA1101_IRQMASK_LO(irq)	(1 << (irq))
#define SA1101_IRQMASK_HI(irq)	(1 << ((irq) - 32))

struct sa1101_data {
	void __iomem		*base;
	struct irq_domain	*domain;
	int			parent_irq;
};

struct sa1101_data *sa1101_init(unsigned long phys_base, int parent_irq);
struct sa1101_data *sa1101_get(void);
void sa1101_exit(struct sa1101_data *sd);
void sa1101_wake(struct sa1101_data *sd);
u32 sa1101_pcmcia_status(struct sa1101_data *sd);
void sa1101_pcmcia_configure(struct sa1101_data *sd, u32 clear, u32 set);
void sa1101_set_dac(struct sa1101_data *sd, unsigned int contrast,
		    unsigned int brightness);

#endif /* __MACH_SA1101_H */
