/*
 * This file handles the interrupts and exceptions.
 *
 * It also contains the interrupt stack. Eventually, there will
 * need to be a separate interrupt stack per-cpu, within the
 * per-cpu data structures.
 *
 * The SCB holds one vector per exception or interrupt.  A vector either
 * points at a JSB instruction in a struct irqvector, which in turn points at
 * irqvec_handler in entry.S, or at the matching JSB in a struct stray_handler,
 * which lands in unhandled_exception().  Exceptions carry their handler in
 * the same struct irqvector; interrupts are handed to the generic IRQ layer,
 * where the SCB vector number doubles as the Linux IRQ number.
 */

#include <linux/types.h>
#include <linux/errno.h>
#include <linux/irq.h>
#include <linux/interrupt.h>
#include <linux/irqdesc.h>
#include <linux/random.h>
#include <linux/sched.h>
#include <linux/sched/debug.h>
#include <linux/mm.h>
#include <linux/string.h>
#include <linux/kernel_stat.h>

#include <asm/pgalloc.h>
#include <asm/scb.h>
#include <asm/hardirq.h>
#include <asm/cacheflush.h>
#include <asm/tlbflush.h>
#include <asm/system.h>

#include "interrupt.h"  /* Local, private definitions */

void do_signal(struct pt_regs *regs); /* signal.c */

/* Defined in entry.S */
extern void irqvec_handler(void);
extern void irqvec_stray(void);

unsigned char __attribute__((__aligned__(PAGE_SIZE))) interrupt_stack[NR_CPUS][INT_STACK_SIZE];

union scb_and_device_vectors __attribute__((__aligned__(PAGE_SIZE))) scb;

/*
 * One trampoline per SCB vector.  trap_init() runs long before the slab
 * allocator exists, so these are static.  Exceptions leave excep_handler
 * set; interrupt vectors leave it NULL and are dispatched through genirq.
 */
static struct irqvector scb_vectors[NR_IRQS];

/* Default handlers for each SCB vector */
static struct stray_handler stray_handlers[NR_IRQS];


void guard_int_stack(void)
{
	void *stack_base;
	unsigned long base_pfn;
	pte_t *base_pte_addr;

        /*
	 * Do we need more than a page for the int stack?
	 * Yes, if we want a guard page.
	 */
	if (INT_STACK_SIZE <= PAGE_SIZE) {
		printk("Interrupt stack too small, must be > PAGE_SIZE\n");
		machine_halt();
	}

	stack_base = interrupt_stack + smp_processor_id();
	base_pfn = MAP_NR(stack_base);

	base_pte_addr = GET_SPTE_VIRT(stack_base);

	/*
	 * Set first page of interrupt stack area to kernel read, thus
	 * trapping any writes to this page.  This will catch attempts
	 * to overflow the interrupt stack before they can do any damage.
	 */
	set_pte(base_pte_addr, pfn_pte(base_pfn, __pgprot(_PAGE_KR|_PAGE_VALID)));

	__flush_tlb_one(stack_base);
}

static void setup_scb(void)
{
	int i;

	for (i = 0; i < NR_IRQS; i++) {
		stray_handlers[i].inst_jsb = 0x16; /* JSB opcode */
		stray_handlers[i].inst_addr_mode = 0x9F; /* absolute */
		stray_handlers[i].dest_addr = irqvec_stray;
		stray_handlers[i].flags = 0;	/* not used any more */

		SCB_VECTOR(i) = &stray_handlers[i].inst_jsb;
	}

	flush_icache();
}

/*
 * Install a trampoline for an SCB vector.  The low two bits of the SCB
 * entry tell the hardware whether to use the interrupt stack: a JSB at an
 * odd address makes the CPU service the vector on the interrupt stack no
 * matter which stack we were on.
 */
static void install_scb_vector(unsigned int vec_num, struct irqvector *vec,
			       int use_interrupt_stack)
{
	unsigned char *entry = &vec->inst_jsb;

	vec->vec_num = vec_num;

	if (use_interrupt_stack)
		entry++;

	SCB_VECTOR(vec_num) = entry;
	flush_icache();
}

