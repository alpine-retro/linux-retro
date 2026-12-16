#ifndef _ASM_VAX_MMU_CONTEXT_H
#define _ASM_VAX_MMU_CONTEXT_H
/* atp Jan 2001 */

#include <linux/mm_types.h>
#include <asm/tlbflush.h>

/*
 * arch_vma_access_permitted() is a macro in asm/mm/pgtable.h, so we cannot use
 * asm-generic/mm_hooks.h here; it would try to define a function of the same
 * name.  The remaining hooks are no-ops.
 */
static inline int arch_dup_mmap(struct mm_struct *oldmm, struct mm_struct *mm)
{
	return 0;
}

static inline void arch_exit_mmap(struct mm_struct *mm)
{
}

/* mmu_contexts are part of process control block */

#define init_new_context(tsk,mm)        0

#define destroy_context(mm)             flush_tlb_mm(mm)

static inline void set_vaxmm_regs_p0(pgd_t *pgdp) 
{
    __mtpr(pgdp->br, PR_P0BR);
    __mtpr(  (pgdp->lr * 8), PR_P0LR);
}

static inline void set_vaxmm_regs_p1(pgd_t *pgdp) 
{
    __mtpr(pgdp->br, PR_P1BR);
    __mtpr( (pgdp->lr * 8), PR_P1LR);
}

static inline void set_vaxmm_regs(pgd_t *pgdp) 
{
    __mtpr((pgdp[0]).br, PR_P0BR);
    __mtpr(  ((pgdp[0]).lr * 8), PR_P0LR);
    __mtpr((pgdp[1]).br, PR_P1BR);
    __mtpr(  ((pgdp[1]).lr * 8), PR_P1LR);
}
   
static inline void enter_lazy_tlb(struct mm_struct *mm,
                                  struct task_struct *tsk)
{
}

/*
 * switch_mm implementation 
 * copy the thread P0/P1 registers into the corresponding CPU registers
 *   - not sure if this is complete - D.A. May 2001
 */

static inline void switch_mm(struct mm_struct *prev, struct mm_struct *next,
			     struct task_struct *tsk)
{
	if (prev == next)
		return;

	tsk->thread.pcb.p0br = (next->pgd[0]).br;
	tsk->thread.pcb.p0lr = (next->pgd[0]).lr * 8 /*| 0x04000000*/;
	tsk->thread.pcb.p1br = (next->pgd[1]).br;
	tsk->thread.pcb.p1lr = (next->pgd[1]).lr * 8;

	set_vaxmm_regs(next->pgd);

	flush_tlb_all();
}

static inline void activate_mm(struct mm_struct *prev,
			       struct mm_struct *next)
{
	switch_mm(prev, next, current);
}

#define deactivate_mm(tsk,mm)  do { } while (0)

#endif
