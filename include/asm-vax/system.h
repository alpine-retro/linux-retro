#ifndef _VAX_SYSTEM_H
#define _VAX_SYSTEM_H

#include <linux/config.h>

#include <asm/page.h>
#include <asm/mtpr.h>

#include <linux/kernel.h>

/* any preparation needed before a context switch ? */
#define prepare_to_switch()	do { } while(0)



#include <asm/psl.h>

/*
 * System defines.. Note that this is included both from .c and .S
 * files, so it does only defines, not any C code.
 */

/* FIXME: these are wrong */
#define KERNEL_START	(PAGE_OFFSET+0x300000)
#define SWAPPER_PGD	(PAGE_OFFSET+0x300000)
#define INIT_STACK	(PAGE_OFFSET+0x302000)
#define EMPTY_PGT	(PAGE_OFFSET+0x304000)
#define EMPTY_PGE	(PAGE_OFFSET+0x308000)
#define ZERO_PGE	(PAGE_OFFSET+0x30A000)

#define START_ADDR	(PAGE_OFFSET+0x310000)

#ifndef __ASSEMBLY__


struct task_struct;	/* one of the stranger aspects of C forward declarations.. */


#define switch_to(prev,next,last)			\
do {							\
	if ((prev) == (next)) {                         \
		(last) = (prev);                        \
	} else {                                        \
		(last) = vax_switch_to((prev), (next)); \
	}                                               \
} while (0)

extern struct task_struct* vax_switch_to(struct task_struct*, struct task_struct*);

/* mb is the alpha instruction to cause serialisation of memory
   operations. According to a software note in section 5.5.4 of 
   part I of the alpha arch handbook (p/no ey-l520e-dp) we dont
   need to worry about this on the vax */


/*
 * Force strict CPU ordering. Stubbed out FIXME:
 */
#define mb() __asm__ __volatile__("": : :"memory")
#define rmb() mb()
#define wmb() mb()
#define set_mb(var, value)    do { xchg(&var, value); } while (0)
#define set_wmb(var, value)    do { var = value; wmb(); } while (0)
#define smp_mb()        mb()

#define getipl() __mfpr(PR_IPL)

#define setipl(ipl) __mtpr(ipl, PR_IPL)

/* SMP: non atomic alert */
#define swpipl(ipl)                                             \
({                                                              \
    register unsigned long __r0; 		             	\
    __asm__ __volatile__(                                   	\
	   "mfpr $0x12, %0\n"					\
           "mtpr %1, $0x12 #swpipl"                    		\
	   :"=&r" (__r0)		      			\
	   :"r" (ipl)						\
	   : "r10", "memory");   				\
        __r0;                                                   \
})

#define __cli()			setipl(31)

/* If we're handling an interrupt (i.e. the IS bit is set in the
   PSL and we're on the interrupt stack), then we must not enable
   interrupts by dropping IPL all the way to 0.  If we do, and 
   another interrupt comes in, then this second interrupt will
   be handled normally, but will REI to a PSL with IS set and
   an IPL of 0, which REI doesn't like at all.

   So, instead, we drop IPL to 1 if we're running on the interrupt
   stack, thus making sure that REI will be kept happy. */
/* since 2.4.6, there is now a local_irq_enable -> __sti() in 
 * the softirq/tasklet code - which is fine, except when we are 
 * interrupted servicing a device interrupt with IPL=0x14 (say).
 * in this case, if we set IPL to 1, we return to the higher IPL
 * and everything dies horribly.  So, we check for is=set, prevmode=K
 * and leave the ipl alone if so.
 */

extern __inline__ void
__sti(void)
{
	if (__psl.is) {
	   if (__psl.prevmode != PSL_MODE_KERNEL) {
		setipl(1);
	   }
	   /* else do nothing */
	} else {
		setipl(0);
	}
}

#define __save_flags(flags)	((flags) = getipl())
#define __save_and_cli(flags)	((flags) = swpipl(31))
#define __restore_flags(flags)	setipl(flags)

#define local_irq_save(flags)           __save_and_cli(flags)
#define local_irq_restore(flags)        __restore_flags(flags)
#define local_irq_disable()             __cli()
#define local_irq_enable()              __sti()
 
#ifdef __SMP__

extern int global_irq_holder;

#define save_and_cli(flags)     (save_flags(flags), cli())

extern void __global_cli(void);
extern void __global_sti(void);
extern unsigned long __global_save_flags(void);
extern void __global_restore_flags(unsigned long flags);

#define cli()                   __global_cli()
#define sti()                   __global_sti()
#define save_flags(flags)	((flags) = __global_save_flags())
#define restore_flags(flags)    __global_restore_flags(flags)

#else /* __SMP__ */

#define cli()			__cli()
#define sti()			__sti()
#define save_flags(flags)	__save_flags(flags)
#define save_and_cli(flags)	__save_and_cli(flags)
#define restore_flags(flags)	__restore_flags(flags)

#endif /* __SMP__ */

#define nop() __asm__ __volatile__ ("nop")

#define xchg(ptr,x) ((__typeof__(*(ptr)))__xchg((unsigned long)(x),(ptr),sizeof(*(ptr))))
#define tas(ptr) (xchg((ptr),1))

																																																																																																																																																																																																																																																															 
struct __xchg_dummy { unsigned long a[100]; };
#define __xg(x) ((struct __xchg_dummy *)(x))

static inline unsigned long __xchg(unsigned long x, volatile void * ptr, int size)
{
   	unsigned int fred;
   
	switch (size) {
		case 1:
			__asm__("movzbl %2,%0\n\t"
                                "movb %1,%2"
                                : "=&r" (fred) 
                                : "r" (x), "m" (*__xg(ptr)) 
                                : "memory");
			break;
		case 2:
			__asm__("movzwl %2,%0\n\t"
                                "movw %1,%2"
                                : "=&r" (fred) 
                                : "r" (x), "m" (*__xg(ptr)) 
                                : "memory");
			break;
		case 4:
			__asm__("movl %2,%0\n\t"
                                "movl %1,%2"
                                : "=&r" (fred) 
                                : "r" (x), "m" (*__xg(ptr)) 
                                : "memory");
			break;
	}
	return fred;
}
   

#define HALT asm("halt")   
ATTRIB_NORET void machine_halt(void);

#endif /* notdef __ASSEMBLY__ */

#endif /* _VAX_SYSTEM_H */