static struct irqvector *setup_scb_vector(unsigned int vec_num,
					  void (*handler)(struct pt_regs *, void *),
					  unsigned long excep_info_size,
					  int use_interrupt_stack)
{
	struct irqvector *vec = &scb_vectors[vec_num];

	vec->inst_jsb = 0x16;		/* JSB */
	vec->inst_addr_mode = 0x9f;	/* absolute addressing mode */
	vec->dest_addr = irqvec_handler;
	vec->excep_info_size = excep_info_size;
	vec->excep_handler = handler;

	install_scb_vector(vec_num, vec, use_interrupt_stack);

	return vec;
}

/* Register the machine check handler. */
void register_mcheck_handler(void)
{
	extern void machine_check_handler(void);
	struct irqvector *vec = &scb_vectors[SCB_MCHECK];

	/*
	 * A machine check is a special case: the amount of exception
	 * information the CPU pushes is not fixed, it starts with the
	 * number of bytes that follow the count.  The generic exception
	 * path works out where the saved PC and PSL are from a size that
	 * is fixed at link time, which cannot work here, so the vector
	 * jumps straight at the handler and the handler walks the frame
	 * itself.
	 */
	vec->vec_num = SCB_MCHECK;
	vec->inst_jsb = 0x16;		/* JSB */
	vec->inst_addr_mode = 0x9f;	/* absolute addressing mode */
	vec->dest_addr = machine_check_handler;

	SCB_VECTOR(SCB_MCHECK) = &vec->inst_jsb;
	flush_icache();
}

void trap_init(void)
{
	struct exception_entry {
		unsigned int exception_number;
		unsigned char *exception_name;
		void (*exception_handler)(struct pt_regs *, void *);
		unsigned int exception_info_size;
		unsigned int use_interrupt_stack;
	} exception[] = {
		{ SCB_BPT, "Breakpoint fault (SCB_BPT: bpt_handler)", bpt_handler, 0, 0, },
		{ SCB_XFC, "Reserved instruction (SCB_XFC: reserved_instr_handler)", reserved_instr_handler, 0, 0, },
		{ SCB_CHMK, "CHMK trap (SCB_CHMK: syscall_handler)", syscall_handler, 1, 0, },
		{ SCB_ARITH, "Arithmetic fault (SCB_ARITH: arith_handler)", arith_handler, 1, 0, },
		{ SCB_RESAM, "Reserved addressing mode (SCB_RESAM: resam_handler)", resam_handler, 0, 0, },
		{ SCB_RESOP, "Reserved operand (SCB_RESOP: reserved_operand_handler)", reserved_operand_handler, 0, 0, },
		{ SCB_TPEND, "Trace Pending (SCB_TPEND: tpend_handler)", tpend_handler, 0, 0, },
		{ SCB_ACCVIO, "Access violation (SCB_ACCVIO: page_fault_handler)", page_fault_handler, 2, 0, },
		/* Perhaps this should be done in CPU-specific code? */
		{ SCB_MEMCORR, "Memory corrected read (SCB_MEMCORR: corrected_read_handler)", corrected_read_handler, 0, 0, },
		{ SCB_RESINSTR, "Reserved instruction (SCB_RESINSTR: reserved_instr_handler)", reserved_instr_handler, 0, 0, },
		{ SCB_TRANS_INVAL, "Translation not valid (SCB_TRANS_INVAL: page_fault_handler)", page_fault_handler, 2, 0, },
	};
	int i;

        /*
	 * Initialize the SCB with the stray interrupt/exception
	 * handlers. Some of these will be overridden later
	 * as device drivers hook up to their interrupts.
	 */
	setup_scb();

	/*
	 * And tell the hardware to use this SCB
	 */
	__mtpr(__pa(&scb), PR_SCBB);

	/*
	 * Register the machine check handler. This is a special case due to
	 * the machine specific exception info which is not fixed sized.
	 */
	register_mcheck_handler();

	/*
	 * Now register all exception handlers
	 */
	for (i = 0; i < ARRAY_SIZE (exception); i++) {
		if (register_excep_handler(exception[i].exception_number,
					exception[i].exception_name,
					exception[i].exception_handler,
					exception[i].exception_info_size,
					exception[i].use_interrupt_stack)) {
			printk("Panic: unable to register \"%s\" handler\n",
					exception[i].exception_name);
			machine_halt();
		}
	}
}

