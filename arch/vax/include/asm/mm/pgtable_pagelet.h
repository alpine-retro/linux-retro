#ifndef __VAX_MM_PGTABLELET_H
#define __VAX_MM_PGTABLELET_H

/* This file contains the pagelet code that translates between
 * the upper layers idea of the PAGE_SIZE (4k) and the Hardware's
 * idea of PAGE_SIZE (512bytes). 
 * 
 * Copyright atp 1998-2001. Integrated with 2.4 tree Jan 2001 
 * 
 * Meta file that includes all the bits we need. 
 */


/* Page protection bits */
#include <asm/mm/pagelet_pgprot.h>

#ifndef __ASSEMBLY__
/* the page table entry types and the page protection bits */
#include <asm/mm/pagelet.h>

/* pgd definitions */
#include <asm/mm/pagelet_pgd.h>

/* pmd definitions */
#include <asm/mm/pagelet_pmd.h>

/* pte definitions */
#include <asm/mm/pagelet_pte.h>
#endif /* !assembly */

#endif /* __VAX_MM_PAGELET_H */
