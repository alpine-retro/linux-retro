#ifndef _VAX_PTRACE_H
#define _VAX_PTRACE_H

/* ptrace.h linux vax porting team 1998-2001 */

#include <asm/psl.h>

#define PT_R0 0
#define PT_R1 1
#define PT_R2 2
#define PT_R3 3
#define PT_R4 4
#define PT_R5 5
#define PT_R6 6
#define PT_R7 7
#define PT_R8 8
#define PT_R9 9
#define PT_R10 10
#define PT_R11 11
#define PT_AP 12
#define PT_FP 13
#define PT_SP 14
#define PT_PC 15
#define PT_PSL 16
#define PT_USP 20


/*
 * This struct defines the way the registers are stored on the
 * stack during a system call.
 */
struct pt_regs {
	unsigned long int r0;
	unsigned long int r1;
	unsigned long int r2;
	unsigned long int r3;
	unsigned long int r4;
	unsigned long int r5;
	unsigned long int r6;
	unsigned long int r7;
	unsigned long int r8;
	unsigned long int r9;
	unsigned long int r10;
	unsigned long int r11;
	unsigned long int ap;
	unsigned long int fp;
	unsigned long int sp;
	unsigned long int pc;
	struct psl_fields psl;
};

struct user_regs_struct {
	unsigned long int r0;
	unsigned long int r1;
	unsigned long int r2;
	unsigned long int r3;
	unsigned long int r4;
	unsigned long int r5;
	unsigned long int r6;
	unsigned long int r7;
	unsigned long int r8;
	unsigned long int r9;
	unsigned long int r10;
	unsigned long int r11;
	unsigned long int ap;
	unsigned long int fp;
	unsigned long int sp;
	unsigned long int pc;
	struct psl_fields psl;
};
/*
 * OK, this may need a FIXME: later. user_regs_struct is the
 * regs structure expected by userspace. see comment in asm-i386/user.h
 */

/* Arbitrarily choose the same ptrace numbers as used by the Sparc code. */
#define PTRACE_GETREGS		12
#define PTRACE_SETREGS		13
#define PTRACE_GETFPREGS	14
#define PTRACE_SETFPREGS	15

#ifdef __KERNEL__

#define user_mode(regs) ((regs)->psl.accmode == PSL_MODE_USER) 

#define instruction_pointer(regs) ((regs)->pc)
#define profile_pc(regs) instruction_pointer(regs)

extern void hex_dump(void *, unsigned int);
extern void show_regs(struct pt_regs *);
extern void show_cpu_regs(void);
extern void dump_cur_regs(unsigned int frames);
extern void vax_dump_stack(unsigned int frames);

#define DUMP_STACK_CURRENT	0
#define DUMP_STACK_CALLER	1

#define DUMP_REGS_CURRENT	0
#define DUMP_REGS_CALLER	1

/* extra stuff for binfmt_aout */
#define START_DATA(u)    (u.start_data) 

#endif /* __KERNEL__ */

#endif /* _VAX_PTRACE_H */