/*
 * This is the handler for reserved operand faults and aborts.
 * Eventually this will have to check if the fault was from user
 * mode or kernel mode and either throw a SIGILL or panic.
 */
void reserved_operand_handler(struct pt_regs *regs, void *unused)
{
	printk("\nReserved operand fault at PC=%08lx\n", regs->pc);


	printk("\nStack dump\n");
	print_hex_dump(KERN_ALERT, "", DUMP_PREFIX_OFFSET, 16, 1, (void *)regs->sp, 256, false);

	show_regs(regs);
	show_cpu_regs();

	if (user_mode(regs)) {
		force_sig(SIGILL);
		return;
	}
	machine_halt();
}

/*
 * This is the handler for reserved instruction exceptions.
 * Eventually this will have to check if the fault was from user
 * mode or kernel mode and either throw a SIGILL or panic.
 */
void reserved_instr_handler(struct pt_regs *regs, void *unused)
{
	unsigned short instr = *(unsigned short *)(regs->pc);

	if ((instr == 0xfeff) || (instr == 0xfdff)) {
		printk("\nKernel bugcheck at PC=%08lx\n", regs->pc);
	} else {
		printk("\nReserved instruction at PC=%08lx\n", regs->pc);
	}

	printk("\nStack dump\n");
	print_hex_dump(KERN_ALERT, "", DUMP_PREFIX_OFFSET, 16, 1, (void *)regs->sp, 256, false);
	dump_stack();
	show_regs(regs);
	show_cpu_regs();

	if (user_mode(regs)) {
		force_sig(SIGILL);
		return;
	}

	machine_halt();
}

/* This is the handler for break points */
void bpt_handler(struct pt_regs *regs, void *unused)
{
#if 0
	printk("\nbp sending SIGTRAP\n");

	printk("\nBreakpoint at PC=%08lx at %08lX\n", regs->pc, &regs->pc);

	printk("\nStack dump\n");
	print_hex_dump(KERN_ALERT, "", DUMP_PREFIX_OFFSET, 16, 1, (void *)regs->sp, 256, false);
	show_regs(regs);
	show_cpu_regs();
#endif
	if (user_mode(regs)) {
		force_sig_fault(SIGTRAP, TRAP_BRKPT, (void __user *)regs->pc);
		return;
	}

	machine_halt();
	force_sig(SIGTRAP);
}

/* This is the handler for break points */
void tpend_handler(struct pt_regs *regs, void *unused)
{

	regs->psl.t = 0;

#if 0
	printk("\ntpend sending SIGTRAP\n");
	printk("\nTrace Pending at PC=%08lx at %08lX\n", regs->pc, &regs->pc);
	printk("\nStack dump\n");
	print_hex_dump(KERN_ALERT, "", DUMP_PREFIX_OFFSET, 16, 1, (void *)regs->sp, 256, false);
	show_regs(regs);
	show_cpu_regs();
#endif

	if (user_mode(regs)) {
		force_sig_fault(SIGTRAP, TRAP_BRKPT, (void __user *)regs->pc);
		return;
	}

	machine_halt();
	force_sig(SIGTRAP);
}

/*
 * This is the handler for reserved addressing mode exceptions.
 * Eventually this will have to check if the fault was from user
 * mode or kernel mode and either throw a SIGILL or panic.
 */
void resam_handler(struct pt_regs *regs, void *unused)
{
	unsigned short instr = * (unsigned short *) (regs->pc);

	if ((instr == 0xfeff) || (instr == 0xfdff)) {
		printk("\nKernel bugcheck at PC=%08lx\n", regs->pc);
	} else {
		printk("\nReserved addressing mode fault at PC=%08lx\n", regs->pc);
	}

	printk("\nStack dump\n");
	print_hex_dump(KERN_ALERT, "", DUMP_PREFIX_OFFSET, 16, 1, (void *)regs->sp, 256, false);
	dump_stack();
	show_regs(regs);
	show_cpu_regs();

        if (user_mode(regs)) {
		force_sig(SIGILL);
		return;
	}

	machine_halt();
}

