#ifndef _ASM_VAX_CALLSTD_H
#define _ASM_VAX_CALLSTD_H
/* VAX calling standard structures. Useful Descriptor formats are in 
 * asm/descriptor.h */
/* Copyright atp Nov 1998 */

/* VAX descriptor formats */
/* #include <asm/descriptor.h> */


struct vax_arglist {
   unsigned char argc;
   unsigned char mbz[3];
   unsigned int argv[1];	/* up to argc arguments - this is really 
				 * only a header */
};

/* stack frame used by CALLG or CALLS instr. 
 * (OpenVMS Calling standard (AA-QSBBB-TE) pg. 2-2 */

struct vax_call_frame {
   unsigned int cond;
   unsigned int mbz1:5;
   unsigned int psw:10;
   unsigned int mbz2:1;
   unsigned int save_mask:12;
   unsigned int mbz3:1;
   unsigned int calls:1;
   unsigned int align:2;
   struct vax_arglist *saved_ap;
   struct vax_call_frame *saved_fp;
   unsigned int saved_pc; 
   unsigned int saved_reg[0]; /* regs specified by bits in save_mask,
				 low regs at lower addrs */
};


#endif /* _ASM_VAX_CALLSTD_H*/
