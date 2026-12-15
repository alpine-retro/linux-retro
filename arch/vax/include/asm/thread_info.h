/* SPDX-License-Identifier: GPL-2.0 */
/*
 * thread_info.h: VAX low-level thread information
 *
 * Based on the i386 and nios2 versions of the same file.
 */
#ifndef _ASM_VAX_THREAD_INFO_H
#define _ASM_VAX_THREAD_INFO_H

#ifdef __KERNEL__

#include <asm/page.h>

#define THREAD_SIZE_ORDER	1
#define THREAD_SIZE		(PAGE_SIZE << THREAD_SIZE_ORDER)

#ifndef __ASSEMBLY__

#include <asm/mtpr.h>

struct task_struct;

/*
 * Low level task data that entry.S needs immediate access to.  It lives at
 * the bottom of the kernel stack of the task.
 */
struct thread_info {
	struct task_struct	*task;		/* main task structure */
	unsigned long		flags;		/* low level flags */
	__u32			cpu;		/* current CPU */
	int			preempt_count;	/* 0 => preemptable, <0 => BUG */
	long			syscall;	/* syscall number, -1 outside a syscall */
};

#define INIT_THREAD_INFO(tsk)			\
{						\
	.task		= &tsk,			\
	.flags		= 0,			\
	.cpu		= 0,			\
	.preempt_count	= INIT_PREEMPT_COUNT,	\
	.syscall	= -1,			\
}

/*
 * The kernel stack is the only place the thread information is stored, so it
 * is found by masking the current kernel stack pointer.  PR_KSP is used
 * rather than the stack pointer itself because this may be called while
 * running on the interrupt stack.
 */
static inline struct thread_info *current_thread_info(void)
{
	return (struct thread_info *)(__mfpr(PR_KSP) & ~(THREAD_SIZE - 1));
}

#else /* !__ASSEMBLY__ */

/* offsets into the thread_info struct for assembly code access */
#define TI_TASK		0x00000000
#define TI_FLAGS	0x00000004
#define TI_CPU		0x00000008
#define TI_PRE_COUNT	0x0000000C

/* how to get the thread information struct from assembly */
#define GET_THREAD_INFO(reg)	\
	mfpr	$PR_KSP, reg	;\
	bicl2	$(THREAD_SIZE - 1), reg

#endif /* !__ASSEMBLY__ */

/*
 * Thread information flags.  Pending work-to-be-done flags live in the low
 * word.
 */
#define TIF_SYSCALL_TRACE	0	/* syscall trace active */
#define TIF_NOTIFY_RESUME	1	/* resumption notification requested */
#define TIF_SIGPENDING		2	/* signal pending */
#define TIF_NEED_RESCHED	3	/* rescheduling necessary */
#define TIF_MEMDIE		4	/* is terminating due to OOM killer */
#define TIF_SECCOMP		5	/* secure computing */
#define TIF_SYSCALL_AUDIT	6	/* syscall auditing active */
#define TIF_NOTIFY_SIGNAL	7	/* signal notifications exist */
#define TIF_POLLING_NRFLAG	16	/* true if poll_idle() is polling
					   TIF_NEED_RESCHED */

#define _TIF_SYSCALL_TRACE	(1 << TIF_SYSCALL_TRACE)
#define _TIF_NOTIFY_RESUME	(1 << TIF_NOTIFY_RESUME)
#define _TIF_SIGPENDING		(1 << TIF_SIGPENDING)
#define _TIF_NEED_RESCHED	(1 << TIF_NEED_RESCHED)
#define _TIF_SECCOMP		(1 << TIF_SECCOMP)
#define _TIF_SYSCALL_AUDIT	(1 << TIF_SYSCALL_AUDIT)
#define _TIF_NOTIFY_SIGNAL	(1 << TIF_NOTIFY_SIGNAL)
#define _TIF_POLLING_NRFLAG	(1 << TIF_POLLING_NRFLAG)

/* work to do on interrupt/exception return */
#define _TIF_WORK_MASK		0x0000FFFE

#endif /* __KERNEL__ */

#endif /* _ASM_VAX_THREAD_INFO_H */