/* This is the handler for corrected memory read errors */
void corrected_read_handler(struct pt_regs *regs, void *unused)
{
	printk("Corrected memory read error.  "
		"RAM failing or cache incorrectly initialized?\n");
}

/* This is the handler for arithmetic faults */
static char *arith_faults[] = {
	"none",
	"Integer Overflow",
	"Integer Division by Zero",
	"Floating Overflow Trap",
	"Floating or Decimal Division by Zero Trap",
	"Floating Underflow Trap",
	"Decimal Overflow",
	"Subscript Range",
	"Floating Overflow Fault",
	"Floating or Decimal Division by Zero Fault",
	"Floating Underflow Fault",
};

void arith_handler(struct pt_regs *regs, void *excep_info)
{
	int code = *(unsigned int *)(excep_info);

	printk("Arithmetic Fault at PC=%8lx, %s, (code=%x)\n", regs->pc,
			arith_faults[code], code);
	/* FIXME: need to code up the info for user handler */
	if (user_mode(regs)) {
		force_sig_fault(SIGFPE, FPE_INTDIV, (void __user *)regs->pc);
		return;
	}
}

/*
 * This function gets called from irqvec_stray when we get an exception or
 * interrupt that doesn't have a handler in the SCB.  The argument is the
 * saved PC value from the JSB instruction in the stray_handler structure.
 * From this value, we can find the address of the struct stray_handler,
 * and thus the vector number.
 *
 * This will also be used to auto-probe interrupt vectors.  probe_irq_on()
 * will clear the STRAY_EXCEPTION_FIRED flag on each stray handler above 64
 * (adapter and device vectors).  Then probe_irq_off() will look for a
 * vector with this bit set.
 */
int unhandled_exception(unsigned char *retaddr)
{
	struct stray_handler *handler;
	unsigned int vec_num;

	handler = (struct stray_handler *) (retaddr
			- offsetof(struct stray_handler, flags));

	vec_num = handler - stray_handlers;

	printk("\nUnhandled interrupt or exception number 0x%04x (SCB offset 0x%04x)\n",
			vec_num, vec_num * 4);

	printk("\nStack dump:\n");
	vax_dump_stack(DUMP_STACK_CALLER);

	dump_cur_regs(DUMP_REGS_CALLER);
	show_cpu_regs();

	machine_halt();

	return 0;
}


/*
 * The SCB has no per-vector mask bit: the only way to stop a vector from
 * being taken is to point it at a different handler, which would mean
 * swapping the trampoline back to the stray handler and halting on the next
 * interrupt.  Devices on the VAX mask themselves in their own registers
 * instead, so these are no-ops until the drivers are ported.
 */
static void vax_irq_mask(struct irq_data *d)
{
}

static void vax_irq_unmask(struct irq_data *d)
{
}

static struct irq_chip vax_irq_chip = {
	.name		= "VAX SCB",
	.irq_mask	= vax_irq_mask,
	.irq_unmask	= vax_irq_unmask,
};

/*
 * This is the equivalent of handle_IRQ_event() on x86: the generic layer
 * walks the action list for us now, so all we do is hand it the vector
 * number we made up out of the SCB index.
 */
static inline void dispatch_irq(struct pt_regs *regs, struct irqvector *vec)
{
	generic_handle_irq(vec->vec_num);
}

/*
 * This is called once we know that an interrupt or exception is actually
 * an interrupt.
 */
static inline void do_irq(struct pt_regs *regs, struct irqvector *vec)
{
	struct pt_regs *old_regs = set_irq_regs(regs);

	/*
	 * The CPU enters an interrupt at the IPL of its vector, which only
	 * masks the lower levels.  The generic kernel expects a hardirq to
	 * run with interrupts disabled (irqs_disabled() == true: irq_work,
	 * lockdep and friends check it), so push the IPL all the way up for
	 * the duration of the handler.  REI restores the interrupted PSL,
	 * so there is nothing to undo here.
	 */
	local_irq_disable();

	irq_enter();
	dispatch_irq(regs, vec);
	irq_exit();
	set_irq_regs(old_regs);
}

