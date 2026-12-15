#ifndef __ASM_VAX_ELF_H
#define __ASM_VAX_ELF_H

#include <uapi/linux/elf-em.h>

/* The generic machine list has no entry for us. */
#ifndef EM_VAX
#define EM_VAX			75
#endif

/*
 * ELF register definitions..
 * 
 * added atp Jan 2001. 
 * 
 */

#include <asm/ptrace.h>
#include <asm/user.h>

#define	R_VAX_32	1
#define	R_VAX_PC32	4
#define	R_VAX_GOT32	7
#define	R_VAX_PLT32	13

typedef unsigned long elf_greg_t;

/* 15 general registers plus pc */
#define ELF_NGREG 16 
typedef elf_greg_t elf_gregset_t[ELF_NGREG];
/* FIXME: fpregs. */
typedef double elf_fpreg_t;
typedef elf_fpreg_t elf_fpregset_t[2];

/*
 * This is used to ensure we don't load something for the wrong architecture.
 */
#define elf_check_arch(x) ((x)->e_machine == EM_VAX)

/*
 * These are used to set parameters in the core dumps.
 */
#define ELF_CLASS	ELFCLASS32
#define ELF_DATA	ELFDATA2LSB
#define ELF_ARCH	EM_VAX

/* SVR4/i386 ABI (pages 3-31, 3-32) says that when the program starts %edx
   contains a pointer to a function which might be registered using `atexit'.
   This provides a mean for the dynamic linker to call DT_FINI functions for
   shared libraries that have been loaded before the code runs.

   A value of 0 tells we have no such handler. 
 
   Alpha uses this as an atexit flag too, and so shall we. 

 */
#define ELF_PLAT_INIT(_r, load_addr) 	_r->r0 = 0


#define USE_ELF_CORE_DUMP
/* hmm, pagelets.... */
#define ELF_EXEC_PAGESIZE	PAGE_SIZE

/* This is the location that an ET_DYN program is loaded if exec'ed.  Typical
   use of this is to invoke "./ld.so someprog" to test out a new version of
   the loader.  We need to make sure that it is out of the way of the program
   that it will "exec", and that there is sufficient room for the brk.  */

/* FIXME: A more sensible solution, given our need to keep virtual 
 * address space reasonably contiguous would be good. atp jan 2001 */

#define ELF_ET_DYN_BASE         (2 * TASK_SIZE / 3)

/*
 * The user stack lives at the top of P1 space, just below the S0 boundary
 * that separates user and kernel addresses.
 */
#define STACK_TOP		TASK_SIZE
#define STACK_TOP_MAX		TASK_SIZE

/* Wow, the "main" arch needs arch dependent functions too.. :) */

/* regs is struct pt_regs, pr_reg is elf_gregset_t (which is
   now struct_user_regs, they are different) 
 * - atp at present (jan 2001) struct pt_regs and struct user_regs_struct 
 * (see ptrace.h and user.h) are both the same. So this is a null op really.
 *  However I'm keeping it here for when we need to modify it.
 */

/*#define ELF_CORE_COPY_REGS(pr_reg, regs)		\
	pr_reg[0] = regs->r0;				\
	pr_reg[1] = regs->r1;				\
	pr_reg[2] = regs->r2;				\
	pr_reg[3] = regs->r3;				\
	pr_reg[4] = regs->r4;				\
	pr_reg[5] = regs->r5;				\
	pr_reg[6] = regs->r6;				\
	pr_reg[7] = regs->r7;				\
	pr_reg[8] = regs->r8;				\
	pr_reg[9] = regs->r9;				\
	pr_reg[10] = regs->r10;				\
	pr_reg[11] = regs->r11;				\
	pr_reg[12] = regs->ap;				\
	pr_reg[13] = regs->fp;				\
	pr_reg[14] = regs->sp;				\
	pr_reg[15] = regs->pc;				\
	pr_reg[16] = regs->psl;
*/
/* This yields a mask that user programs can use to figure out what
   instruction set this CPU supports.  This could be done in user space,
   but it's not easy, and we've already done it here.  */

/* FIXME: This needs an addition to the vax mv structure,
 *        if there is any point in testing for subsetting etc..*/ 
#define ELF_HWCAP	(0)

/* No platform specific library directory yet. */
#define ELF_PLATFORM	NULL

/* This yields a string that ld.so will use to load implementation
   specific libraries for optimization.  This is more specific in
   intent than poking at uname or /proc/cpuinfo.

   For the moment, we have only optimizations for the Intel generations,
   but that could change... */


#endif
