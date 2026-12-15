/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_PTRACE_H
#define _ASM_VAX_PTRACE_H

#include <uapi/asm/ptrace.h>

#include <asm/psl.h>
#include <asm/page.h>
#include <asm/thread_info.h>

/*
 * Layout of the frame copy_thread() builds at the top of a new kernel stack.
 * entry.S releases the registers from here when the task is first scheduled.
 */
struct new_thread_stack {
	struct pt_regs regs;
	unsigned long saved_r0;		/* overwritten by regs->r0 */
	unsigned long *excep_info_size;	/* points at excep_info */
	unsigned long excep_info;	/* contains the value 1 */
	unsigned long saved_pc;		/* overwritten by regs->pc */
	struct psl_fields saved_psl;
};

/*
 * The user registers of a task are saved just below the top of its kernel
 * stack, in the frame above.
 */
#define task_pt_regs(p)							\
	((struct pt_regs *)((char *)task_thread_info(p) + THREAD_SIZE -	\
			    sizeof(unsigned long) -			\
			    sizeof(struct new_thread_stack)))

#define current_pt_regs()	task_pt_regs(current)

static inline unsigned long user_stack_pointer(struct pt_regs *regs)
{
	return regs->sp;
}

/* The PSL has a trace bit which the hardware implements for us. */
#define arch_has_single_step()	(1)

#endif /* _ASM_VAX_PTRACE_H */