static inline void do_exception(struct pt_regs *regs, struct irqvector *vec,
				void *excep_info)
{
	vec->excep_handler(regs, excep_info);
}

/*
 * This is called from irqvec_handler in entry.S. At this point, inside_vec
 * points to the excep_info_size field of the relevant struct irqvector.
 * Locate the actual struct irqvector and dispatch the interrupt or
 * exception.
 *
 * "Understanding the Linux Kernel" by Bovet & Cesati from O'Reilly
 * contains the best explanation I've found for the various exit paths
 * from this function.
 */
void do_irq_excep(struct pt_regs *regs, void *inside_vec, void *excep_info)
{
	struct irqvector *vec;

	vec = (struct irqvector *) (inside_vec
			- offsetof(struct irqvector, excep_info_size));

	/*
	 * If the excep_handler field of the irqvector is NULL,
	 * then this is an interrupt vector.  Dispatch it via genirq.
	 */
	if (vec->excep_handler != NULL) {
		do_exception(regs, vec, excep_info);
		if (vec->vec_num == SCB_CHMK)
			goto ret_from_sys_call;
		else
			goto ret_from_exception;
	} else {
		do_irq(regs, vec);
		goto ret_from_intr;
	}

ret_from_sys_call:
	if (local_softirq_pending()) {
		do_softirq();
		goto ret_from_intr;
	}
	goto ret_with_reschedule;

ret_from_exception:
	if (local_softirq_pending())
		do_softirq();

ret_from_intr:
	if (!user_mode(regs)) {
		/* returning to kernel mode */
		goto done;
	}

ret_with_reschedule:
	if (need_resched()) {
		schedule();
		goto ret_from_sys_call;
	}

	/* Check for pending signals */
	if (test_thread_flag(TIF_SIGPENDING)) {
		/* FIXME: do we need to check the IPL here (i386 does a sti here) */
		do_signal(regs);
	}

done:
	return;
}

int register_excep_handler(unsigned int vec_num, char *exception_name,
		void (*handler)(struct pt_regs *, void *),
		unsigned int exception_info_size, unsigned int use_interrupt_stack)
{
	if (vec_num >= NR_IRQS)
		return -EINVAL;
	if (!handler)
		return -EINVAL;

	setup_scb_vector(vec_num, handler, exception_info_size,
			 use_interrupt_stack);

	return 0;
}

/*
 * Called from start_kernel() once the memory allocator and the generic IRQ
 * core are up.  trap_init() has already installed the exception vectors;
 * everything from the first adapter vector upwards is an interrupt, so give
 * each of those a trampoline and an IRQ descriptor.
 */
void __init init_IRQ(void)
{
	unsigned int i;

	for (i = FIRST_INTERRUPT_VECTOR; i < NR_IRQS; i++) {
		struct irqvector *vec = &scb_vectors[i];

		vec->inst_jsb = 0x16;		/* JSB */
		vec->inst_addr_mode = 0x9f;	/* absolute addressing mode */
		vec->dest_addr = irqvec_handler;
		vec->excep_info_size = 0;
		vec->excep_handler = NULL;

		/*
		 * Run interrupt handlers on the current kernel stack, not on
		 * the interrupt stack.  A task must never be switched out
		 * while PSL<IS> is set: svpctx() would store that PSL in the
		 * PCB and the REI in __switch_to() would then fault with
		 * "rule 2" when the task is resumed, because REI may stay on
		 * the interrupt stack but may not enter it.  Handlers run at
		 * IPL 31, so nothing can nest anyway.
		 */
		install_scb_vector(i, vec, 0);

		irq_set_chip_and_handler(i, &vax_irq_chip, handle_simple_irq);
		irq_clear_status_flags(i, IRQ_NOREQUEST | IRQ_NOPROBE);
	}
}
