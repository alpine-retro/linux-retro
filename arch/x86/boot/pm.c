// SPDX-License-Identifier: GPL-2.0-only
/* -*- linux-c -*- ------------------------------------------------------- *
 *
 *   Copyright (C) 1991, 1992 Linus Torvalds
 *   Copyright 2007 rPath, Inc. - All Rights Reserved
 *
 * ----------------------------------------------------------------------- */

/*
 * Prepare the machine for transition to protected mode.
 */

#include "boot.h"
#include <asm/desc_defs.h>
#include <asm/segment.h>

/*
 * Invoke the realmode switch hook if present; otherwise
 * disable all interrupts.
 */
static void realmode_switch_hook(void)
{
	if (boot_params.hdr.realmode_swtch) {
		asm volatile("lcallw *%0"
			     : : "m" (boot_params.hdr.realmode_swtch)
			     : "eax", "ebx", "ecx", "edx");
	} else {
		asm volatile("cli");
#ifdef CONFIG_X86_TOWNS
		outb(0x08, 0x20); /* Disable NMI */
#elif defined(CONFIG_X86_FMR)
		/*
		 * No NMI disable of this kind: 0x70 is the data port of the
		 * RTC (a cscp-linux fmr70 run showed the PC/AT write landing
		 * there) and 0x20 is the address mask.  fmr_prepare_boot()
		 * has already masked both interrupt controllers.
		 */
#else
		outb(0x80, 0x70); /* Disable NMI */
#endif
		io_delay();
	}
}

/*
 * Disable all interrupts at the legacy PIC.
 */
#if !defined(CONFIG_X86_TOWNS) && !defined(CONFIG_X86_FMR)
static void mask_all_interrupts(void)
{
	outb(0xff, 0xa1);	/* Mask all interrupts on the secondary PIC */
	io_delay();
	outb(0xfb, 0x21);	/* Mask all but cascade on the primary PIC */
	io_delay();
}
#endif /* CONFIG_X86_TOWNS || CONFIG_X86_FMR */

/*
 * Reset IGNNE# if asserted in the FPU.
 */
#if !defined(CONFIG_X86_TOWNS) && !defined(CONFIG_X86_FMR)
static void reset_coprocessor(void)
{
	outb(0, 0xf0);
	io_delay();
	outb(0, 0xf1);
	io_delay();
}
#endif /* CONFIG_X86_TOWNS || CONFIG_X86_FMR */

/*
 * prepare for reset TOWNS
 */
#ifdef CONFIG_X86_TOWNS
static void towns_prepare_reset(void)
{
    outb(0x00, 0x20);	// NMI vector write enable

    asm volatile(
		 "movb	$0x19,%%al;"	/*  initialization sequence */
		 "outb	%%al,$0x00;"	/*  send it to 8259A-1 */
		 ".word	0x00eb,0x00eb;"	/*  jmp $+2, jmp $+2 */
		 "outb	%%al,$0x10;"	/*  and to 8259A-2 */
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x20,%%al;"	/*  start of hardware int's (0x20) */
		 "outb	%%al,$0x02;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x28,%%al;"	/*  start of hardware int's 2 (0x28) */
		 "outb	%%al,$0x12;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x80,%%al;"	/*  8259-1 is master */
		 "outb	%%al,$0x02;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x07,%%al;"	/*  8259-2 is slave */
		 "outb	%%al,$0x12;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x0d,%%al;"	/*  8086 mode for both */
		 "outb	%%al,$0x02;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x09,%%al;"	/*  8086 mode for both */
		 "outb	%%al,$0x12;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0xFF,%%al;"	/*  mask off all interrupts for now */
		 "outb	%%al,$0x12;"
		 ".word	0x00eb,0x00eb;"
		 "movb	$0x7F,%%al;"	/*  mask all irq's but irq7 which */
		 "outb	%%al,$0x02;"	/*  is cascaded */

		 /* 	DMA controler setup */

		 "movb	$0x0f,%%al;"
		 "outb	%%al,$0xaf;"
		 "movb	$0x03,%%al;"
		 "outb	%%al,$0xa0;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0xa9;"
		 "movb	$0x20,%%al;"
		 "outb	%%al,$0xa8;"
		 "movb	$0x80,%%al;"	/*  timer int off */
		 "outb	%%al,$0x60;"

		 /* 	Shadow */

		 "movw	$0x404,%%dx;"	/*  0xc0000-0xeffff RAM */
		 "movb	$0x80,%%al;"
		 "outb	%%al,%%dx;"
		 "movw	$0x480,%%dx;"	/*  0xf8000-0xfffff RAM */
		 "movb	$0x02,%%al;"
		 "outb	%%al,%%dx;"
		 : : : "memory");
}
#endif /* CONFIG_X86_TOWNS */

