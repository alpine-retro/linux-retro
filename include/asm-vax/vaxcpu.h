#ifndef _VAX_CPU_H
#define _VAX_CPU_H

#ifndef __ASSEMBLY__
#include <asm/psl.h>
#endif /* !__ASSEMBLY__ */

/* cpu.h family defines - architected values (VAX arch ref man p284&app B*/

/* SID register. Top byte is the system ID. */
/* Other bytes in SID are system dependent. */
/* 		e.g. for CVAX, low byte is microcode rev. level. */

/* Chip SERIES  -- from SID register */
/* First set from table 8.2 pg 284 */
#define VAX_780		1	/* also 785 */
#define VAX_750		2
#define VAX_730		3
#define VAX_8600	4
#define VAX_UVAX1	7       /* 5 & 6 reserved */
#define VAX_UVAX2	8
/* f. hardware manuals & ultrix headers + other bits. */
#define VAX_CVAX	10
#define	VAX_RIGEL	11
#define VAX_MARIAH	18 	
#define VAX_NVAX	19
#define VAX_SOC		20

#define VAX_SID_FAMILY_MASK	0xff000000
#define VAX_SID_FAMILY_SHIFT	24
#define VAX_SID_FAMILY_SIZE	8

/* Chip Model/System Type */
/* from PROM/SIDEX */
/* Listed are the ones I have access to. (atp) */

/* for CVAX */
#define VAX_CPU_420	0x0A000004      /* 3100 (low models) */

/* Rigel. */
#define VAX_CPU_43	0x0B000004      /* 3100m76 */

/* Maria */
#define VAX_CPU_46	0x12000004      /* 4000/60 */

/* VLC */
#define VAX_CPU_48	0x14000004	/* 4000/VLC (KA48) */

/* SOC */
#define VAX_CPU_660	0x14000006	/* VAXserver 4000-200 (KA660-B) */
#define VAX_CPU_VXT	0x14000006      /* VXT2000 - from NetBSD */

/*****************************************************************************/
/* Definitions for MicroVAX I family CPUs */

/* System ID register fields */

#define UVAX1_SID_HWREV_MASK	0x000000ff
#define UVAX1_SID_HWREV_SHIFT	0
#define UVAX1_SID_HWREV_SIZE	8

#define UVAX1_SID_UCODE_REV_MASK	0x0000ff00
#define UVAX1_SID_UCODE_REV_SHIFT	8
#define UVAX1_SID_UCODE_REV_SIZE	8

#define UVAX1_SID_DFLOAT_MASK	0x00010000
#define UVAX1_SID_DFLOAT_SHIFT	16
#define UVAX1_SID_DFLOAT_SIZE	1

/* Machine check info */

#ifndef __ASSEMBLY__
struct uvax1_mcheck_info {
	unsigned byte_count;  /* normally 0x0c */
	unsigned mcheck_code;
	unsigned param1;
	unsigned param2;
	unsigned pc;
        struct psl_fields psl;
};
#endif /* !__ASSEMBLY__ */

/* Values for uvax1_mcheck_info.mcheck_code */

#define UVAX1_MCHECK_MEM_CTRL		0	/* Memory controller bug check */
#define UVAX1_MCHECK_MEM_RD_ERR		1	/* Unrecoverable memory read error */
#define UVAX1_MCHECK_NONEXIST_MEM	2	/* Nonexistent memory */
#define UVAX1_MCHECK_ILL_IO_OP		3	/* Illegal I/O space operation */
#define UVAX1_MCHECK_PTE_RD_ERR		4	/* Unrecoverable PTE read error */
#define UVAX1_MCHECK_PTE_WR_ERR		5	/* Unrecoverable PTE write error */
#define UVAX1_MCHECK_CS_PAR_ERR		6	/* Control store parity error */
#define UVAX1_MCHECK_UCODE_BUGCHK	7	/* Micromachine bug check */
#define UVAX1_MCHECK_Q22_VEC_RD_ERR	8	/* Q22 bus vector read error */
#define UVAX1_MCHECK_WR_PARAM_ERR	9	/* Write parameter error */


