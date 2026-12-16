/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Linker script for the VAX kernel.
 *
 * The boot loaders (MOP or a disk boot block) drop the image at physical
 * KERNEL_START_PHYS and jump to its first byte, so .boot.text has to be the
 * first thing in the image.  The whole kernel is linked in S0 space at
 * PAGE_OFFSET + KERNEL_START_PHYS.
 *
 * Originally written for i386 by Martin Mares <mj@atrey.karlin.mff.cuni.cz>,
 * modified for Linux/VAX by Kenn Humborg <kenn@linux.ie>.
 */

#include <asm/cache.h>
#include <asm/page.h>
#include <asm/thread_info.h>
#include <asm-generic/vmlinux.lds.h>

/*
 * The linker script expression parser does not know about the "UL" suffixes
 * that these constants carry when they come from the C headers, so drop them
 * here.  PAGE_SHIFT and THREAD_SIZE_ORDER still come from the arch headers.
 */
#undef PAGE_SIZE
#define PAGE_SIZE (1 << PAGE_SHIFT)

/* As of 2.5.16, the jiffy counter is 64-bit and is called jiffies_64.
   For backward-compatibility, a symbol 'jiffies' needs to be aliased
   to the least-significant 32-bits of jiffies_64 */

jiffies = jiffies_64;

SECTIONS
{
	/* kernel is based in S0 space at 0x80100000 */
	. = PAGE_OFFSET + 0x100000;

	_text = .;
	_stext = .;
	__kernel_start = .;

	/*
	 * The boot code comes first.  The fact that it is linked at
	 * 0x80100000 doesn't matter because it is position independent
	 * code, and the loader relies on finding it at offset 0 of the
	 * image.
	 */
	.boot.text : AT(ADDR(.boot.text) - LOAD_OFFSET) {
		KEEP(*(.boot.text))
	}
	.boot.data : AT(ADDR(.boot.data) - LOAD_OFFSET) {
		KEEP(*(.boot.data))
	}

	/* Kernel C code starts here */
	.text : AT(ADDR(.text) - LOAD_OFFSET) {
		TEXT_TEXT
		SCHED_TEXT
		LOCK_TEXT
		IRQENTRY_TEXT
		SOFTIRQENTRY_TEXT
		KPROBES_TEXT
		*(.fixup)
		*(.gnu.warning)
	}

	_etext = .;

	EXCEPTION_TABLE(16)
	RO_DATA(PAGE_SIZE)

	/* will be freed after init */
	. = ALIGN(PAGE_SIZE);
	__init_begin = .;
	INIT_TEXT_SECTION(PAGE_SIZE)
	INIT_DATA_SECTION(16)

	/*
	 * The CPU probe table is walked before the initcalls; it lives in
	 * the init sections so that both it and the code it points at are
	 * discarded once the kernel is up.
	 */
	. = ALIGN(4);
	__init_cpumatch_start = .;
	.init.cpumatch : AT(ADDR(.init.cpumatch) - LOAD_OFFSET) {
		*(.init.cpumatch)
	}
	__init_cpumatch_end = .;

	PERCPU_SECTION(L1_CACHE_BYTES)
	__init_end = .;			/* This is end of loadable image */

	_sdata = .;
	RW_DATA(L1_CACHE_BYTES, PAGE_SIZE, THREAD_SIZE)
	_edata = .;			/* End of data section */

	BSS_SECTION(0, 0, PAGE_SIZE)
	_end = .;			/* Boot code uses this to determine
					   how much code and data to relocate */

	STABS_DEBUG
	DWARF_DEBUG
	ELF_DETAILS

	DISCARDS
	NOTES
}
