#ifndef _ASM_VAX_IRQ_H
#define _ASM_VAX_IRQ_H


#ifndef irq_cannonicalize
#define irq_cannonicalize(i)	(i)
#endif

#ifndef NR_IRQS
#define NR_IRQS	384
#endif

/*
 * Use this value to indicate lack of interrupt
 * capability
 */
#ifndef NO_IRQ
#define NO_IRQ	1023
#endif

/* atp Jul 01 increased this to three pages - my M38 needs it for some reason */
#define INT_STACK_SIZE 12288

#ifndef __ASSEMBLY__

#include <linux/threads.h>  /* for NR_CPUS */
#include <asm/psl.h>        /* for struct psl_fields */
#include <asm/ptrace.h>     /* for struct pt_regs */

extern void disable_irq(unsigned int);
extern void enable_irq(unsigned int);

extern unsigned char interrupt_stack[NR_CPUS][INT_STACK_SIZE] ;

/* Called at init to make a guard page at the bottom of the
   interrupt stack */
void guard_int_stack(void);

/* Most exceptions and interrupts leave PC and PSL saved on 
   the stack. */

struct excep_pc_psl {
	void *pc;
	struct psl_fields psl;
};

/* This function registers the handler for an exception. */

int register_excep_handler(unsigned int vec_num,
        char *exception_name,
        void (*handler)(struct pt_regs *, void *),
        unsigned int excep_info_size,
        unsigned int use_interrupt_stack);

#endif /* !ASSEMBLY */

#endif