/* Physical memory map */

#define UVAX1_MAX_PHYS_RAM	0x003fffff	/* Max 4MB RAM */

/* Space between 0x00400000 and 0x1fffffff is reserved */

#define UVAX1_Q22_IO_START	0x20000000
#define UVAX1_Q22_IO_END	0x20001fff

/* Space between 0x20002000 and 0x3fffffff is reserved */


/*****************************************************************************/
/* Definitions for MicroVAX II family CPUs */

/* SID register distinguishes between KA630 and KA410 */

#define UVAX2_SID_SUBTYPE_MASK	0x000000ff
#define UVAX2_SID_SUBTYPE_SHIFT	0
#define UVAX2_SID_SUBTYPE_SIZE	8

#define UVAX2_SID_SUBTYPE_CHARON 0	/* CHARON-VAX MicroVAX II emulator */
#define UVAX2_SID_SUBTYPE_KA630	1	/* MicroVAX II, VAXstation II */
#define UVAX2_SID_SUBTYPE_KA410	4	/* MicroVAX 2000, VAXstation 2000 */

/* Machine check info */

#ifndef __ASSEMBLY__
struct uvax2_mcheck_info {
	unsigned byte_count;  /* normally 0x0c */
	unsigned mcheck_code;
	unsigned most_recent_virt_addr;
	unsigned internal_state_info;
	unsigned pc;
        struct psl_fields psl;
};
#endif /* !__ASSEMBLY__ */

/* Values for uvax1_mcheck_info.mcheck_code */

#define UVAX2_MCHECK_UCODE_STATE_FSD	1	/* impossible microcode state (FSD) */
#define UVAX2_MCHECK_UCODE_STATE_SSD	2	/* impossible microcode state (SSD) */
#define UVAX2_MCHECK_UNDEF_FPU_ERR0	3	/* undefined FPU error code 0 */
#define UVAX2_MCHECK_UNDEF_FPU_ERR7	4	/* undefined FPU error code 7 */
#define UVAX2_MCHECK_UNDEF_MM_STS_TBMISS 5	/* undefined mem mgmt status (TB miss) */
#define UVAX2_MCHECK_UNDEF_MM_STS_M0	6	/* undefined mem mgmt status (M=0) */
#define UVAX2_MCHECK_PPTE_IN_P0		7	/* process PTE in P0 space */
#define UVAX2_MCHECK_PPTE_IN_P1		8	/* process PTE in P1 space */
#define UVAX2_MCHECK_UNDEF_INT_ID_CODE	9	/* undefined interrupt ID code */
#define UVAX2_MCHECK_RD_BUS_ERR_VIRT	0x80  /* read bus error, addr param is virtual */
#define UVAX2_MCHECK_RD_BUS_ERR_PHYS	0x81  /* read bus error, addr param is physical */
#define UVAX2_MCHECK_WR_BUS_ERR_VIRT	0x82  /* write bus error, addr param is virtual */
#define UVAX2_MCHECK_WR_BUS_ERR_PHYS	0x83  /* write bus error, addr param is physical */

/* Physical memory map */

#define UVAX2_MAX_PHYS_RAM	0x00ffffff  /* Max 16MB RAM */

/* Space between 0x01000000 and 0x1fffffff is reserved */

#define UVAX2_Q22_IO_START	0x20000000
#define UVAX2_Q22_IO_END	0x20001fff

/* Space between 0x20002000 and 0x2003ffff is reserved */

#define UVAX2_ROM_START		0x20040000
#define UVAX2_ROM_END		0x2007ffff

#define UVAX2_LOCAL_REG_START	0x20080000
#define UVAX2_LOCAL_REG_END	0x200bffff

/* Space between 0x200c0000 and 0x2fffffff is reserved */

#define UVAX2_Q22_MEM_START	0x30000000
#define UVAX2_Q22_MEM_END	0x303fffff

/* Space between 0x30400000 and 0x3fffffff is reserved */


/*****************************************************************************/
/* Definitions for CVAX family CPUs */

/* System ID register fields */

