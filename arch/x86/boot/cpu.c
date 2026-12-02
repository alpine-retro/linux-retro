// SPDX-License-Identifier: GPL-2.0-only
/* -*- linux-c -*- ------------------------------------------------------- *
 *
 *   Copyright (C) 1991, 1992 Linus Torvalds
 *   Copyright 2007-2008 rPath, Inc. - All Rights Reserved
 *
 * ----------------------------------------------------------------------- */

/*
 * arch/x86/boot/cpu.c
 *
 * Check for obligatory CPU features and abort if the features are not
 * present.
 */

#include "boot.h"
#include "cpustr.h"

#ifndef CONFIG_X86_TOWNS
static char *cpu_name(int level)
{
	static char buf[6];

	if (level == 64) {
		return "x86-64";
	} else {
		if (level == 15)
			level = 6;
		sprintf(buf, "i%d86", level);
		return buf;
	}
}

static void show_cap_strs(u32 *err_flags)
{
	int i, j;
	const unsigned char *msg_strs = (const unsigned char *)x86_cap_strs;
	for (i = 0; i < NCAPINTS; i++) {
		u32 e = err_flags[i];
		for (j = 0; j < 32; j++) {
			if (msg_strs[0] < i ||
			    (msg_strs[0] == i && msg_strs[1] < j)) {
				/* Skip to the next string */
				msg_strs += 2;
				while (*msg_strs++)
					;
			}
			if (e & 1) {
				if (msg_strs[0] == i &&
				    msg_strs[1] == j &&
				    msg_strs[2])
					printf("%s ", msg_strs+2);
				else
					printf("%d:%d ", i, j);
			}
			e >>= 1;
		}
	}
}

int validate_cpu(void)
{
	u32 *err_flags;
	int cpu_level, req_level;

	check_cpu(&cpu_level, &req_level, &err_flags);

	if (cpu_level < req_level) {
		printf("This kernel requires an %s CPU, ",
		       cpu_name(req_level));
		printf("but only detected an %s CPU.\n",
		       cpu_name(cpu_level));
		return -1;
	}

	if (err_flags) {
		puts("This kernel requires the following features "
		     "not present on the CPU:\n");
		show_cap_strs(err_flags);
		putchar('\n');
		return -1;
	} else if (check_knl_erratum()) {
		return -1;
	} else {
		return 0;
	}
}
#endif /* CONFIG_X86_TOWNS */

