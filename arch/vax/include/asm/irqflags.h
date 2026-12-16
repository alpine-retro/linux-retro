/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_IRQFLAGS_H
#define _ASM_VAX_IRQFLAGS_H

#include <asm/mtpr.h>
#include <asm/psl.h>

/*
 * The VAX has no dedicated interrupt enable/disable bit: interrupts are
 * masked through the IPL field of the processor status longword.  Level 31
 * blocks every interrupt, level 0 allows all of those the SCB lets through.
 */

#define getipl()	__mfpr(PR_IPL)
#define setipl(ipl)	__mtpr((ipl), PR_IPL)

#ifndef __ASSEMBLY__

/* Set the IPL and return the previous one, without an interrupt window. */
#define swpipl(ipl)						\
({								\
	register unsigned long __r0;				\
								\
	__asm__ __volatile__(					\
		"	mfpr	$0x12, %0		\n"	\
		"	mtpr	%1, $0x12	# swpipl	\n"	\
		: "=&r" (__r0)					\
		: "r" (ipl)					\
		: "r10", "memory");				\
								\
	__r0;							\
})

static inline unsigned long arch_local_save_flags(void)
{
	return getipl();
}

static inline unsigned long arch_local_irq_save(void)
{
	return swpipl(31);
}

static inline void arch_local_irq_restore(unsigned long flags)
{
	/*
	 * REI raises a reserved operand fault when the PSL it restores leaves
	 * PSL<IS> set with IPL 0 (and in general when the new IPL is higher
	 * than the current one).  Dropping all the way to IPL 0 while still
	 * running on the interrupt stack therefore hands the hardware a PSL
	 * it will refuse: stay at IPL 1 instead, exactly like the
	 * local_irq_enable() case below.
	 */
	if (!(flags & 0x1f) && __psl.is)
		flags = 1;

	setipl(flags);
}

static inline void arch_local_irq_disable(void)
{
	setipl(31);
}

/*
 * Do not re-enable interrupts while running on the interrupt stack (PSL<IS>
 * set).  irqvec_handler and ret_from_syscall build and tear down the frame
 * for a single level of interrupt; a nested one would either land on the
 * interrupt stack without the saved-SP longword they expect, or return to a
 * PSL that leaves PSL<IS> set with IPL 0, which the hardware rejects.  Stay
 * at IPL 31 so that softirq processing (which calls us through
 * local_irq_enable()) cannot be interrupted.
 */
static inline void arch_local_irq_enable(void)
{
	setipl(__psl.is ? 31 : 0);
}

static inline bool arch_irqs_disabled_flags(unsigned long flags)
{
	return (flags & 0x1f) == 31;
}

static inline bool arch_irqs_disabled(void)
{
	return arch_irqs_disabled_flags(arch_local_save_flags());
}

#endif /* !__ASSEMBLY__ */

#endif /* _ASM_VAX_IRQFLAGS_H */
