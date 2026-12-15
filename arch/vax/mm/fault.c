/*
 *  linux/arch/alpha/mm/fault.c
 *
 *  Copyright (C) 1995  Linus Torvalds
 *
 *  Copyright (C) 2001 Kenn Humborg, Andy Phillips, David Airlie
 *       (VAX Porting Team)
 */

#include <linux/sched.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <asm/io.h>

#include <asm/pgtable.h>

#include <linux/signal.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/ptrace.h>
#include <linux/mman.h>
#include <linux/reboot.h>
#include <linux/smp.h>
#include <linux/extable.h>
#include <linux/sched/debug.h>
#include <linux/perf_event.h>
#include <asm/hardirq.h>

#include <asm/system.h>
#include <asm/uaccess.h>


/*
 * This routine handles page faults and access violations.  It
 * determines the address, and the problem, and then passes
 * it off to handle_mm_fault().
 *
 * reason:
 * reason == 0 means kernel translation not valid fault in SPT.
 * bit	0 = length violation
 * bit	1 = fault during PPTE reference
 * bit	2 = fault-on-read if 0, fault-on-write if 1
 *
 */

#define REASON_LENGTH  (1<<0)
#define REASON_PPTEREF (1<<1)
#define REASON_WRITE   (1<<2)

#undef VAX_MM_DEBUG
#define VAX_MM_DEBUG_USER_FAULTS

static void
do_page_fault(struct accvio_info *info, struct pt_regs *regs)
{
	unsigned long address = info->addr;
	unsigned int reason = info->reason;
	struct vm_area_struct *vma;
	struct task_struct *tsk = current;
	struct mm_struct *mm = NULL;
	const struct exception_table_entry *fixup;
	int si_code = SEGV_MAPERR;
	vm_fault_t fault;
	unsigned int flags = FAULT_FLAG_DEFAULT;

#ifdef VAX_MM_DEBUG
	printk("mmfault: pid %d fault at %8x, pc %8x, psl %8x, reason %8x\n",
			current->pid, info->addr, info->pc, info->psl, info->reason);
	printk("mmfault:p0br %8lx, p0lr %8lx, p1br %8lx, p1lr %8lx\n",
			Xmfpr(PR_P0BR), Xmfpr(PR_P0LR), Xmfpr(PR_P1BR), Xmfpr(PR_P1LR));
#endif
	/*
	 * This check, and the mm != NULL checks later, will be removed
	 * later, once we actually have a 'current' properly defined.
	 */
	if (tsk != NULL)
		mm = tsk->mm;

	/*
	 * If we're in an interrupt context, or have no user context,
	 * we must not take the fault.
	 */
	if (!mm || faulthandler_disabled())
		goto no_context;

	if (user_mode(regs))
		flags |= FAULT_FLAG_USER;
	perf_sw_event(PERF_COUNT_SW_PAGE_FAULTS, 1, regs, address);

retry:
	vma = lock_mm_and_find_vma(mm, address, regs);
	if (!vma)
		goto bad_area_nosemaphore;

	/*
	 * Ok, we have a good vm_area for this memory access, so
	 * we can handle it..
	 */
	si_code = SEGV_ACCERR;

	if (reason & REASON_WRITE) {
		if (!(vma->vm_flags & VM_WRITE))
			goto bad_area;
		flags |= FAULT_FLAG_WRITE;
	} else {
		/* Allow reads even for write-only mappings */
		if (!(vma->vm_flags & (VM_READ | VM_WRITE)))
			goto bad_area;
	}

	/*
	 * If for any reason at all we couldn't handle the fault, make sure we
	 * exit gracefully rather than endlessly redo the fault.
	 */
	fault = handle_mm_fault(vma, address, flags, regs);

	if (fault_signal_pending(fault, regs)) {
		if (!user_mode(regs))
			goto no_context;
		return;
	}

	/* The fault is fully completed (including releasing mmap lock) */
	if (fault & VM_FAULT_COMPLETED)
		return;

	if (unlikely(fault & VM_FAULT_ERROR)) {
		if (fault & VM_FAULT_OOM)
			goto out_of_memory;
		else if (fault & VM_FAULT_SIGSEGV)
			goto bad_area;
		else if (fault & VM_FAULT_SIGBUS)
			goto do_sigbus;
		BUG();
	}

	if (fault & VM_FAULT_RETRY) {
		flags |= FAULT_FLAG_TRIED;

		/*
		 * No need to mmap_read_unlock(mm): the generic code released
		 * the lock before telling us to retry.
		 */
		goto retry;
	}

	mmap_read_unlock(mm);
	return;

	/*
	 * Something tried to access memory that isn't in our memory map..
	 * Fix it, but check if it's kernel or user first..
	 */
bad_area:
	mmap_read_unlock(mm);

bad_area_nosemaphore:
	if (user_mode(regs)) {
#ifdef VAX_MM_DEBUG_USER_FAULTS
		printk(KERN_ALERT "Unable to do USER paging request: "
				"pid %d, virtual address %08lx, "
				"reason mask %08x, PC %08x, PSL %08x\n",
				current->pid, address, reason, info->pc,
				info->psl);
		show_regs(regs);
		show_cpu_regs();
		printk("\nStack dump\n");
		hex_dump((void *) (regs->fp & ~0xf), 512);
		printk(KERN_ALERT "do_page_fault: sending SIGSEGV\n");
#endif
		force_sig_fault(SIGSEGV, si_code, (void __user *)address);
		return;
	}

no_context:
	/* Are we prepared to handle this fault as an exception? */
	if ((fixup = search_exception_tables(regs->pc)) != NULL) {
		regs->pc = fixup->fixup;
		return;
	}

	/*
	 * Oops. The kernel tried to access some bad page. We'll have to
	 * terminate things with extreme prejudice.
	 */
	printk(KERN_ALERT "Unable to handle kernel paging request at "
			"virtual address %08lx, reason mask %08x, "
			"PC %08x, PSL %08x\n",
			address, reason, info->pc, info->psl);
	printk("\nStack dump\n");
	show_regs(regs);
	show_cpu_regs();
	show_stack(NULL, NULL, KERN_DEFAULT);

	make_task_dead(SIGKILL);

	/*
	 * We ran out of memory, or some other thing happened to us that made
	 * us unable to handle the page fault gracefully.
	 */
out_of_memory:
	mmap_read_unlock(mm);
	if (!user_mode(regs))
		goto no_context;
	pagefault_out_of_memory();
	return;

do_sigbus:
	mmap_read_unlock(mm);

	/*
	 * Send a sigbus, regardless of whether we were in kernel or user mode.
	 */
	force_sig_fault(SIGBUS, BUS_ADRERR, (void __user *)address);

	/* Kernel mode? Handle exceptions or die */
	if (!user_mode(regs))
		goto no_context;
}

