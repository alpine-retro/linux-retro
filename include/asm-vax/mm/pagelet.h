#ifndef __VAX_MM_PAGELET_H
#define __VAX_MM_PAGELET_H

/* This file contains the pagelet code that translates between
 * the upper layers idea of the PAGE_SIZE (4k) and the Hardware's
 * idea of PAGE_SIZE (512bytes). 
 * 
 * Copyright atp 1998-2002. 
 * Jan 2001 atp Integrated with 2.4 tree  
 * Mar 2002 atp Updates to deal with pmd_populate/pgd_populate in 2.4.3
 */


/* 
 * RAW Linux MM layer requirements that affect us. 
 *  2 or 3 level page table based hardware MMU (asm-i386/pgtable.h
 *    asm-alpha/pgtable.h) 
 *  4096/8192 bytes/page (linux/mm/slab.c)
 *  Each page table occupies one page of memory, and each PTE refers to 
 *    one page of memory. 
 * 
 *  The VAX MMU does not work like this. The VAX Memory map is divided 
 *  into 4 segments, of which 3 are accessible.
 *  P0 0x00000000 - 0x3fffffff  "Process space" 
 *  P1 0x40000000 - 0x7fffffff  "Process stack space"
 *  S0 0x80000000 - 0xbfffffff  "System Space"
 *  S1 0xc0000000 - 0xffffffff  "Unreachable/Reserved"
 *  
 *  We call this a pgd.
 * 
 *  Note that each user "pgd" has a common value for the 3rd and
 *   	 4th pgd entries, for S0, the kernel address space, and 
 * 	 an invalid one for S1.  This disjoint address space is 
 * 	 similar to that on the S/390.
 *  FIXME: Note We need to store the user pgd somewhere associated with
 *         the task structure (mm_struct?).
 * 
 *  For each of the two user segments, a base and length register is 
 *  also maintained in the process control block. (pcb.h). 
 * 
 *  The hardware page size is 512 bytes. Thats a bit small. We need 4096. 
 *  
 */


/* PAGE_SHIFT determines the 'logical' page size */
#define PAGE_SHIFT	12
#define PAGE_SIZE	(1UL << PAGE_SHIFT)
/* our page PFN is in the LSB - this is the same as the pagelet case? */
#define PAGE_PFN_MASK	(0x1FFFFF)
#define PAGE_MASK	(~(PAGE_SIZE-1))

/* PAGELET_SHIFT determines the hardware page size */
#define PAGELET_SHIFT	9
#define PAGELET_SIZE	(1UL << PAGELET_SHIFT)

/* our page PFN is in the LSB */
#define PAGELET_PFN_MASK	(0x1FFFFF)
#define PAGELET_MASK	(~(PAGELET_SIZE-1))
#define PAGELET_ALIGN(addr)      (((addr)+PAGELET_SIZE-1)&PAGELET_MASK)
#define PAGELET_ALIGN_PREV(addr) ((addr)&PAGELET_MASK)

/* type definitions. These need to be in page.h as linux/mm.h 
 * expects them here */

#ifndef __ASSEMBLY__
/* 
 * this struct contains the base and length registers 
 * needed for each part of the pgd 
 * -- This is similar to the approach on the S390 using segments
 * as a pseudo pgd. 
 *  note, the length register here is 1/8th of the real (processor)
 *  length register 
 * 
 *  IMPORTANT NOTE
 *  --------------
 *        if you change this structure, you will need to recalculate
 *        the offsets in asm/mm/pgtable.h which are used in 
 *        arch/vax/boot/head.S (ASM_SBR_OFFSET and ASM_SLR_OFFSET) 
 */

/* definition of pmd_t - needed for pgd_t */
typedef struct {
   unsigned long pmd;
} pmd_t;


struct pgd_descriptor {
   unsigned long br;
   unsigned long lr;
   pmd_t *pmd;         /* first four pages of the task PTE slot are the pmds
			* Our pmds hold 2048 entries and are 2 pages long */
   unsigned long slot; /* the base address of this slot */
   unsigned long segment; /* The segment index - used in pgd_clear */
};
/* pgd_t definitions */

typedef struct pgd_descriptor pgd_t;
/* the .pmd is not a typo */
#define pgd_val(x)	((x).pmd) 	
#define __pgd(x)	((pgd_t) { (x) } )

#define pmd_val(x)	((x).pmd)
#define __pmd(x)	((pmd_t) { (x) } )

/* definition of pte_t */
typedef struct pagelet_pagecluster pte_t;

#define pte_val(x)	((x).pte)
#define __pte(x)	((pte_t) { (x) } )

/* hwpte_t */
typedef struct { unsigned long hwpte; } hwpte_t;
#define hwpte_val(x)	((x).hwpte)
#define __hwpte(x)	((hwpte_t) { (x) } )

/* and pgprot_t */
typedef struct { unsigned long pgprot; } pgprot_t;
#define pgprot_val(x)	((x).pgprot)
#define __pgprot(x)	((pgprot_t) { (x) } )

#endif /* !ASSEMBLY */


#endif /* __VAX_MM_PAGELET_H */
