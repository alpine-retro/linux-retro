// SPDX-License-Identifier: GPL-2.0-only
/* -*- linux-c -*- ------------------------------------------------------- *
 *
 *   Copyright (C) 1991, 1992 Linus Torvalds
 *   Copyright 2007 rPath, Inc. - All Rights Reserved
 *   Copyright 2009 Intel Corporation; author H. Peter Anvin
 *
 * ----------------------------------------------------------------------- */

/*
 * Memory detection code
 */

#include "boot.h"

#ifdef CONFIG_X86_FMR
/*
 * The FMR has no memory size register this port knows of: the FM-TOWNS
 * reads port 0x5e8 and a battery RAM window, the FMR decodes neither (its
 * battery RAM is a memory window, not an I/O port), and a loader cannot
 * fill screen_info because that sits in the zero page which start_of_setup
 * clears.  The FMR loader contract therefore puts the size where
 * copy_boot_params() does pick it up: the obsolete *ram_size* field of the
 * setup header, in MiB, 0 if the loader does not know.  Without it the
 * kernel assumes the 4 MiB of the smallest FMR-50 that cscp-linux models.
 *
 * Note that BLK_DEV_RAM has historically read the same field as the start
 * of a root ramdisk; an FMR kernel does not use that path, and
 * "ramdisk_start=" overrides it if a configuration ever does.
 */
#define FMR_RAM_MB	4

void detect_memory(void)
{
	unsigned int mem = boot_params.hdr.ram_size;

	if (mem < 1)
		mem = FMR_RAM_MB;
	/* ext_mem_k holds KiB in 16 bits, so it cannot describe more than 64 MiB */
	if (mem > 64)
		mem = 64;

	/*
	 * ext_mem_k is in KiB and counts memory above 1 MiB: an FMR kernel has
	 * no E820 provider, so it falls back to
	 * e820__memory_setup_default()'s generic path, which maps
	 * [1 MiB, 1 MiB + ext_mem_k).  (The FM-TOWNS branch of that function is
	 * compiled out for FMR and stores MiB in the same field - do not copy
	 * that.)  Anything below 1 MiB is reported as a single 640 KiB region
	 * by the same code, which matches the FMR, whose 0xa0000-0xbffff is the
	 * only RAM there.
	 */
	boot_params.screen_info.ext_mem_k = (mem - 1) * 1024;
}
#elif defined(CONFIG_X86_TOWNS)
void detect_memory(void)
{
    u8 temp, high, low;
    u16 mem;

    /*
     * I/O port 0x5E8 reports the installed RAM size in MB in its
     * low 7 bits.  The F-BIOS copies this value into CMOS 0x3A5C,
     * but that copy can be stale (e.g. when the RAM size is set by
     * an emulator), so read the register itself and only fall back
     * to the CMOS fields if it reads zero.
     */
    mem = inb(0x5e8) & 0x7f;
    if (!mem) {
	temp = inb(0x3186);
	if (!temp) {
	    mem = inb(0x3a5c);
	} else {
	    high = inb(0x3188);
	    low = inb(0x318a);
	    mem = ((high<<8)+low+1)>>4;
	}
    }
    boot_params.screen_info.ext_mem_k = mem;
}
#else /* !X86_TOWNS */
#define SMAP	0x534d4150	/* ASCII "SMAP" */

static void detect_memory_e820(void)
{
	int count = 0;
	struct biosregs ireg, oreg;
	struct boot_e820_entry *desc = boot_params.e820_table;
	static struct boot_e820_entry buf; /* static so it is zeroed */

	initregs(&ireg);
	ireg.ax  = 0xe820;
	ireg.cx  = sizeof(buf);
	ireg.edx = SMAP;
	ireg.di  = (size_t)&buf;

	/*
	 * Note: at least one BIOS is known which assumes that the
	 * buffer pointed to by one e820 call is the same one as
	 * the previous call, and only changes modified fields.  Therefore,
	 * we use a temporary buffer and copy the results entry by entry.
	 *
	 * This routine deliberately does not try to account for
	 * ACPI 3+ extended attributes.  This is because there are
	 * BIOSes in the field which report zero for the valid bit for
	 * all ranges, and we don't currently make any use of the
	 * other attribute bits.  Revisit this if we see the extended
	 * attribute bits deployed in a meaningful way in the future.
	 */

	do {
		intcall(0x15, &ireg, &oreg);
		ireg.ebx = oreg.ebx; /* for next iteration... */

		/* BIOSes which terminate the chain with CF = 1 as opposed
		   to %ebx = 0 don't always report the SMAP signature on
		   the final, failing, probe. */
		if (oreg.eflags & X86_EFLAGS_CF)
			break;

		/* Some BIOSes stop returning SMAP in the middle of
		   the search loop.  We don't know exactly how the BIOS
		   screwed up the map at that point, we might have a
		   partial map, the full map, or complete garbage, so
		   just return failure. */
		if (oreg.eax != SMAP) {
			count = 0;
			break;
		}

		*desc++ = buf;
		count++;
	} while (ireg.ebx && count < ARRAY_SIZE(boot_params.e820_table));

	boot_params.e820_entries = count;
}

static void detect_memory_e801(void)
{
	struct biosregs ireg, oreg;

	initregs(&ireg);
	ireg.ax = 0xe801;
	intcall(0x15, &ireg, &oreg);

	if (oreg.eflags & X86_EFLAGS_CF)
		return;

	/* Do we really need to do this? */
	if (oreg.cx || oreg.dx) {
		oreg.ax = oreg.cx;
		oreg.bx = oreg.dx;
	}

	if (oreg.ax > 15*1024) {
		return;	/* Bogus! */
	} else if (oreg.ax == 15*1024) {
		boot_params.alt_mem_k = (oreg.bx << 6) + oreg.ax;
	} else {
		/*
		 * This ignores memory above 16MB if we have a memory
		 * hole there.  If someone actually finds a machine
		 * with a memory hole at 16MB and no support for
		 * 0E820h they should probably generate a fake e820
		 * map.
		 */
		boot_params.alt_mem_k = oreg.ax;
	}
}

static void detect_memory_88(void)
{
	struct biosregs ireg, oreg;

	initregs(&ireg);
	ireg.ah = 0x88;
	intcall(0x15, &ireg, &oreg);

	boot_params.screen_info.ext_mem_k = oreg.ax;
}

void detect_memory(void)
{
	detect_memory_e820();

	detect_memory_e801();

	detect_memory_88();
}
#endif /* CONFIG_X86_TOWNS */
