// SPDX-License-Identifier: GPL-2.0
/*
 * VAX ptrace support: the architecture specific parts of the ptrace() system
 * call and the system call tracing hooks.
 *
 * Copyright (C) 1992 Ross Biro
 * Copyright (C) Linus Torvalds
 * Copyright (C) 1994, 1995, 1996, 1997, 1998 Ralf Baechle
 * Copyright (C) 1996 David S. Miller
 * Copyright (C) 2001 David Airlie, VAX Porting Project
 */

#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/ptrace.h>
#include <linux/sched.h>
#include <linux/sched/task_stack.h>
#include <linux/seccomp.h>
#include <linux/signal.h>
#include <linux/uaccess.h>
#include <linux/user.h>

#include <asm/page.h>
#include <asm/ptrace.h>

/*
 * The user registers of a task are saved in a fixed slot at the top of its
 * kernel stack, so unlike the 2.4 code we no longer have to guess where they
 * are by looking for an exception vector on the stack.
 */
static struct pt_regs *vax_task_regs(struct task_struct *child)
{
	return task_pt_regs(child);
}

/*
 * The user area is a flat array of longwords: the program counter and the
 * registers which the hardware saves on an exception.  The user stack pointer
 * has no slot there, as it lives in the process control block, so it is
 * handled specially.
 */
static int vax_get_reg(struct task_struct *child, unsigned long regno,
		       unsigned long *val)
{
	struct pt_regs *regs = vax_task_regs(child);

	switch (regno) {
	case PT_R0 ... PT_PSL:
		*val = *(unsigned long *)((char *)regs + (regno << 2));
		return 0;
	case PT_USP:
		*val = child->thread.pcb.usp;
		return 0;
	default:
		return -EIO;
	}
}

static int vax_put_reg(struct task_struct *child, unsigned long regno,
		       unsigned long val)
{
	struct pt_regs *regs = vax_task_regs(child);

	switch (regno) {
	case PT_R0 ... PT_PSL:
		*(unsigned long *)((char *)regs + (regno << 2)) = val;
		return 0;
	case PT_USP:
		child->thread.pcb.usp = val;
		regs->sp = val;
		return 0;
	default:
		return -EIO;
	}
}

/*
 * Called by kernel/ptrace.c when detaching.  Make sure the single step bit is
 * not set.
 */
void ptrace_disable(struct task_struct *child)
{
	struct pt_regs *regs = vax_task_regs(child);

	regs->psl.t = 0;
}

void user_enable_single_step(struct task_struct *child)
{
	struct pt_regs *regs = vax_task_regs(child);

	regs->psl.t = 1;
}

void user_disable_single_step(struct task_struct *child)
{
	struct pt_regs *regs = vax_task_regs(child);

	regs->psl.t = 0;
}

long arch_ptrace(struct task_struct *child, long request,
		 unsigned long addr, unsigned long data)
{
	struct pt_regs *regs = vax_task_regs(child);
	unsigned long tmp;
	int ret;

	switch (request) {
	case PTRACE_PEEKUSR:
		if (addr & 3)
			return -EIO;
		ret = vax_get_reg(child, addr >> 2, &tmp);
		if (ret)
			return ret;
		return put_user(tmp, (unsigned long __user *)data) ? -EFAULT : 0;

	case PTRACE_POKEUSR:
		if (addr & 3)
			return -EIO;
		return vax_put_reg(child, addr >> 2, data);

	case PTRACE_GETREGS:
		return copy_to_user((void __user *)data, regs,
				    sizeof(struct user_regs_struct)) ?
			-EFAULT : 0;

	case PTRACE_SETREGS:
		return copy_from_user(regs, (void __user *)data,
				      sizeof(struct user_regs_struct)) ?
			-EFAULT : 0;

	default:
		ret = ptrace_request(child, request, addr, data);
		break;
	}

	return ret;
}

/*
 * System call entry tracing: this runs after the syscall number has been
 * recorded but before the call is dispatched.  A non-zero return value means
 * that the system call must be skipped.
 */
asmlinkage long syscall_trace_enter(struct pt_regs *regs)
{
	if (test_thread_flag(TIF_SYSCALL_TRACE))
		return ptrace_report_syscall_entry(regs);

	return 0;
}

asmlinkage void syscall_trace_exit(struct pt_regs *regs)
{
	if (test_thread_flag(TIF_SYSCALL_TRACE))
		ptrace_report_syscall_exit(regs, 0);
}