#ifdef CONFIG_X86_TOWNS
void towns_cyrix_hack(void)
{
#ifdef CONFIG_CTRL_WAIT
    /* set Memory wait */
    asm volatile("inb	$0x31,%%al;"	// check Machine-ID
		 "cmpb	$0x05,%%al;"
		 "jae	2f;" // TOWNS II
		 "btrw	$0x00,%%ax;"
		 "jnc	1f;" // notTOWNES
		 "btcw	$0x01,%%ax;"
		 "jc	1f;" // notTOWNES
		 "shlb	$0x01,%%al;"	// sal = shl??
		 "movw	$0x05e0,%%dx;"
		 "outb	%al,%dx;"	// set DRAM wait
		 "jmp	3f;" // CTRL_WAIT end
		 "1:;" // notTOWNES:
		 "sarb	$0x01,%%al;"
		 "andb	$0x01,%%al;"
		 "movw	$0x05e2,%%dx;"
		 "outb	%%al,%%dx;"	// set DRAM wait
		 "andb	%%al,%%al;"
		 "jne	3f;" // CTRL_WAIT end
		 "movb	$0x03,%%al;"
		 "movw	$0x05e6,%%dx;"
		 "outb	%%al,%%dx;"	// set VRAM wait
		 "jmp	3f;" // CTRL_WAIT end
		 "2:;" // TOWNSII
		 "xorb	%%al,%%al;"
		 "movw	$0x05ec,%%dx;"
		 "outb	%%al,%%dx;"	// set NORMAL mode
		 "movw	$0x05e2,%%dx;"
		 "outb	%%al,%%dx;"	// set DRAM wait
		 "movw	$0x05e6,%%dx;"
		 "outb	%%al,%%dx;"	// set VRAM wait
		 "incb	%%al;"
		 "movw	$0x05ec,%%dx;"
		 "outb	%%al,%%dx;"	// set FAST mode
		 "3:;" // CTRL_WAIT end
		 : : : "memory");
#endif /* CONFIG_CTRL_WAIT */


#ifdef CONFIG_CTRL_CYRIX
    /* setup the CX486SLC/DLC/DRX2(Cyrix) cache */
    asm volatile("inb	$0x30,%%al;"
		 "andb	$0x07,%%al;"
		 "cmpb	$0x01,%%al;"	// check CPU ID
		 "jne	1f;"
		 "movw	$0x3c24,%%dx;"
		 "inb	%%dx,%%al;"
		 "cmpb	$0x04,%%al;"	// check component ID
		 "jne	1f;"
		 "incw	%%dx;"
		 "incw	%%dx;"
		 "inb	%%dx,%%al;"
		 "sarb	$0x05,%%al;"
		 "movb	%%al,%%cl;"
		 //
		 "cli;"
		 //
		 "movl	%%cr0,%%eax;"
		 "orl	$0x40000000,%%eax;"
		 "movl	%%eax,%%cr0;"
		 "invd;"
		 //
		 "movb	$0xc0,%%al;"
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"	// clear CCR0
		 "outb	%%al,$0x23;"
		 //
		 "andb	%%cl,%%cl;"
		 "je	2f;" // ncr1
		 "movb	$0xc4,%%al;"	// Clear NCR1, A31-A24 (486DLC/DRX2)
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 "jmp	2f;" // ncr1
		 //
		 "1:	jmp	3f;"
		 //
		 "2:;" // ncr1:
		 "movb	$0xc5,%%al;"	// Clear NCR1, A23-A16
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "movb	$0xc6,%%al;"	// Clear NCR1, A15-A12 and block size
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "andb	%%cl,%%cl;"
		 "je	4f;" // ncr2
		 "movb	$0xc7,%%al;"	// Clear NCR2, A31-A24 (486DLC/DRX2)
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 "jmp	4f;" // ncr2
		 //
		 "3:	jmp	5f;"
		 //
		 "4:;" // ncr2:
		 "movb	$0xc8,%%al;"	// Clear NCR2, A23-A16
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "movb	$0xc9,%%al;"	// Clear NCR2, A15-A12 and block size
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "andb	%%cl,%%cl;"
		 "je	6f;" // ncr3
		 "movb	$0xca,%%al;"	// Clear NCR3, A31-A24 (486DLC/DRX2)
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 "jmp	6f;" // ncr3
		 //
		 "5:	jmp	7f;"
		 //
		 "6:;" // ncr3:
		 "movb	$0xcb,%%al;"	// Clear NCR3, A23-A16
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "movb	$0xcc,%%al;"	// Clear NCR3, A15-A12 and block size
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "andb	%%cl,%%cl;"
		 "je	8f;" // ncr4
		 "movb	$0xcd,%%al;"	// Clear NCR4, A31-A24 (486DLC/DRX2)
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 "jmp	8f;" // ncr4
		 //
		 "7:	jmp	9f;" // cyrixend
		 //
		 "8:;" //  ncr4:
		 "movb	$0xce,%%al;"	// Clear NCR4, A23-A16
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "movb	$0xcf,%%al;"	// Clear NCR4, A15-A12 and block size
		 "outb	%%al,$0x22;"
		 "movb	$0x00,%%al;"
		 "outb	%%al,$0x23;"
		 //
		 "movl	%%cr0,%%ebx;"
		 "andl	$0x9fffffff,%%ebx;"
		 "movl	%%ebx,%%cr0;"
		 //
		 "9:;" // cyrixend:
#endif /* CONFIG_CTRL_CYRIX */
}
#endif /* CONFIG_X86_TOWNS */
