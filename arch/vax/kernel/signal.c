// SPDX-License-Identifier: GPL-2.0
/*
 *  linux/arch/vax/kernel/signal.c
 *
 *  Signal frame setup and delivery.
 *
 *  From arch/cris/kernel/signal.c, based on arch/i386/kernel/signal.c by
 *     Copyright (C) 1991, 1992  Linus Torvalds
 *     1997-11-28  Modified for POSIX.1b signals by Richard Henderson
 *
 *  Copyright (C) 2000 Axis Communications AB
 *  Authors:  Bjorn Wesen (bjornw@axis.com)
 *            VAX port atp@pergamentum.com,
 *                     David Airlie Copyright (C) 2003
 *
 * The VAX calling convention is CALLS/RET based: a function has to be CALLS'd
 * and returns with RET, so unlike the i386 we cannot simply point the PC at a
 * restorer in user space.  Instead a short trampoline is written onto the
 * signal frame.  It calls the handler with the frame itself as the argument
 * list -- the first three longwords of struct rt_sigframe hold the signal
 * number and the pointers to the siginfo and the ucontext -- and then either
 * calls the restorer the program installed, or does a CHMK to rt_sigreturn.
 */

#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/ptrace.h>
#include <linux/sched.h>
#include <linux/sched/signal.h>
#include <linux/signal.h>
#include <linux/stddef.h>
#include <linux/string.h>
#include <linux/unistd.h>
#include <linux/uaccess.h>

#include <asm/ptrace.h>
#include <asm/ucontext.h>
#include <asm/uaccess.h>

/*
 * The CHMx instruction is four bytes long, so replaying a system call means
 * stepping the PC back over it.
 */
#define RESTART_VAX_SYSCALL(regs)	((regs)->pc -= 4)

/*
 * Everything the handler needs, including the trampoline.  The first three
 * longwords are also the argument list the trampoline CALLS the handler with.
 */
struct rt_sigframe {
	int sig;
	struct siginfo *pinfo;
	void *puc;
	struct siginfo info;
	struct ucontext uc;
	unsigned char retcode[20];
};

static int restore_sigcontext(struct pt_regs *regs, struct sigcontext __user *sc)
{
	/*
	 * The whole of struct pt_regs is saved at the start of the sigcontext,
	 * so one copy gets everything back.
	 */
	return __copy_from_user(regs, sc, sizeof(struct pt_regs));
}

asmlinkage long sys_rt_sigreturn(void)
{
	struct pt_regs *regs = current_pt_regs();
	struct rt_sigframe __user *frame;
	sigset_t set;

	/*
	 * At this point the trampoline has already pushed its argument
	 * longword, so the frame sits eight bytes above the user stack
	 * pointer the kernel saved on the way in.
	 */
	frame = (struct rt_sigframe __user *)(regs->sp - 8);

	if (!access_ok(frame, sizeof(*frame)))
		goto badframe;
	if (__copy_from_user(&set, &frame->uc.uc_sigmask, sizeof(set)))
		goto badframe;

	set_current_blocked(&set);

	if (restore_sigcontext(regs, &frame->uc.uc_mcontext))
		goto badframe;

	if (restore_altstack(&frame->uc.uc_stack))
		goto badframe;

	return regs->r0;

badframe:
	force_sig(SIGSEGV);
	return 0;
}

/*
 * Set up a signal frame.
 */
static int
setup_sigcontext(struct sigcontext __user *sc, struct pt_regs *regs,
		 unsigned long mask, unsigned long usp)
{
	int err = 0;

	err |= __copy_to_user(sc, regs, sizeof(struct pt_regs));
	err |= __put_user(mask, &sc->oldmask);
	err |= __put_user(usp, &sc->usp);

	return err;
}

/*
 * Figure out where we want to put the new signal frame -- usually on the
 * stack.
 */
static inline void __user *
get_sigframe(struct ksignal *ksig, struct pt_regs *regs, size_t frame_size)
{
	unsigned long sp = regs->sp;

	/* This is the X/Open sanctioned signal stack switching.  */
	if ((ksig->ka.sa.sa_flags & SA_ONSTACK) && !sas_ss_flags(sp))
		sp = current->sas_ss_sp + current->sas_ss_size;

	/* make sure the frame is dword-aligned */
	return (void __user *)((sp - frame_size) & ~3UL);
}

/*
 * Write the trampoline: CALLS $nargs, handler, followed by either the
 * user-supplied restorer or a CHMK to rt_sigreturn.  The trailing HALT is
 * only there to stop a buggy program from running off the end of the frame.
 */
static int setup_trampoline(struct rt_sigframe __user *frame, int nargs,
			    struct ksignal *ksig)
{
	int err = 0;

	/* CALLS $nargs, (absolute address) */
	err |= __put_user(0xfb, (char __user *)(frame->retcode + 0));
	err |= __put_user(nargs, (char __user *)(frame->retcode + 1));
	err |= __put_user(0x9f, (char __user *)(frame->retcode + 2));
	/*				  handler */
	err |= __put_user(ksig->ka.sa.sa_handler,
			  (unsigned long __user *)(frame->retcode + 3));

