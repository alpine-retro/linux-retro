/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _VAX_CACHEFLUSH_H
#define _VAX_CACHEFLUSH_H

#include <linux/mm.h>

/*
 * The VAX caches are physically indexed, so there is nothing to do when the
 * mapping changes.  The instruction cache is the exception: it has to be
 * flushed whenever code is written, and on the VAX that is an all-or-nothing
 * operation.
 */
static inline void flush_icache(void)
{
	/*
	 * Push a PC/PSL onto the stack so it looks like we got
	 * an interrupt, and then REI.  This flushes the pipeline
	 * and, with it, the instruction cache.
	 */
	__asm__ (
	"	movpsl -(%sp)	\n"
	"	pushab 1f	\n"
	"	rei		\n"
	"1:			\n");
}

#define flush_icache_range(start, end)			flush_icache()
#define flush_icache_user_range(vma, pg, start, end)	flush_icache()
#define flush_icache_user_page(vma, page, addr, len)	flush_icache()

/* Everything else is a no-op and comes from the generic header. */
#include <asm-generic/cacheflush.h>

#endif /* _VAX_CACHEFLUSH_H */
