/*
 *  Copyright (C) 1995  Linus Torvalds
 *  VAX port copyright  atp 1998.
 */

/*
 * Bootup setup stuff.
 */

#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/memblock.h>
#include <linux/console.h>
#include <linux/init.h>
#include <linux/string.h>
#include <linux/delay.h>
#include <linux/seq_file.h>
#include <linux/major.h>
#include <linux/kdev_t.h>
#include <linux/root_dev.h>
#include <linux/notifier.h>
#include <linux/panic_notifier.h>
#include <linux/mmzone.h>
#include <linux/cpu.h>

#include <asm/system.h>

#include <asm/rpb.h>
#include <asm/page.h>
#include <asm/mv.h>
#include <asm/tlbflush.h>
#include <asm/setup.h>


extern char *kernel_cmd_line;	/* Kernel command line from head.S */
char command_line[COMMAND_LINE_SIZE];

/* Defined in arch/vax/mm/init.c */
extern void paging_init(void);

/* Linker will put this at the end of the kernel image */
extern char _end;

struct vaxcpu vax_cpu;

/*
 *	Get CPU information for use by the procfs.
 */
static int show_cpuinfo(struct seq_file *m, void *v)
{
	seq_printf(m, "cpu\t\t: VAX\n"
			"cpu type\t: %s\n"
			"cpu sid\t\t: 0x%08x\n"
			"cpu sidex\t: 0x%08x\n"
			"page size\t: %ld\n"
			"BogoMIPS\t: %lu.%02lu\n",
			(char *)mv->cpu_type_str(),
			__mfpr(PR_SID),
			mv->sidex,
			PAGE_SIZE,
			loops_per_jiffy / (500000/HZ),
			(loops_per_jiffy / (5000/HZ)) % 100);
	return 0;
}

static void *c_start(struct seq_file *m, loff_t *pos)
{
	return (void*)(*pos == 0);
}

static void *c_next(struct seq_file *m, void *v, loff_t *pos)
{
	++*pos;
	return c_start(m, pos);
}

static void c_stop(struct seq_file *m, void *v)
{
}

struct seq_operations cpuinfo_op = {
	.start = c_start,
	.next = c_next,
	.stop = c_stop,
	.show = show_cpuinfo,
};

static int vax_panic_notifier(struct notifier_block *this,
	unsigned long event, void *ptr)
{
	machine_halt();
        return NOTIFY_DONE;
}

static struct notifier_block vax_panic_block = {
	.notifier_call = vax_panic_notifier,
	.priority = INT_MIN /* may not return; must be done last */
};

/*
 * Register the CPU devices, so that /sys/devices/system/cpu/cpuN exists and
 * the topology attributes (drivers/base/topology.c) have somewhere to hang
 * themselves.  This has to happen before the device_initcall that does the
 * latter, hence arch_initcall.
 */
static int __init register_cpus(void)
{
	int i;

	for_each_possible_cpu(i) {
		struct cpu *p = kzalloc(sizeof(*p), GFP_KERNEL);

		if (!p)
			return -ENOMEM;
		register_cpu(p, i);
	}

	return 0;
}
arch_initcall(register_cpus);

void __init setup_arch(char **cmdline_p)
{
	unsigned long zones_size[MAX_NR_ZONES] = { 0, };
	unsigned long memory_end;

	atomic_notifier_chain_register(&panic_notifier_list, &vax_panic_block);

	/*
	 * Save the command line from the boot block, before it gets
	 * stomped on.
	 */
	strscpy(command_line, kernel_cmd_line, COMMAND_LINE_SIZE);
#ifdef CONFIG_CMDLINE
	if (CONFIG_CMDLINE[0]) {
		strlcat(command_line, " ", COMMAND_LINE_SIZE);
		strlcat(command_line, CONFIG_CMDLINE, COMMAND_LINE_SIZE);
	}
#endif
	*cmdline_p = command_line;
	pr_debug("kernel_cmd_line %8p\n%s\n", kernel_cmd_line, kernel_cmd_line);

	/* Get the SID */
	vax_cpu.sid = __mfpr(PR_SID);

	/*
	 * We expand the system page table in paging_init, so it comes before
	 * we hand any memory to memblock.
	 */
	paging_init();

	/*
	 * The VMB gives us a hole-free physical memory map, so the whole of
	 * it can go to memblock.  max_pfn is the number of 4k pages, as read
	 * from the RPB by the boot block.  Eventually we will get smarter and
	 * use the bad page lists provided by the console ROM to map out faulty
	 * memory.
	 */
	memory_end = (unsigned long)max_pfn << PAGE_SHIFT;
	memblock_add(0, memory_end);

	/*
	 * Everything below the kernel image belongs to the VMB, the RPB and
	 * assorted ROM scratch areas, and the kernel image itself plus the
	 * system page table that head.S built for us sits above that.
	 */
	memblock_reserve(0, KERNEL_START_PHYS);
	memblock_reserve(KERNEL_START_PHYS,
			 min((unsigned long)__pa(&_end) - KERNEL_START_PHYS,
			     memory_end - KERNEL_START_PHYS));
	memblock_reserve(__pa(SPT_BASE), SPT_SIZE);

	pr_info("VAX: %luk of memory at %08lx, kernel ends at phys %08lx, "
		"SPT at %08lx (%luk)\n",
		memory_end >> 10, 0UL, (unsigned long)__pa(&_end), SPT_BASE,
		SPT_SIZE >> 10);

	/*
	 * max_pfn is the number of 4K PTEs.  The whole of the VAX physical
	 * address space is reachable by DMA, so there is no ZONE_DMA and
	 * everything is ZONE_NORMAL.
	 */
	zones_size[ZONE_NORMAL] = max_pfn;

	/*
	 * The buddy allocator only hands out pages below max_low_pfn, and
	 * nothing else sets it for us: without this memblock_free_all()
	 * frees nothing and SLUB panics on the first page it asks for.
	 */
	max_low_pfn = max_pfn;

	free_area_init(zones_size);

	/*
	 * Set up the initial PCB.  We can refer to current because head.S
	 * has already set us up on the kernel stack of task 0.
	 */
	__mtpr(__pa(&current->thread.pcb), PR_PCBB);

	memset(&current->thread.pcb, 0, sizeof(current->thread.pcb));
	current->thread.pcb.astlvl = 4;

        /* swapper_pg_dir is a 4 x pgd_t array */
	SET_PAGE_DIR(current, swapper_pg_dir);

	/* No root filesystem yet */
	ROOT_DEV = Root_NFS;

        /*
	 * Inserted by D.A. - 8 Jun 2001 - THIS IS NECESSARY
	 * if not correct.
	 */
	flush_tlb();

	/*
	 * Identify the flock of penguins.
	 */

#ifdef __SMP__
	setup_smp();
#endif

#ifdef CONFIG_VT
#ifdef CONFIG_DUMMY_CONSOLE
	/*
	 * We need a dummy console up at cons_init time, otherwise there'll
	 * be no VTs allocated for the real fbdev console to later take over.
	 */
	conswitchp = &dummy_con;
#endif
#endif
}

