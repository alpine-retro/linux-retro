
#ifndef _VAX_SCB_H
#define _VAX_SCB_H

#include <asm/irq.h>

/* system control block definition pg. 243-244 VAX Architecture HB */
/* This is the first page of the scb only. Each machine type has its 
 * own different subsequent pages. */
/* atp Dec 1998 */

struct vax_scb {
	void *passrel;		/* 00 passive release 	*/		
   	void *mcheck;		/* 01 machine check */
   	void *ksp_inval;	/* 02 kernel stack invalid */
   	void *pwrfail;		/* 03 power failure        */
   	void *resinstr;		/* 04 Opcodes res->DEC + privileged instr fault*/
   	void *xfc;		/* 05 XFC instr */
   	void *resop;		/* 06 reserved operand */
   	void *resam;		/* 07 reserved addressing mode */

   	void *accvio;		/* 08 access violation */
   	void *trans_inval;	/* 09 translation invalid */
   	void *tpend;		/* 0a trace pending */
   	void *bpt;		/* 0b breakpoint */
   	void *compat;		/* 0c compatibility mode */
   	void *arith;		/* 0d arithmetic trap or fault */
   	void *rsv1;		/* 0e reserved to DEC */
   	void *rsv2;		/* 0f reserved to DEC */

   	void *chmk;		/* 10 change mode to kernel trap - SYSCALL */
   	void *chme;		/* 11 change mode to exec trap - unused */
   	void *chms;		/* 12 change mode to supervisor - unused (DCL anyone?) */
   	void *chmu;		/* 13 change mode to user - ? */
   	void *buserr[5];	/* 14 - 18 bus or memory error */
   	void *rsv3[7];		/* 19 - 1f unused/reserved to DEC */

   	void *rsv4;		/* 20 unused/reserved to DEC */
   	void *intvec[15];	/* 21 - 2f software interrupts 0x1->0xf */

   	void *timer;		/* 30 interval timer */
   	void *rsv5;		/* 31 unused/reserved to DEC */
	void *subset;		/* 32 subset arch emulation request */
   	void *susp_emul;	/* 33 suspended emulation ?? */
   	void *rsv6[8];		/* 34 - 3b unused/reserved to DEC/owners */

   	void *con_str_rcv;	/* 3c console storage receive (11/750,11/730)*/
   	void *con_str_xmt;	/* 3d console storage xmit (11/750,11/730) */
   	void *con_term_rcv;	/* 3e console terminal receive (11/750,11/730)*/
   	void *con_term_xmt;	/* 3f console terminal xmit (11/750,11/730) */

        void *adapter[0x40];	/* 40 - 7f adapter vectors */
};

#define SCB_PASSREL       0x00
#define SCB_MCHECK        0x01
#define SCB_KSP_INVAL     0x02
#define SCB_PWRFAIL       0x03
#define SCB_RESINSTR      0x04
#define SCB_XFC           0x05
#define SCB_RESOP         0x06
#define SCB_RESAM         0x07

#define SCB_ACCVIO        0x08
#define SCB_TRANS_INVAL   0x09
#define SCB_TPEND         0x0a
#define SCB_BPT           0x0b
#define SCB_COMPAT        0x0c
#define SCB_ARITH         0x0d

#define SCB_CHMK          0x10
#define SCB_CHME          0x11
#define SCB_CHMS          0x12
#define SCB_CHMU          0x13
#define SCB_BUSERR1       0x14
#define SCB_BUSERR2       0x15
#define SCB_MEMCORR	  0x15  /* corrected read memory handler */
#define SCB_BUSERR3       0x16
#define SCB_BUSERR4       0x17
#define SCB_BUSERR5       0x18

#define SCB_SOFTINT1      0x21
#define SCB_SOFTINT2      0x22
#define SCB_SOFTINT3      0x23
#define SCB_SOFTINT4      0x24
#define SCB_SOFTINT5      0x25
#define SCB_SOFTINT6      0x26
#define SCB_SOFTINT7      0x27
#define SCB_SOFTINT8      0x28
#define SCB_SOFTINT9      0x29
#define SCB_SOFTINTA      0x2a
#define SCB_SOFTINTB      0x2b
#define SCB_SOFTINTC      0x2c
#define SCB_SOFTINTD      0x2d
#define SCB_SOFTINTE      0x2e
#define SCB_SOFTINTF      0x2f

#define SCB_TIMER         0x30
#define SCB_SUBSET        0x32
#define SCB_SUSP_EMUL     0x33

#define SCB_CON_STR_RCV   0x3c
#define SCB_CON_STR_XMT   0x3d
#define SCB_CON_TERM_RCV  0x3e
#define SCB_CON_TERM_XMT  0x3f

union scb_and_device_vectors {
        struct vax_scb scb;
        unsigned char *vectors[NR_IRQS];
};

/* Defined in kernel/interrupt.c */
extern union scb_and_device_vectors scb;

/* This macro can be used as both an lvalue and an rvalue */
#define SCB_VECTOR(vec_num) scb.vectors[vec_num]
	   
#endif // _VAX_SCB_H
