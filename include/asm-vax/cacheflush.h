#ifndef __VAX_CACHEFLUSH_H 
#define __VAX_CACHEFLUSH_H

#include <linux/mm.h>

/* 
 * cacheflush.h.  Definitions for cache structures/routines.
 * Copyright atp Jan 2001 
 */


/* FIXME: double check this. VAX hw ref guide pg 274  */
/* Also see flush cache arch document by D. Mosberger */
#define flush_cache_all()			do { } while (0)
#define flush_cache_mm(mm)			do { } while (0)
#define flush_cache_range(mm, start, end)	do { } while (0)
#define flush_cache_page(vma, vmaddr)		do { } while (0)
#define flush_page_to_ram(page)			do { } while (0)
#define flush_dcache_page(page)			do { } while (0)
#define flush_dcache_mmap_lock(page)		do { } while (0)
#define flush_dcache_mmap_unlock(page)		do { } while (0)
#define flush_cache_vmap(start, end)		do { } while (0)
#define flush_cache_vunmap(start, end)		do { } while (0)

/* Flushing the instruction cache is all-or-nothing on VAX. */
#define flush_icache_range(start, end)			flush_icache()
#define flush_icache_user_range(vma, pg, start, end)	flush_icache()
#define flush_icache_page(vma, pg)			flush_icache()

static inline void flush_icache(void)
{
	/* Push a PC/PSL onto the stack so it looks like we got
	   an interrupt, and then REI */
	__asm__ (
		"	movpsl -(%%sp) \n"
		"	pushab 1f      \n"
		"	rei            \n"
		"1:                      " : : );
}


#define copy_to_user_page(vma, page, vaddr, dst, src, len) \
	do { memcpy(dst, src, len); \
		flush_icache_user_range(vma, page, vaddr, len); \
	} while (0)

#define copy_from_user_page(vma, page, vaddr, dst, src, len) \
	memcpy(dst, src, len)
		

#endif /* __VAX_MM_CACHE_H */
