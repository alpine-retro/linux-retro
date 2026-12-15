/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_I8259_H
#define _ASM_X86_I8259_H

#include <linux/delay.h>
#include <asm/io.h>

extern unsigned int cached_irq_mask;

#define __byte(x, y)		(((unsigned char *)&(y))[x])
#define cached_master_mask	(__byte(0, cached_irq_mask))
#define cached_slave_mask	(__byte(1, cached_irq_mask))

/* i8259A PIC registers */
#if defined(CONFIG_X86_PC9800)
/* PC-9800: both 8259s at 0x00/0x02 and 0x08/0x0a, slave cascades into IR7. */
#define PIC_MASTER_CMD		0x00
#define PIC_MASTER_IMR		0x02
#define PIC_SLAVE_CMD		0x08
#define PIC_SLAVE_IMR		0x0a
#define PIC_MASTER_ISR		PIC_MASTER_CMD
#define PIC_MASTER_POLL		PIC_MASTER_ISR
#define PIC_MASTER_OCW3		PIC_MASTER_ISR
#define PIC_CASCADE_IR		7
#define MASTER_ICW4_DEFAULT	0x1d
#define SLAVE_ICW4_DEFAULT	0x09
#elif defined(CONFIG_X86_TOWNS)
#define PIC_MASTER_CMD		0x00
#define PIC_MASTER_IMR		0x02
#define PIC_MASTER_ISR		PIC_MASTER_CMD
#define PIC_MASTER_POLL		PIC_MASTER_ISR
#define PIC_MASTER_OCW3		PIC_MASTER_ISR
#define PIC_SLAVE_CMD		0x10
#define PIC_SLAVE_IMR		0x12
#elif defined(CONFIG_X86_FMR)
/*
 * Fujitsu FMR: two 8259s at 0x00/0x02 and 0x10/0x12, the slave cascades
 * into the master's IR7.  The registers are the same as on the FM-TOWNS,
 * but the FMR initialises its own PICs, so PIC_CASCADE_IR has to describe
 * the hardware.  Nothing may be written to 0x20: on the FMR that is the
 * machine control register (address mask, reset, power, text window).
 */
#define PIC_MASTER_CMD		0x00
#define PIC_MASTER_IMR		0x02
#define PIC_MASTER_ISR		PIC_MASTER_CMD
#define PIC_MASTER_POLL		PIC_MASTER_ISR
#define PIC_MASTER_OCW3		PIC_MASTER_ISR
#define PIC_SLAVE_CMD		0x10
#define PIC_SLAVE_IMR		0x12
#define PIC_CASCADE_IR		7
/*
 * 8086 mode, normal EOI, not buffered.  Whether the FMR's 8259s run in
 * buffered mode (as the PC-98 pair does) has to be read off a real IPL
 * ROM; the emulator ignores the bit, so this cannot be tested here.
 */
#define MASTER_ICW4_DEFAULT	0x01
#define SLAVE_ICW4_DEFAULT	0x01
#else
#define PIC_MASTER_CMD		0x20
#define PIC_MASTER_IMR		0x21
#define PIC_MASTER_ISR		PIC_MASTER_CMD
#define PIC_MASTER_POLL		PIC_MASTER_ISR
#define PIC_MASTER_OCW3		PIC_MASTER_ISR
#define PIC_SLAVE_CMD		0xa0
#define PIC_SLAVE_IMR		0xa1
#endif /* CONFIG_X86_TOWNS */

#ifndef PIC_MASTER_ISR
#define PIC_MASTER_ISR		PIC_MASTER_CMD
#define PIC_MASTER_POLL		PIC_MASTER_ISR
#define PIC_MASTER_OCW3		PIC_MASTER_ISR
#endif
#define PIC_ELCR1		0x4d0
#define PIC_ELCR2		0x4d1

/* i8259A PIC related value */
#ifndef PIC_CASCADE_IR
#define PIC_CASCADE_IR		2
#endif
#ifndef MASTER_ICW4_DEFAULT
#define MASTER_ICW4_DEFAULT	0x01
#define SLAVE_ICW4_DEFAULT	0x01
#endif
#define PIC_ICW4_AEOI		2

extern raw_spinlock_t i8259A_lock;

/* the PIC may need a careful delay on some platforms, hence specific calls */
static inline unsigned char inb_pic(unsigned int port)
{
	unsigned char value = inb(port);

	/*
	 * delay for some accesses to PIC on motherboard or in chipset
	 * must be at least one microsecond, so be safe here:
	 */
	udelay(2);

	return value;
}

static inline void outb_pic(unsigned char value, unsigned int port)
{
	outb(value, port);
	/*
	 * delay for some accesses to PIC on motherboard or in chipset
	 * must be at least one microsecond, so be safe here:
	 */
	udelay(2);
}

extern struct irq_chip i8259A_chip;

struct legacy_pic {
	int nr_legacy_irqs;
	struct irq_chip *chip;
	void (*mask)(unsigned int irq);
	void (*unmask)(unsigned int irq);
	void (*mask_all)(void);
	void (*restore_mask)(void);
	void (*init)(int auto_eoi);
	int (*probe)(void);
	int (*irq_pending)(unsigned int irq);
	void (*make_irq)(unsigned int irq);
};

void legacy_pic_pcat_compat(void);

extern struct legacy_pic *legacy_pic;
extern struct legacy_pic null_legacy_pic;

static inline bool has_legacy_pic(void)
{
	return legacy_pic != &null_legacy_pic;
}

static inline int nr_legacy_irqs(void)
{
	return legacy_pic->nr_legacy_irqs;
}

#endif /* _ASM_X86_I8259_H */