/*
 * This is the access violation handler.
 */
void accvio_handler(struct pt_regs *regs, void *excep_info)
{
	struct accvio_info *info = (struct accvio_info *) excep_info;
	static int active;

	/*
	 * This active flag is just a temporary hack to help catch
	 * accvios in the page fault handler.  It will have to
	 * go eventually as it's not SMP safe.
	 */
	if (!active) {
		active = 1;
		do_page_fault(info, regs);
		active = 0;
	} else {
		printk("\nNested access violation: reason mask %02x, "
			"addr %08x, PC %08x, PSL %08x\n",
			info->reason, info->addr, info->pc, info->psl);

		printk("\nStack dump\n");
		hex_dump((void *) regs->sp, 256);
		show_stack(NULL, NULL, KERN_DEFAULT);
		show_regs(regs);
		show_cpu_regs();

		machine_halt();
	}
}

/*
 * This is the page fault handler.
 */
void page_fault_handler(struct pt_regs *regs, void *excep_info)
{
	struct accvio_info *info = (struct accvio_info *)excep_info;
	static int active;

	/*
	 * This active flag is just a temporary hack to help catch
	 * accvios in the page fault handler.  It will have to
	 * go eventually as it's not SMP safe.
	 */
	if (!active) {
		/* FIXME: Why is this commented out? */
	/*	active = 1;*/
		do_page_fault(info, regs);
#ifdef VAX_MM_DEBUG
		printk("finished fault\n");
#endif
		active = 0;
	} else {
		printk("\nNested page fault: reason mask %02x, "
			"addr %08x, PC %08x, PSL %08x\n",
			info->reason, info->addr, info->pc, info->psl);

		printk("\nStack dump\n");
		hex_dump((void *) regs->sp, 256);
		show_stack(NULL, NULL, KERN_DEFAULT);
		show_regs(regs);
		show_cpu_regs();

		machine_halt();
	}
}

