#ifndef __ASM_VAX_MM_PGALLOC_H
#define __ASM_VAX_MM_PGALLOC_H

/* Copyright atp 1998-2002. pgalloc.h for VAX architecture. */
/* 
 *  Fixmes: 
 *   1) the pte_alloc/freeing stuff. Check Constraints here
 *      (ptes allocated for the kernel to map S0 space need to 
 *	 be physically contiguous.  Entries in P0 and P1 need to 
 *	 be virtually contiguous in S0 space. 
 *	 
 *   2) get_pgd_slow is incredibly wasteful. We should pack the 
 *      pgds into a single page, and add pages as needed. The quicklists
 *      structure can be hijacked for this. Or at least one per pagelet...
 */
/* 
 * (c) Copyright Dave Airlie 2001 - airlied@linux.ie
 *     --  re-write for fixed sized processes 
 * 
 * atp Jun 2001 remove fixed size processes, use 3 level page table and pte slots. 
 * atp Jun-Jul 2001 - complete rewrite. 
 * atp Aug 2001 - swapping and vmalloc need pmd_alloc_kernel
 * atp Feb 2002 - Update to track mm changes in 2.4.x (x>2)
 * 
 *  each 'pgd' spans an address range of 0x40000000 bytes. 
 *  each page of 'ptes' spans an address range of    0x80000 bytes
 *  So, there are 0x800 pages of 'ptes' per pgd. Keeping track of which page 
 *  is mapped where, requires a pmd with 0x800 entries. 
 */
#include <asm/processor.h>
#include <linux/threads.h>
#include <asm/mm/virtmap.h>
#include <linux/vmalloc.h>
#include <asm/mm/task.h>

#ifndef CONFIG_SMP
extern struct pgd_cache {
	pgd_t *head;     /* These are special recyclable slots */
	unsigned long slots_used;
	unsigned long size;
} pgd_free_list;
#else
#include <asm/smp.h>
//#define quicklists cpu_data[smp_processor_id()]
#error SMP not supported
#endif

/*
 * Allocate and free page tables. The xxx_kernel() versions are
 * used to allocate a kernel page table - this turns on ASN bits
 * if any in other archs.  On VAX, we cannot manipulate the S0 page
 * table after init, so they are BUG()-ed out.
 */

static inline void pgd_free(pgd_t *pgd)
{
	pgd->next = pgd_free_list.head;
	pgd_free_list.head = pgd;
	pgd_free_list.size++;
}

/* renamed from get_pmd_slow to pmd_alloc_one, mar 2002 */
static inline pmd_t *pmd_alloc_one(struct mm_struct *mm, unsigned long address)
{
   pmd_t *ret; 
   ret = (pmd_t *)__get_free_pages(GFP_KERNEL,1);
   if (ret) { 
      clear_page(ret);
      clear_page(ret + (PAGE_SIZE/sizeof(pmd_t)));
   }
   return ret;
}

static inline void pmd_free(pmd_t *pmd)
{
	free_pages((unsigned long)pmd, 1);
}


static inline struct page *pte_alloc_one(struct mm_struct *mm, unsigned long address)
{
	struct page *page;

	/* Is this an attempt to allocate a page outside the maximum memory
	   limits? */
	if ((address >= TASK_WSMAX) && (address < (0x80000000-TASK_STKMAX))) {
		/* The address is in the no-go zone.  Returning NULL here
		   will get treated as ENOMEM by callers, which is a
		   reasonable way to fail this, I think */
		return NULL;
	}

	page = alloc_page(GFP_KERNEL);
	if (page) {
		clear_page(page_address(page));
	}
	return page;
}

static inline void pte_free(struct page *pte_page)
{
	__free_page(pte_page);
}

/* We don't need the generic TLB shootdown stuff yet.  Might need it for
   SMP later */
#define pmd_free_tlb(tlb, pmd)		pmd_free(pmd)
#define pte_free_tlb(tlb, pte_page)	pte_free(pte_page)

/* in arch/vax/mm/pgalloc.c */
pgd_t *pgd_alloc(struct mm_struct *mm);
void pgd_populate(struct mm_struct *mm, pgd_t *pgd, pmd_t *pmd);
void pmd_populate(struct mm_struct *mm, pmd_t * pmd, struct page *pte);
void pmd_clear(pmd_t *pmd);

/* Due to limitation of VAX memory management, dynamic allocation and
   freeing of system PTEs is impossible.  Nothing should be trying to
   allocate or free these. */
#define pte_free_kernel(pte) BUG()
#define pmd_populate_kernel(mm, pmd, pte) BUG()
#define pte_alloc_one_kernel(mm, address) ({ BUG(); (pte_t *)0; })
#define pmd_page_kernel(pmd) BUG()

#endif /* __ASM_VAX_PGALLOC_H */
