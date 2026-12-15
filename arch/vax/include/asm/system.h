#ifndef _VAX_SYSTEM_H
#define _VAX_SYSTEM_H


#include <asm/page.h>
#include <asm/mtpr.h>

#include <linux/kernel.h>

#define prepare_arch_schedule(prev)	do { } while(0)
#define finish_arch_schedule(prev)	do { } while(0)

#include <asm/psl.h>

/*
 * System defines.. Note that this is included both from .c and .S
 * files, so it does only defines, not any C code.
 */

/* FIXME: these are wrong */
#define KERNEL_START		(PAGE_OFFSET + 0x300000)
#define SWAPPER_PGD		(PAGE_OFFSET + 0x300000)
#define INIT_STACK		(PAGE_OFFSET + 0x302000)
#define EMPTY_PGT		(PAGE_OFFSET + 0x304000)
#define EMPTY_PGE		(PAGE_OFFSET + 0x308000)
#define ZERO_PGE		(PAGE_OFFSET + 0x30A000)

#define START_ADDR		(PAGE_OFFSET + 0x310000)

#define arch_align_stack(x)	(x)

#ifndef __ASSEMBLY__
struct task_struct;	/* one of the stranger aspects of C forward declarations.. */

/* This macro wrapper around switch_to() means that the compiler
   doesn't need to push the unused 3rd argument on the stack */
struct task_struct *__switch_to(struct task_struct*, struct task_struct*);
#define switch_to(prev, next, last)	(last) = __switch_to((prev), (next))

/*
 * Barriers, the local interrupt primitives and the atomic compare-and-exchange
 * helpers now live in their own headers.
 */
#include <asm/barrier.h>
#include <asm/irqflags.h>
#include <asm/cmpxchg.h>

#ifdef __SMP__
#  error "SMP not supported"
#endif /* __SMP__ */

#define nop() __asm__ __volatile__ ("nop")

#define HALT asm("halt")
ATTRIB_NORET void machine_halt(void);

#endif /* notdef __ASSEMBLY__ */

#endif /* _VAX_SYSTEM_H */
