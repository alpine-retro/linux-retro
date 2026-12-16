/*
 * This file contains the standard functions that the arch-independent
 * kernel expects for process handling and scheduling
 */

#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/slab.h>
#include <asm/uaccess.h>
#include <asm/current.h>
#include <asm/processor.h>
#include <asm/io.h>

#include <asm/mtpr.h>
#include <asm/ptrace.h>

#include <linux/sched/task.h>
#include <linux/sched/task_stack.h>
#include <linux/sched/debug.h>

#include <asm/elf.h>

#undef VAX_PROCESS_DEBUG

void cpu_idle(void)
{
	/* Endless idle loop with no priority at all */

	while (1) {
		/* Although we are an idle CPU, we do not want to
		   get into the scheduler unnecessarily. */
		if (need_resched()) {
			schedule();
		}
	}
}


void default_idle(void)
{
	/* nothing */
}

struct task_struct *__switch_to(struct task_struct* prev, struct task_struct* next)
{
	unsigned long pcbb;	/* physical address of new pcb */

#ifdef VAX_PROCESS_DEBUG
	printk("vax_switch_to: switching %p, pid %d, state %ld -> %p, pid %d, state %ld, pc %08lx\n",
			prev, prev->pid, prev->state, next, next->pid, next->state, next->thread.pcb.pc);
#endif
	/* We should check that __pa((prev)->thread.pcb) == PR_PCBB */

	/* Get phys address of next process pcb */
	pcbb = virt_to_phys(&next->thread.pcb);

	/*
	 * When 'next' starts running, R0 will hold the task pointer
	 * for the process we just switched away from.  This will end
	 * up in R0 at ret_from_fork, for new processes and will be
	 * the return value from this function for existing processes
	 */
	next->thread.pcb.r0 = (unsigned long) prev;

        /* svpctx should deal with writing the stuff into *prev */
	asm(
	"	movpsl -(%%sp)						\n"
	"	pushab 1f						\n"
	"	mtpr %2, %3	# Raise IPL to 31			\n"
	"	svpctx		# Causes switch to interrupt stack	\n"
	"	mtpr %0, %1	# Load pcbb into PR_PCCB		\n"
	"	ldpctx		# Loads registers and switches back to	\n"
	"			# kernel stack. Also leaves PC/PSL of	\n"
	"			# new process on kernel stack for an	\n"
	"			# immediate REI				\n"
	"	rei							\n"
	"1:	ret		# return now before anything munges R0	\n"
	: /* no outputs */
	: "r"(pcbb), "g"(PR_PCBB), "g"(31), "g"(PR_IPL));

	/* Never get to here because of the RET instruction above */
	return NULL;
}

/*
 * This _must_ match the stack layout in effect at ret_from_syscall
 * in entry.S.
 *
 * We do a bit of a hack here.  The handler_PC (i.e. the saved PC
 * value from the JSB in the irqvector structure) normally points
 * to the excep_info_size member of the irqvector.  When we build
 * the fake stack frame for the new thread, we don't have an
 * irqvector available.  So what we do is pretend we have one longword
 * of exception info, we put the value 1 into this longword and we
 * point the handler_PC field at this 'exception info'.
 */

/* Defined in entry.S */
extern void kernel_thread_helper(void);
extern void ret_from_fork(void);

/*
 * Kernel threads land here (via kernel_thread_helper in entry.S) once the
 * REI at the end of the frame built by copy_thread() releases them.
 */

void *do_kernel_thread(unsigned long fn, unsigned long arg)
{
	WARN_ON_ONCE(!fn);

	((int (*)(void *))fn)((void *)arg);

	/*
	 * A kernel thread normally has no user context to go back to and must
	 * not return.  There is one exception: the function may have become a
	 * user process through kernel_execve() (this is how kernel_init()
	 * starts /init).  Exec has then filled in the pt_regs at the top of
	 * this very stack, and all that is left to do is to return to user
	 * mode from it, which kernel_thread_helper() in entry.S does.
	 */
	if (current->mm) {
		struct new_thread_stack *frame =
			(struct new_thread_stack *)task_pt_regs(current);

		/*
		 * The first pass through ret_from_syscall() overwrote the
		 * exception info slot with the function pointer it loaded into
		 * R0, and that slot is what the code dereferences to find the
		 * size of the exception info.  Put the kernel thread frame back
		 * into shape before going through it a second time.
		 */
		frame->excep_info = 1;

		/*
		 * ret_from_syscall() is not re-entrant: it dismantles the frame
		 * in place, so nothing may interrupt it between the first write
		 * and the REI.  It sets IPL 31 just before the REI itself; keep
		 * interrupts out for the whole sequence.  REI restores the
		 * user PSL (and with it IPL 0) a few instructions later.
		 */
		local_irq_disable();

		return &frame->regs;
	}

	do_exit(0);
	return NULL;
}