	if (ksig->ka.sa.sa_flags & SA_RESTORER) {
		/* CALLS $0, (absolute address) */
		err |= __put_user(0xfb, (char __user *)(frame->retcode + 7));
		err |= __put_user(0x00, (char __user *)(frame->retcode + 8));
		err |= __put_user(0x9f, (char __user *)(frame->retcode + 9));
		/*			  restorer */
		err |= __put_user(ksig->ka.sa.sa_restorer,
				  (unsigned long __user *)(frame->retcode + 10));
		/* plus a halt */
		err |= __put_user(0x00, (char __user *)(frame->retcode + 14));
	} else {
		/*
		 * Set up the argument list for the rt_sigreturn call so that
		 * the channel does not get confused, then CHMK into it.
		 */
		/* pushl $0 */
		err |= __put_user(0xdd, (char __user *)(frame->retcode + 7));
		err |= __put_user(0x00, (char __user *)(frame->retcode + 8));
		/* movl sp, ap */
		err |= __put_user(0xd0, (char __user *)(frame->retcode + 9));
		err |= __put_user(0x5e, (char __user *)(frame->retcode + 10));
		err |= __put_user(0x5c, (char __user *)(frame->retcode + 11));
		/* chmk $__NR_rt_sigreturn */
		err |= __put_user(0xbc, (char __user *)(frame->retcode + 12));
		err |= __put_user(0x8f, (char __user *)(frame->retcode + 13));
		err |= __put_user(__NR_rt_sigreturn,
				  (short __user *)(frame->retcode + 14));
		/* plus a halt */
		err |= __put_user(0x00, (char __user *)(frame->retcode + 16));
	}

	return err;
}

/*
 * Build the frame and point the registers at it.  nargs is 3 for a
 * SA_SIGINFO handler and 1 for the older kind, which only gets the signal
 * number; both return through rt_sigreturn, as the port has no
 * __NR_sigreturn in its system call table.
 */
static int setup_frame(struct ksignal *ksig, sigset_t *set,
		       struct pt_regs *regs, int nargs)
{
	struct rt_sigframe __user *frame;
	unsigned long usp = regs->sp;
	int err = 0;

	frame = get_sigframe(ksig, regs, sizeof(*frame));

	if (!access_ok(frame, sizeof(*frame)))
		return -EFAULT;

	err |= __put_user(ksig->sig, &frame->sig);
	err |= __put_user(&frame->info, &frame->pinfo);
	err |= __put_user(&frame->uc, &frame->puc);
	err |= copy_siginfo_to_user(&frame->info, &ksig->info);
	if (err)
		return -EFAULT;

	/* Clear all the bits of the ucontext we don't use.  */
	err |= __clear_user(&frame->uc, offsetof(struct ucontext, uc_mcontext));
	err |= setup_sigcontext(&frame->uc.uc_mcontext, regs, set->sig[0], usp);
	err |= __save_altstack(&frame->uc.uc_stack, usp);
	err |= __copy_to_user(&frame->uc.uc_sigmask, set, sizeof(*set));
	if (err)
		return -EFAULT;

	err = setup_trampoline(frame, nargs, ksig);
	if (err)
		return -EFAULT;

	/* Set up the registers for the signal handler. */
	regs->pc = (unsigned long)frame->retcode;	/* what we enter NOW */
	regs->fp = regs->sp;
	regs->sp = (unsigned long)frame;		/* what we enter LATER */
	__mtpr(frame, PR_USP);				/* ready for the REI */

	return 0;
}

static int setup_rt_frame(struct ksignal *ksig, sigset_t *set,
			  struct pt_regs *regs)
{
	return setup_frame(ksig, set, regs, 3);
}

static int setup_std_frame(struct ksignal *ksig, sigset_t *set,
			   struct pt_regs *regs)
{
	return setup_frame(ksig, set, regs, 1);
}

/*
 * If we were in a system call, work out whether it has to be replayed once
 * the handler returns.
 */
static void syscall_restart(struct ksignal *ksig, struct pt_regs *regs)
{
	switch (regs->r0) {
	case -ERESTARTNOHAND:
		/*
		 * ERESTARTNOHAND means that the syscall should only be
		 * restarted if there was no handler for the signal, and since
		 * we only get here if there is a handler it is not.
		 */
		regs->r0 = -EINTR;
		break;

	case -ERESTARTSYS:
		/* Restart if there is no handler or it asked for SA_RESTART. */
		if (!(ksig->ka.sa.sa_flags & SA_RESTART)) {
			regs->r0 = -EINTR;
			break;
		}
		fallthrough;

	case -ERESTARTNOINTR:
		/* Called again after the handler returns. */
		RESTART_VAX_SYSCALL(regs);
		break;

	case -ERESTART_RESTARTBLOCK:
		regs->r0 = -EINTR;
		break;
	}
}

/*
 * OK, we're invoking a handler.
 */
static void handle_signal(struct ksignal *ksig, struct pt_regs *regs)
{
	sigset_t *oldset = sigmask_to_save();
	int ret;

	/* Are we from a system call?  If so, check the restarting rules. */
	syscall_restart(ksig, regs);

	if (ksig->ka.sa.sa_flags & SA_SIGINFO)
		ret = setup_rt_frame(ksig, oldset, regs);
	else
		ret = setup_std_frame(ksig, oldset, regs);

	signal_setup_done(ret, ksig, 0);
}

/*
 * Note that 'init' is a special process: it doesn't get signals it doesn't
 * want to handle. Thus you cannot kill init even with a SIGKILL even by
 * mistake.
 */
void do_signal(struct pt_regs *regs)
{
	struct ksignal ksig;

	/*
	 * We want the common case to go fast, which is why we may in certain
	 * cases get here from kernel mode.  Just return without doing
	 * anything if so.
	 */
	if (!user_mode(regs))
		return;

	if (get_signal(&ksig)) {
		/* Whee!  Actually deliver the signal.  */
		handle_signal(&ksig, regs);
		return;
	}

	/* No handler: replay the system call if it asked to be restarted. */
	switch ((long)regs->r0) {
	case -ERESTARTNOHAND:
	case -ERESTARTSYS:
	case -ERESTARTNOINTR:
		RESTART_VAX_SYSCALL(regs);
		break;
	}
}