/*
 * Set up the GDT
 */

struct gdt_ptr {
	u16 len;
	u32 ptr;
} __attribute__((packed));

static void setup_gdt(void)
{
	/* There are machines which are known to not boot with the GDT
	   being 8-byte unaligned.  Intel recommends 16 byte alignment. */
	static const u64 boot_gdt[] __attribute__((aligned(16))) = {
		/* CS: code, read/execute, 4 GB, base 0 */
		[GDT_ENTRY_BOOT_CS] = GDT_ENTRY(DESC_CODE32, 0, 0xfffff),
		/* DS: data, read/write, 4 GB, base 0 */
		[GDT_ENTRY_BOOT_DS] = GDT_ENTRY(DESC_DATA32, 0, 0xfffff),
		/* TSS: 32-bit tss, 104 bytes, base 4096 */
		/* We only have a TSS here to keep Intel VT happy;
		   we don't actually use it for anything. */
		[GDT_ENTRY_BOOT_TSS] = GDT_ENTRY(DESC_TSS32, 4096, 103),
	};
	/* Xen HVM incorrectly stores a pointer to the gdt_ptr, instead
	   of the gdt_ptr contents.  Thus, make it static so it will
	   stay in memory, at least long enough that we switch to the
	   proper kernel GDT. */
	static struct gdt_ptr gdt;

	gdt.len = sizeof(boot_gdt)-1;
	gdt.ptr = (u32)&boot_gdt + (ds() << 4);

	asm volatile("lgdtl %0" : : "m" (gdt));
}

/*
 * Set up the IDT
 */
static void setup_idt(void)
{
	static const struct gdt_ptr null_idt = {0, 0};
	asm volatile("lidtl %0" : : "m" (null_idt));
}

/*
 * Actual invocation sequence
 */
void go_to_protected_mode(void)
{
	/* Hook before leaving real mode, also disables interrupts */
	realmode_switch_hook();

	/* Enable the A20 gate */
#if !defined(CONFIG_X86_TOWNS) && !defined(CONFIG_X86_FMR)
	if (enable_a20()) {
		puts("A20 gate not responding, unable to boot...\n");
		die();
	}
#endif /* CONFIG_X86_TOWNS || CONFIG_X86_FMR */

#ifdef CONFIG_X86_TOWNS
	/* prepare for reset */
	towns_prepare_reset();
#elif defined(CONFIG_X86_FMR)
	/*
	 * The interrupt controllers, the timer gate and the address mask were
	 * set up in main() by fmr_prepare_boot().  Do not write 0x21, 0xa1,
	 * 0x70 or 0xf0/0xf1 here: on this machine they are other devices.
	 */
#else /* ! X86_TOWNS && ! X86_FMR */
	/* Reset coprocessor (IGNNE#) */
	reset_coprocessor();

	/* Mask all interrupts in the PIC */
	mask_all_interrupts();
#endif /* CONFIG_X86_TOWNS */

	/* Actual transition to protected mode... */
	setup_idt();
	setup_gdt();
	protected_mode_jump(boot_params.hdr.code32_start,
			    (u32)&boot_params + (ds() << 4));
}
