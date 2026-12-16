#ifndef _ASM_VAX_SIGCONTEXT_H
#define _ASM_VAX_SIGCONTEXT_H


/* FIXME: redo this. atp */
/* D.A. replace ptrace.h with contents of structure..
 * this is so gdb will compile */
#include <asm/psl.h>

//struct sigcontext_struct {
//	unsigned long	_unused[4];
//	int		signal;
//	unsigned long	handler;
//	unsigned long	oldmask;
//	struct pt_regs 	*regs;
//};

/* This struct is saved by setup_frame in signal.c, to keep the current context while
   a signal handler is executed. It's restored by sys_sigreturn.
   
   To keep things simple, we use pt_regs here even though normally you just specify
   the list of regs to save. Then we can use copy_from_user on the entire regs instead
   of a bunch of get_user's as well...

*/

struct sigcontext {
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
	unsigned long int r11;	/* note: we keep current in r11 */
   	unsigned long int ap;
   	unsigned long int fp;
   	unsigned long int sp;
   	unsigned long int pc;
        struct psl_fields psl;
	unsigned long oldmask;
	unsigned long usp;    /* usp before stacking this gunk on it */
};

#endif
