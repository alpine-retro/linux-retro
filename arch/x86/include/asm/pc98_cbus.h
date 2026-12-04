/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_PC98_CBUS_H
#define _ASM_X86_PC98_CBUS_H

#include <linux/types.h>

#ifdef CONFIG_X86_PC9800

#include <asm/io.h>
#include <asm/irq.h>

/*
 * C-Bus does not decode a contiguous port range: a card's registers sit
 * at unrelated ports (0x040, 0x140, 0x640, ...), often with large
 * strides.  A driver therefore describes its window with a table of
 * offsets from the base port instead of claiming one contiguous range.
 */
#define PC98_CBUS_MAX_PORTS	64

struct pc98_cbus_io {
	unsigned long base;		/* first port of the window */
	const unsigned int *offsets;	/* register offsets, in register order */
	unsigned int nr_ports;		/* number of entries in @offsets */
};

u8 pc98_cbus_inb(const struct pc98_cbus_io *io, unsigned int reg);
u16 pc98_cbus_inw(const struct pc98_cbus_io *io, unsigned int reg);
void pc98_cbus_outb(const struct pc98_cbus_io *io, unsigned int reg, u8 value);
void pc98_cbus_outw(const struct pc98_cbus_io *io, unsigned int reg, u16 value);

int pc98_cbus_request_regions(const struct pc98_cbus_io *io, const char *name);
void pc98_cbus_release_regions(const struct pc98_cbus_io *io);

/*
 * Cards store the selected interrupt line as a PC-98 IRQ number, which
 * needs the same canonicalization as any other ISA interrupt here.
 */
static inline int pc98_cbus_irq(int irq)
{
	return irq_canonicalize(irq);
}

#endif /* CONFIG_X86_PC9800 */

#endif /* _ASM_X86_PC98_CBUS_H */
