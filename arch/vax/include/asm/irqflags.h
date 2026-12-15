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
	setipl(flags);
}

static inline void arch_local_irq_disable(void)
{
	setipl(31);
}

/*
 * Do not drop the IPL all the way to 0 while running on the interrupt stack
 * (PSL<IS> set): a second interrupt would then be handled normally, but its
 * REI would return to a PSL with IS set and IPL 0, which the hardware
 * rejects.  Drop to 1 instead so that REI stays happy.
 */
static inline void arch_local_irq_enable(void)
{
	setipl(__psl.is ? 1 : 0);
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
