#ifndef __VAX_TMP_MMUCONTEXT_H
#define __VAX_TMP_MMUCONTEXT_H

#include <asm/mm/mmu_context.h>

/* This was introduced in 2.5.2 and for some strange reason, was
   implemented in this header file for i386/sparc/sparc64. */

 /*
 * Every architecture must define this function. It's the fastest
 * way of searching a 168-bit bitmap where the first 128 bits are
 * unlikely to be set. It's guaranteed that at least one of the 168
 * bits is cleared.
 */
#if MAX_RT_PRIO != 128 || MAX_PRIO != 168
# error update this function.
#endif

static inline int sched_find_first_zero_bit(char *bitmap)
{
	unsigned int *b = (unsigned int *)bitmap;
	unsigned int rt;

	rt = b[0] & b[1] & b[2] & b[3];
		if (unlikely(rt != 0xffffffff))
		return find_first_zero_bit(bitmap, MAX_RT_PRIO);

	if (b[4] != ~0)
		return ffz(b[4]) + MAX_RT_PRIO;
	return ffz(b[5]) + 32 + MAX_RT_PRIO;
}


#endif /* __VAX_TMP_MMUCONTEXT_H  */
