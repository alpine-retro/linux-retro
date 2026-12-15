/* SPDX-License-Identifier: GPL-2.0 */
/*
 * System call helpers for the generic syscall tracing, auditing and seccomp
 * code.
 *
 * The VAX system call instruction (CHMx) puts the call number and the
 * argument count on the stack instead of in a register, so syscall_handler()
 * records the number in thread_info before dispatching.  The arguments
 * themselves stay on the user stack, pointed at by AP.
 */
#ifndef _ASM_VAX_SYSCALL_H
#define _ASM_VAX_SYSCALL_H

#include <uapi/linux/audit.h>
#include <linux/err.h>
#include <linux/sched.h>

#include <asm/elf.h>
#include <asm/ptrace.h>
#include <asm/thread_info.h>

/* The VAX is little-endian and has no audit arch of its own yet. */
#define AUDIT_ARCH_VAX	(EM_VAX | __AUDIT_ARCH_LE)

static inline int syscall_get_nr(struct task_struct *task,
				 struct pt_regs *regs)
{
	return task_thread_info(task)->syscall;
}

static inline void syscall_rollback(struct task_struct *task,
				    struct pt_regs *regs)
{
}

static inline long syscall_get_error(struct task_struct *task,
				     struct pt_regs *regs)
{
	return IS_ERR_VALUE(regs->r0) ? regs->r0 : 0;
}

static inline long syscall_get_return_value(struct task_struct *task,
					    struct pt_regs *regs)
{
	return regs->r0;
}

static inline void syscall_set_return_value(struct task_struct *task,
					    struct pt_regs *regs,
					    int error, long val)
{
	regs->r0 = (long)error ?: val;
}

/*
 * The arguments live on the user stack: AP points at the argument count,
 * followed by the arguments themselves.
 */
static inline unsigned long __user *vax_syscall_args(struct pt_regs *regs)
{
	return (unsigned long __user *)(regs->ap + sizeof(unsigned long));
}

static inline void syscall_get_arguments(struct task_struct *task,
					 struct pt_regs *regs,
					 unsigned long *args)
{
	unsigned long __user *ap = vax_syscall_args(regs);
	int i;

	for (i = 0; i < 6; i++) {
		unsigned long arg;

		if (__get_user(arg, ap + i))
			arg = 0;
		args[i] = arg;
	}
}

static inline void syscall_set_arguments(struct task_struct *task,
					 struct pt_regs *regs,
					 const unsigned long *args)
{
	unsigned long __user *ap = vax_syscall_args(regs);
	int i;

	for (i = 0; i < 6; i++) {
		if (__put_user(args[i], ap + i))
			return;
	}
}

static inline int syscall_get_arch(struct task_struct *task)
{
	return AUDIT_ARCH_VAX;
}

#endif /* _ASM_VAX_SYSCALL_H */
