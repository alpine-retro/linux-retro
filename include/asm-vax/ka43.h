/* 
 * $Id$
 *
 * Definitions for KA43 CPU (VAXstation 3100m76).
 *
 * Taken from NetBSD
 *
 *  atp. jun 01 machine check stuff lifted from NetBSD. Thanks ragge!.
 * 
 */

#ifndef __VAX_KA43_H
#define __VAX_KA43_H

/* Fixed addresses in CPU's physical memory map */

#define KA43_CH2_BASE   0x10000000      /* 2nd level cache data area */
#define KA43_CH2_END    0x1FFFFFFF
#define KA43_CH2_SIZE   0x10000000

#define KA43_CPU_BASE   0x20080000      /* so called "CPU registers" */
#define KA43_CPU_END    0x200800FF
#define KA43_CPU_SIZE        0x100

#define KA43_NWA_BASE   0x20090000      /* Network Address ROM */
#define KA43_NWA_END    0x2009007F
#define KA43_NWA_SIZE         0x80

#define KA43_SER_BASE   0x200A0000      /* Serial line controller */
#define KA43_SER_END    0x200A000F
#define KA43_SER_SIZE         0x10

#define KA43_WAT_BASE   0x200B0000      /* TOY clock and NV-RAM */
#define KA43_WAT_END    0x200B00FF
#define KA43_WAT_SIZE        0x100

#define KA43_SC1_BASE   0x200C0080      /* 1st SCSI Controller Chip */
#define KA43_SC1_END    0x200C009F
#define KA43_SC1_SIZE         0x20

#define KA43_SC2_BASE   0x200C0180      /* 2nd SCSI Controller Chip */
#define KA43_SC2_END    0x200C019F
#define KA43_SC2_SIZE         0x20

#define KA43_SCS_BASE   0x200C0000      /* area occupied by SCSI 1+2 */
#define KA43_SCS_END    0x200C01FF
#define KA43_SCS_SIZE        0x200

#define KA43_LAN_BASE   0x200E0000      /* LANCE chip registers */
#define KA43_LAN_END    0x200E0007
#define KA43_LAN_SIZE         0x08

#define KA43_CUR_BASE   0x200F0000      /* Monochrome video cursor chip */
#define KA43_CUR_END    0x200F003C
#define KA43_CUR_SIZE         0x40

#define KA43_DMA_BASE   0x202D0000      /* 128KB Data Buffer */
#define KA43_DMA_END    0x202EFFFF
#define KA43_DMA_SIZE      0x20000

#define KA43_CT2_BASE   0x21000000      /* 2nd level cache tag area */
#define KA43_CT2_END    0x2101FFFF
#define KA43_CT2_SIZE      0x20000
#define KA43_CH2_CREG   0x21100000      /* 2nd level cache control register */

#define KA43_VME_BASE   0x30000000
#define KA43_VME_END    0x3003FFFF
#define KA43_VME_SIZE      0x40000

#define KA43_DIAGMEM    0x28000000

/* Cache defines  Primary Cachce */
#define KA43_PCS_ENABLE  0x00000002	/* Enable primary cache */
#define KA43_PCS_FLUSH   0x00000004     /* Flush cache */
#define KA43_PCS_REFRESH 0x00000008	/* Enable refresh */

#define KA43_PCTAG_TAG          0x1FFFF800      /* bits 11-29 */
#define KA43_PCTAG_PARITY       0x40000000
#define KA43_PCTAG_VALID        0x80000000

/* Cache define Secondary Cache */
#define KA43_SESR_CENB  0x00000001      /* Cache Enable */
#define KA43_SESR_SERR  0x00000002
#define KA43_SESR_LERR  0x00000004
#define KA43_SESR_CERR  0x00000008
#define KA43_SESR_DIRTY 0x00000010
#define KA43_SESR_MISS  0x00000020
#define KA43_SESR_DPE   0x00000040      /* Dal Parity Error */
#define KA43_SESR_TPE   0x00000080      /* Tag Parity Error */
#define KA43_SESR_WSB   0x00010000
#define KA43_SESR_CIEA  0x7FFC0000


#define PR_PCTAG 124
#define PR_PCIDX 125
#define PC_PCERR 126
#define PR_PCSTS 127

/* Bits in ka43_cpu_regs.parctl */
#define KA43_PCTL_DPEN 0x00000001      /* DMA parity enable (bit 0) */
#define KA43_PCTL_CPEN 0x00000002      /* CPU Parity enable (bit 1) */
#define KA43_PCTL_DMA  0x01000000      /* LANCE DMA control (bit 24) */

#ifndef __ASSEMBLY__

struct ka43_cpu_regs {
	unsigned long hltcod;         /* Halt Code Register */
	unsigned long pad2;           
	unsigned long pad3;           
	unsigned char intreg[4];      /* Four 1-byte registers */
	unsigned short diagdsp;        /* Diagnostic display register */
	unsigned short pad4;
	unsigned long parctl;         /* Parity Control Register */
	unsigned short pad5;
	unsigned short pad6;
	unsigned short pad7;
	unsigned short diagtme;        /* Diagnostic time register */
};

struct ka43_mcframe {           /* Format of KA43 machine check frame: */
           int     mc43_bcnt;      /* byte count, always 24 (0x18) */
           int     mc43_code;      /* machine check type code and restart bit */
           int     mc43_addr;      /* most recent (faulting?) virtual address */
           int     mc43_viba;      /* contents of VIBA register */
           int     mc43_sisr;      /* ICCS bit 6 and SISR bits 15:0 */
           int     mc43_istate;    /* internal state */
           int     mc43_sc;        /* shift count register */
           int     mc43_pc;        /* trapped PC */
           int     mc43_psl;       /* trapped PSL */
};

#define KA43_MC_RESTART 0x00008000      /* Restart possible*/
#define KA43_PSL_FPDONE 0x00010000      /* First Part Done */

static char *ka43_mctype[] = {
           "no error (0)",                 /* Code 0: No error */
           "FPA: protocol error",          /* Code 1-5: FPA errors */
           "FPA: illegal opcode",
           "FPA: operand parity error",
           "FPA: unknown status",
           "FPA: result parity error",
           "unused (6)",                   /* Code 6-7: Unused */
           "unused (7)",
           "MMU error (TLB miss)",         /* Code 8-9: MMU errors */
           "MMU error (TLB hit)",
           "HW interrupt at unused IPL",   /* Code 10: Interrupt error */
           "MOVCx impossible state",       /* Code 11-13: Microcode errors */
           "undefined trap code (i-box)",
           "undefined control store address",
           "unused (14)",                  /* Code 14-15: Unused */
           "unused (15)",
           "PC tag or data parity error",  /* Code 16: Cache error */
           "data bus parity error",        /* Code 17: Read error */
           "data bus error (NXM)",         /* Code 18: Write error */
           "undefined data bus state",     /* Code 19: Bus error */
};
#define MC43_MAX        19

#endif /* __ASSEMBLY */

extern void ka43_diagmem_remap(unsigned long int address, unsigned long int size);

#endif /* __VAX_KA43_H */

