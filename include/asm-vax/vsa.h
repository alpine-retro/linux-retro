/*
 * $Id$
 */

#ifndef _ASM_VAX_VSA_H
#define _ASM_VAX_VSA_H

struct vs_cpu {
	unsigned long vs_hltcod;
	unsigned long vc_410msr;
        unsigned long vc_410cear;     /* VS2K */
        unsigned char vc_intmsk;      /* Interrupt mask register */
        unsigned char vc_vdcorg;      /* Mono display origin */
        unsigned char vc_vdcsel;      /* Video interrupt select */
        unsigned char vc_intreq;      /* Interrupt request register */
#define vc_intclr vc_intreq
  unsigned short vc_diagdsp;
  unsigned short pad4;
  unsigned long vc_parctl;
#define vc_bwf0 vc_parctl
  unsigned short pad5;
  unsigned short pad6;
  unsigned short vc_diagtimu;
  unsigned short vc_diagtme;
#define vc_diagtimm vc_diagtme
};

extern int vsbus_setup(void);
extern int vsbus_enable_int(int bit_nr);
extern int vsbus_disable_int(int bit_nr);
extern int vsbus_clear_int(int bit_nr);
extern int vsbus_probe_irq(void);
extern int vsbus_probe_irq_on(void);
extern unsigned char vsbus_probe_irq_report(void);



#define VSA_CLOCK_BASE	 0x200b0000
#define VSA_BASE_REGS 0x20080000
#define VSA_KA55_BASE_REGS 0x25c00000


#endif
