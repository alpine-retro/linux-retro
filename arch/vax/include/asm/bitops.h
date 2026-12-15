/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_BITOPS_H
#define _ASM_VAX_BITOPS_H

/*
 * The VAX has no atomic bit operations, and the kernel is uniprocessor
 * only, so everything comes from the generic C implementations.  The
 * 2.6 port had its own versions with interrupts disabled; they are not
 * needed while there is only one CPU and no preemption inside a bit op.
 */

#include <linux/compiler.h>
#include <asm/barrier.h>

#include <asm-generic/bitops/__ffs.h>
#include <asm-generic/bitops/ffz.h>
#include <asm-generic/bitops/fls.h>
#include <asm-generic/bitops/__fls.h>
#include <asm-generic/bitops/fls64.h>

#ifndef _LINUX_BITOPS_H
#error only <linux/bitops.h> can be included directly
#endif

#include <asm-generic/bitops/sched.h>
#include <asm-generic/bitops/ffs.h>
#include <asm-generic/bitops/hweight.h>

#include <asm-generic/bitops/non-atomic.h>

/*
 * The non-atomic helpers above only provide the __underscored names plus
 * arch___*; define the plain names the rest of the tree expects.  There is
 * no atomicity guarantee, which is fine on a uniprocessor build but must be
 * revisited once interrupts can preempt a bit operation.
 */
static __always_inline void set_bit(unsigned int nr, volatile unsigned long *p)
{
	arch___set_bit(nr, p);
}

static __always_inline void clear_bit(unsigned int nr, volatile unsigned long *p)
{
	arch___clear_bit(nr, p);
}

static __always_inline void change_bit(unsigned int nr, volatile unsigned long *p)
{
	arch___change_bit(nr, p);
}

static __always_inline int test_and_set_bit(unsigned int nr, volatile unsigned long *p)
{
	return arch___test_and_set_bit(nr, p);
}

static __always_inline int test_and_clear_bit(unsigned int nr, volatile unsigned long *p)
{
	return arch___test_and_clear_bit(nr, p);
}

static __always_inline int test_and_change_bit(unsigned int nr, volatile unsigned long *p)
{
	return arch___test_and_change_bit(nr, p);
}

#include <asm-generic/bitops/le.h>
#include <asm-generic/bitops/ext2-atomic.h>
#include <asm-generic/bitops/lock.h>
#include <asm-generic/bitops/instrumented-lock.h>

#endif /* _ASM_VAX_BITOPS_H */
