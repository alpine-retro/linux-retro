// SPDX-License-Identifier: GPL-2.0
/*
 * This file handles syscalls.
 *
 * The VAX CHMx instruction pushes the call number and the argument count on
 * the stack instead of loading a register, so the wrapper in entry.S hands us
 * the address of the operand list.  The arguments themselves stay on the user
 * stack, pointed at by AP, and are copied onto the kernel stack before the
 * call.  That means the syscall functions are called with the arguments they
 * declare plus a trailing pointer to the saved registers.
 *
 * The table itself is generated from scripts/syscall.tbl, like the other new
 * ports, so the call numbers and the handlers cannot drift apart.
 */

#include <linux/compiler.h>
#include <linux/errno.h>
#include <linux/sched.h>
#include <linux/mm.h>
#include <linux/seccomp.h>
#include <linux/syscalls.h>

#include <asm/ptrace.h>
#include <asm/thread_info.h>
#include <asm/uaccess.h>
#include <asm/unistd.h>

#include "interrupt.h"  /* Local, private definitions */

/* ptrace.c */
extern long syscall_trace_enter(struct pt_regs *regs);
extern void syscall_trace_exit(struct pt_regs *regs);

/* signal.c */
asmlinkage long sys_rt_sigreturn(void);

/*
 * The VAX page size is 4kB, so the offset a program passes to mmap2 is in
 * units of that.
 */
SYSCALL_DEFINE6(mmap2, unsigned long, addr, unsigned long, len,
	       unsigned long, prot, unsigned long, flags,
	       unsigned long, fd, unsigned long, pgoff)
{
	return ksys_mmap_pgoff(addr, len, prot, flags, fd, pgoff);
}

typedef void (*syscall_fn_t)(void);

static const syscall_fn_t syscall_table[__NR_syscalls] = {
	[0 ... __NR_syscalls - 1] = (syscall_fn_t)sys_ni_syscall,
#define __SYSCALL(nr, sym)			[nr] = (syscall_fn_t)sym,
#define __SYSCALL_NORETURN(nr, sym)		__SYSCALL(nr, sym)
#define __SYSCALL_WITH_COMPAT(nr, sym, compat)	__SYSCALL(nr, sym)
#define __SYSCALL_COMPAT_NORETURN(nr, sym, compat) __SYSCALL(nr, sym)
#include <asm/syscall_table_32.h>
#undef __SYSCALL
#undef __SYSCALL_NORETURN
#undef __SYSCALL_WITH_COMPAT
#undef __SYSCALL_COMPAT_NORETURN
};

void syscall_handler(struct pt_regs *regs, void *excep_info)
{
	unsigned int sc_number;
	unsigned int *user_ap;
	unsigned int nr_args;
	syscall_fn_t fn;

	sc_number = *(unsigned int *)(excep_info);

	/* Remember the number for syscall tracing, auditing and seccomp. */
	current_thread_info()->syscall = sc_number;

	/*
	 * seccomp in strict mode filters every system call, so it runs
	 * before the dispatcher even looks at the number.
	 */
	secure_computing_strict(sc_number);

	if (unlikely(test_thread_flag(TIF_SYSCALL_TRACE))) {
		if (syscall_trace_enter(regs)) {
			regs->r0 = -ENOSYS;
			return;
		}
	}

	/*
	 * Check if the called syscall is known at all and that it isn't
	 * a no-longer supported legacy syscall.
	 */
	fn = sc_number < __NR_syscalls ? syscall_table[sc_number] : NULL;
	if (unlikely(!fn)) {
		printk (KERN_DEBUG "%s(%d): syscall %d out of range or not "
				"implemented.\n", current->comm, current->pid,
				sc_number);
		printk (KERN_DEBUG "Please report to "
				"<linux-vax@pergamentum.com>.\n");
		regs->r0 = -ENOSYS;
		return;
	}

	/* Syscall arguments */
	user_ap = (unsigned int *)(regs->ap);

	if (likely (regs->psl.prevmode == PSL_MODE_USER)) {
		/*
		 * User Mode Syscall Handling - check access to arguments.
		 */

		if (user_ap >= (unsigned int *)0x80000000) {
			regs->r0 = -EFAULT;
			return;
		}

		/*
		 * We don't need to deal with the case where AP + nr_args*4
		 * reaches up into S0 space because we've got a guard page
		 * at 0x80000000 that will cause an exception in the movc3
		 * below that copies the argument list.
		 */
		if (get_user(nr_args, user_ap)) {
			regs->r0 = -EFAULT;
			return;
		}

		/*
		 * The SP value in the pt_regs structure should really
		 * be the user stack pointer, not the kernel stack pointer
		 */
		regs->sp = __mfpr(PR_USP);
	} else {
		/*
		 * Kernel Mode Syscall Handling - no need to check access to arguments.
		 */
		nr_args = *user_ap;
	}


	/*
	 * We pass all the user-supplied args plus the pointer to the
	 * regs to the syscall function.  If the syscall is implemented
	 * in the core kernel, then it will ignore the additional
	 * argument.
	 */
	__asm__(
	"	pushl %1		\n"
	"	subl2 %2,%%sp		\n"
	"1:	movc3 %2,4(%4),(%%sp)	\n"
	"	calls %3, (%5)		\n"
	"	brb 3f			\n"
	"2:	movl %6, %%r0		\n"
	"3:	movl %%r0, %0		\n"
	".section __ex_table,\"a\"	\n"
	".align 2			\n"
	".long 1b, 2b			\n"
	".text				\n"
	: "=g"(regs->r0)			/* 0 - syscall return value */
	: "g"(regs),				/* 1 - regs ptr */
	  "g"(nr_args * 4),			/* 2 - number of syscall argument bytes to copy */
	  "g"(nr_args + 1),			/* 3 - number of syscall arguments + explicit "regs" ptr*/
	  "r"(user_ap),				/* 4 - source for syscall arguments */
	  "r"(fn),				/* 5 - syscall function ptr */
	  "g"(-EFAULT)				/* 6 - Return -EFAULT if calling the syscall failed */
	: "r0", "r1", "r2", "r3", "r4", "r5");

	if (unlikely(test_thread_flag(TIF_SYSCALL_TRACE)))
		syscall_trace_exit(regs);
}
