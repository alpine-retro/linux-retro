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

static inline int sched_find_first_bit(unsigned long *b)
{
	if (unlikely(b[0]))
		return __ffs(b[0]);
	if (unlikely(b[1]))
		return __ffs(b[1]) + 32;
	if (unlikely(b[2]))
		return __ffs(b[2]) + 64;
	if (unlikely(b[3]))
		return __ffs(b[3]) + 96;
	if (b[4])
		return __ffs(b[4]) + 128;
	return __ffs(b[5]) + 32 + 128;
}


#endif /* __VAX_TMP_MMUCONTEXT_H  */
