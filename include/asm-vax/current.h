#ifndef _VAX_CURRENT_H
#define _VAX_CURRENT_H

#include <asm/psl.h>
#include <asm/mtpr.h>

struct task_struct;

#ifndef __SMP__

/* Later, we will probably arrange for current to live in R11
   permanently.  For now, I'm going to compute it from the 
   current kernel stack pointer.  Note that we may be called
   while on the interrupt stack, so we need to use MFPR to
   read the KSP, rather than just read SP.  We need to make
   sure that KSP is valid early enough during boot or this 
   will screw up royally.  */


static inline struct task_struct * get_current(void)
{
   return (struct task_struct *)(__mfpr(PR_KSP) & ~8191);
}

#define current get_current()


#else
#error SMP not supported
#endif

#endif /* _VAX_CURRENT_H */
