/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * HD64465 companion chip helpers — from the historical linux-hpc tree:
 * Copyright (C) 2000 PocketPenguins Inc.
 * Author: Greg Banks <gbanks@pocketpenguins.com>
 */

#ifndef _ASM_SH_HD64465_IO_H
#define _ASM_SH_HD64465_IO_H

#include <asm/io.h>
#include <asm/hd64465/hd64465.h>

/* Mapped companion-chip register window and secondary IRQs */
void __iomem *hd64465_get_base(void);
int hd64465_get_irq(unsigned int hwirq);

static inline u8 hd64465_readb(unsigned int reg)
{
	return readb(hd64465_get_base() + (reg & 0xffff));
}

static inline u16 hd64465_readw(unsigned int reg)
{
	return readw(hd64465_get_base() + (reg & 0xffff));
}

static inline void hd64465_writeb(u8 val, unsigned int reg)
{
	writeb(val, hd64465_get_base() + (reg & 0xffff));
}

static inline void hd64465_writew(u16 val, unsigned int reg)
{
	writew(val, hd64465_get_base() + (reg & 0xffff));
}

/* Secondary demux hook used by the PCMCIA driver */
void hd64465_register_irq_demux(unsigned int irq,
				int (*demux)(unsigned int irq, void *dev),
				void *dev);
void hd64465_unregister_irq_demux(unsigned int irq);
int hd64465_irq_demux(unsigned int irq);

/* Map a range of virtual ports into kernel virtual memory */
void hd64465_port_map(unsigned short baseport, unsigned int nports,
		      unsigned long addr, unsigned char shift);
void hd64465_port_unmap(unsigned short baseport, unsigned int nports);

#endif /* _ASM_SH_HD64465_IO_H */