int copy_thread(struct task_struct *p, const struct kernel_clone_args *args)
{
	unsigned long usp = args->stack;
	struct pt_regs *regs = current_pt_regs();
	struct new_thread_stack *child_stack;
	struct pt_regs *child_regs;
	void *stack_top;

	stack_top = (unsigned char *)task_thread_info(p) + THREAD_SIZE;
	stack_top -= 4;

	child_stack = (struct new_thread_stack *)(stack_top) - 1;

#ifdef VAX_PROCESS_DEBUG
	printk("copy_thread: pid %d, task 0x%08lx, kstack_top %p, "
			"usp 0x%08lx, ksp %p\n", p->pid, (unsigned long) p,
			stack_top, usp, child_stack);
#endif

	child_regs = &child_stack->regs;

	if (unlikely(args->fn)) {
		/*
		 * A kernel thread has no user context to inherit: the pt_regs
		 * of the task that spawned it belongs to a different thread of
		 * execution (and for swapper it is whatever the boot stack
		 * happened to contain).  Start from a clean kernel PSL, and
		 * arrange for the REI at the end of ret_from_syscall to land in
		 * kernel_thread_helper(), with the function to run in R0/R1.
		 */
		memset(child_regs, 0, sizeof(*child_regs));
		child_regs->pc = (unsigned long)kernel_thread_helper;
		child_regs->r0 = (unsigned long)args->fn;
		child_regs->r1 = (unsigned long)args->fn_arg;
		child_regs->sp = (unsigned long)stack_top;
		child_regs->fp = (unsigned long)stack_top;
	} else {
		*child_regs = *regs;
		child_regs->r0 = 0;	/* fork() returns 0 in child */
	}

	child_stack->excep_info = 1;
	child_stack->excep_info_size = &child_stack->excep_info;
	child_stack->saved_psl = regs->psl;

	p->thread.pcb.ksp = (unsigned long)child_stack;
	p->thread.pcb.usp = usp;
	p->thread.pcb.pc = (unsigned long)ret_from_fork;
	/*
	 * A new task always starts on its own kernel stack, never on the
	 * interrupt stack, so PSL<IS> must be clear: REI refuses to *enter*
	 * the interrupt stack (it may only stay on it), so a PCB that
	 * inherited IS from an interrupt-context parent faults in
	 * __switch_to() with "rule 2".
	 */
	p->thread.pcb.psl = __psl;
	p->thread.pcb.psl.is = 0;

	/*
	 * New thread must start with IPL 31 to prevent any interrupts
	 * from occuring between the time it is first scheduled (in __switch_to
	 * above) and when ret_from_fork calls schedule_tail().  If an
	 * interrupt comes in during this time, schedule() might get called
	 * from do_irq_excep() before schedule_tail() has released the
	 * runqueue lock (in finish_task_switch)
	 */
	p->thread.pcb.psl.ipl = 31;

	/*
	 * We could speed this up by loading the register values into
	 * the PCB and start the new thread just before the REI in
	 * entry.S, letting the regular context switching load the
	 * registers from the PCB.  However, once signal and bottom-half
	 * handling go into the ret_from_syscall path, then things might
	 * change.  So I'll stick with this 'obviously correct' method
	 * for now.  KPH 2000-10-30
	 */

	return 0;
}

void flush_thread(void)
{
	/*
	 * I don't really know what's supposed to go in here.  It
	 * gets called just after exec(), so I guess we reset any
	 * VAX-specific thread state here
	 */
}

int dump_fpu(struct pt_regs *regs, elf_fpregset_t *fpu)
{
	/* no FPU support .. YET - D.A. 25 Feb 2001 */
	return 0;
}

void start_thread(struct pt_regs *regs, unsigned long new_pc,
		unsigned long new_sp)
{
#ifdef VAX_PROCESS_DEBUG
	printk("PID %d: starting thread pc=0x%08lx new_sp=0x%08lx regs->sp="
			"0x%08lx\n", current->pid, new_pc, new_sp, regs->sp);
#endif
	regs->pc = new_pc + 2;
	regs->sp = new_sp;
	regs->ap = new_sp;
	regs->fp = new_sp;
	regs->psl.prevmode = PSL_MODE_USER;
	regs->psl.accmode = PSL_MODE_USER;
	/* write the sp into the user stack pointer register */
	__mtpr(new_sp, PR_USP);
}

/*
 * Return the address a blocked task is sleeping at.  The hardware stores the
 * pc of a task in its PCB whenever it is switched out, which is exactly what
 * /proc/<pid>/wchan wants.
 */
unsigned long __get_wchan(struct task_struct *p)
{
	unsigned long pc = thread_saved_pc(p);

	return kernel_text_address(pc) ? pc : 0;
}