#define CVAX_SID_UCODE_REV_MASK		0x000000ff
#define CVAX_SID_UCODE_REV_SHIFT	0
#define CVAX_SID_UCODE_REV_SIZE		8


/* CVAX stores additional ID info in the System ID Extension 
   at this physical address in ROM. */
#define CVAX_SIDEX_ADDR		0x20040004

/* Fields in SIDEX */
#define CVAX_SIDEX_TYPE_MASK	0xff000000
#define CVAX_SIDEX_TYPE_SHIFT	24
#define CVAX_SIDEX_TYPE_SIZE	8

/* Values for SYS_TYPE field in SIDEX */
#define CVAX_SIDEX_TYPE_Q22	1
#define CVAX_SIDEX_TYPE_VS3100	4

/* Interpretation of the remainder of the SIDEX (bits 23:0) depends
   on the type in the 31:24 */

/* Fields for Q22-based implementations */
#define CVAX_Q22_SUBTYPE_MASK	0x0000ff00
#define CVAX_Q22_SUBTYPE_SHIFT	8
#define CVAX_Q22_SUBTYPE_SIZE	8

#define CVAX_Q22_FW_REV_MASK	0x00ff0000	/* Firmware revision */
#define CVAX_Q22_FW_REV_SHIFT	16
#define CVAX_Q22_FW_REV_SIZE	8

#define CVAX_Q22_SUBTYPE_KA650	1
#define CVAX_Q22_SUBTYPE_KA640	2
#define CVAX_Q22_SUBTYPE_KA655	3

/* Fields for early VAXstation 3100 models (VS3100m30) */

/* Anyone got a manual for these? */

/*****************************************************************************/
/* Definitions for RIGEL family CPUs */

#define RIGEL_SIDEX_ADDR	0x20040004

/*****************************************************************************/
/* Definitions for RIGEL family CPUs */

#define MARIAH_SIDEX_ADDR	0x20040004

/*****************************************************************************/
/* stuff for KA4xx series CPU's */

/* offsets into prom-space for useful routines */

#define KA4_SIDEX	0x20040004 
#define KA4_GETCHAR	0x20040044
#define KA4_PUTCHAR	0x20040058


/*******************************************************************/
/* Definitions for SOC family CPUs                                 */

/*
 * SOC stores additional ID info in the System ID Extension
 * at this physical address in ROM.  Don't know if this holds
 * true for all SOC machines but does seem to work for the KA660.
 *
 * NOTE: These were just copied from the CVAX (KA640/650/655) above
 * so we can't be sure they are right.  Can anyone with a tech
 * manual confirm these?
 *
 * SIDEX for VXT2000 is 08040002
 *
 */
#define SOC_SIDEX_ADDR		0x20040004

/* Fields in SIDEX */
#define SOC_SIDEX_TYPE_MASK	0xff000000
#define SOC_SIDEX_TYPE_SHIFT	24
#define SOC_SIDEX_TYPE_SIZE	8

/* Values for SYS_TYPE field in SIDEX */
#define SOC_SIDEX_TYPE_Q22	1
#define SOC_SIDEX_TYPE_KA48	4	/* VS4000/VLC */
#define SOC_SIDEX_TYPE_VXT      8	/* MVaxII chip system */

/* Interpretation of the remainder of the SIDEX (bits 23:0)        */
/* depends on the type in the 31:24                                */

/* Firmware Revision */
#define SOC_Q22_FW_REV_MASK	0x00ff0000
#define SOC_Q22_FW_REV_SHIFT	16
#define SOC_Q22_FW_REV_SIZE	8


/* Fields for Q22-based implementations */
#define SOC_Q22_SUBTYPE_MASK	0x0000ff00
#define SOC_Q22_SUBTYPE_SHIFT	8
#define SOC_Q22_SUBTYPE_SIZE	8

#define SOC_Q22_SUBTYPE_KA660	5

/*****************************************************************************/
/* Definitions for NVAX family CPUs */

#define NVAX_SIDEX_ADDR 0x20040004

#endif /* _VAX_CPU_H */
