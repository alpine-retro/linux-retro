/* SPDX-License-Identifier: GPL-2.0 */
/*
 *	Access to VGA videoram
 *
 *	(c) 1998 Martin Mares <mj@ucw.cz>
 */

#ifndef _ASM_X86_VGA_H
#define _ASM_X86_VGA_H

#include <asm/set_memory.h>

#ifdef CONFIG_X86_TOWNS
/*
 * FM-TOWNS console access
 *
 */ 

#include <asm/io.h>

#define VT_BUF_HAVE_RW

extern unsigned long   vga_vram_base;		/* Base of video memory */
extern unsigned long   vga_vram_end;		/* End of video memory */

extern void fm_scr_writew(u16 val, u16 *addr);

extern inline void scr_writew(u16 val, u16 *addr)
{
	if (vga_vram_base-1<=((unsigned long)addr) && ((unsigned long)addr)<vga_vram_end) {
		if(*addr!=val) {
			fm_scr_writew(val,addr);
		}
	} else {
		*addr = val;
	}
}

#define scr_readw(addr) (*(addr))

#define VT_BUF_HAVE_MEMSETW
static inline void scr_memsetw(u16 *s, u16 c, unsigned int count)
{
	count /= 2;
	while (count--)
		scr_writew(c, s++);
}

#define VT_BUF_HAVE_MEMCPYW
static inline void scr_memcpyw(u16 *d, const u16 *s, unsigned int count)
{
	count /= 2;
	while (count--)
		scr_writew(scr_readw(s++), d++);
}

#define VT_BUF_HAVE_MEMMOVEW
static inline void scr_memmovew(u16 *d, const u16 *s, unsigned int count)
{
	if (d < s)
		scr_memcpyw(d, s, count);
	else {
		count /= 2;
		d += count;
		s += count;
		while (count--)
			scr_writew(scr_readw(--s), --d);
	}
}
#else /* CONFIG_X86_TOWNS */
/*
 *	On the PC, we can just recalculate addresses and then
 *	access the videoram directly without any black magic.
 *	To support memory encryption however, we need to access
 *	the videoram as decrypted memory.
 */

#define VGA_MAP_MEM(x, s)					\
({								\
	unsigned long start = (unsigned long)phys_to_virt(x);	\
								\
	if (IS_ENABLED(CONFIG_AMD_MEM_ENCRYPT))			\
		set_memory_decrypted(start, (s) >> PAGE_SHIFT);	\
								\
	start;							\
})

#define vga_readb(x) (*(x))
#define vga_writeb(x, y) (*(y) = (x))
#endif /* X86_TOWNS */

#endif /* _ASM_X86_VGA_H */
