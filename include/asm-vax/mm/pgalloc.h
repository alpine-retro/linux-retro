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

#ifndef CONFIG_SMP
extern struct pgtable_cache_struct {
        unsigned long *pgd_cache;     /* These are special recyclable slots */
   	unsigned long pgd_slots_used;
        unsigned long pgd_cache_sz;
        unsigned long *pmd_cache;     /* These are two page blocks */
        unsigned long pmd_cache_sz;
	unsigned long *pte_cache;     /* These are one page blocks */
	unsigned long pgtable_cache_sz;
} quicklists;
#else

#include <asm/smp.h>
//#define quicklists cpu_data[smp_processor_id()]
#error SMP not supported
#endif
#define pgd_quicklist (quicklists.pgd_cache)
#define pmd_quicklist (quicklists.pmd_cache)
#define pte_quicklist (quicklists.pte_cache)
#define pmd_cache_size (quicklists.pmd_cache_sz)
#define pgtable_cache_size (quicklists.pgtable_cache_sz)
#define pgd_cache_size (quicklists.pgd_cache_sz)
#define pgd_slots_used (quicklists.pgd_slots_used)

/*
 * Allocate and free page tables. The xxx_kernel() versions are
 * used to allocate a kernel page table - this turns on ASN bits
 * if any.
 */


static inline void free_pgd_fast(pgd_t *pgd)
{
	*(unsigned long *)pgd = (unsigned long) pgd_quicklist;
	pgd_quicklist = (unsigned long *) pgd;
	pgd_cache_size++;
}

static inline void free_pgd_slow(pgd_t *pgd)
{
   /* 
    * atp Mar 2002. 
    * We never free pgd 'pages'. The cache structure maintains
    * a free list of free pgd/memory map slots, in the user page 
    * tables. This is contiguous in S0 page space 
    * If we need a pgd, we pick a 'slot' which holds all the pmds 
    * and ptes in a contiguous block of system address space. 
    */

}

/* renamed from get_pmd_slow to pmd_alloc_one, mar 2002 */
/* FIXME: This can be statically inlined -> pgalloc.h */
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

/*  Page Mid level directory handling routines. 
 *  renamed from get_pmd_fast */
static inline pmd_t *pmd_alloc_one_fast(struct mm_struct *mm, unsigned long address)
{
           unsigned long *ret;
   
           if ((ret = (unsigned long *)pmd_quicklist) != NULL) {
	                      pmd_quicklist = (unsigned long *)(*ret);
	                      ret[0] = 0;
	                      pmd_cache_size--;
	   }
           return (pmd_t *)ret;
}

static inline void free_pmd_fast(pmd_t *pmd)
{
           *(unsigned long *)pmd = (unsigned long) pmd_quicklist;
           pmd_quicklist = (unsigned long *) pmd;
           pmd_cache_size++;
}

static inline void free_pmd_slow(pmd_t *pmd)
{
   /* 
    * a pmd is a *two* page block of memory, allocated with 
    * __get_free_pages(GFP_KERNEL, 1); 
    */
           free_pages(((unsigned long)pmd),1);
}

/* renamed from get_pte_fast, mar 2002 */
static inline pte_t *pte_alloc_one_fast(struct mm_struct *mm, unsigned long address)
{
	unsigned long *ret;

	if((ret = (unsigned long *)pte_quicklist) != NULL) {
		pte_quicklist = (unsigned long *)(*ret);
		ret[0] = 0;
		pgtable_cache_size--;
	}
	return (pte_t *)ret;
}

/* renamed from get_pte_slow mar 2002 */
static inline pte_t *pte_alloc_one(struct mm_struct *mm, unsigned long address)
{
    unsigned long pte;

    pte = (unsigned long) __get_free_page(GFP_KERNEL);
    if (pte) {
       return (pte_t *) pte;
     } 
    return NULL;
}

static inline void free_pte_fast(pte_t *pte)
{
	*(unsigned long *)pte = (unsigned long) pte_quicklist;
	pte_quicklist = (unsigned long *) pte;
	pgtable_cache_size++;
}


/* in arch/vax/mm/pgalloc.c */
extern  pgd_t *pgd_alloc(struct mm_struct *mm);
extern  pgd_t *get_pgd_fast(void);
extern void pmd_free(pmd_t *pmd);
extern void pte_free(pte_t *pte);
extern pte_t *get_pageaddr_from_pte(pte_t *ptep);
extern void free_pte_slow(pte_t *pte);
extern void remap_and_clear_pte_page(pmd_t *s0addr, pte_t *page);
extern void remap_pte_invalidate(pmd_t *s0addr);
extern void pte_free_kernel(pte_t *pte);
extern pte_t * vax_pte_alloc_one(pmd_t *pmd);
extern void pgd_populate(struct mm_struct *mm, pgd_t *pgd, pmd_t *pmd);
extern void pmd_populate(struct mm_struct *mm, pmd_t * pmd, pte_t *pte);
extern void pmd_populate_S0(pgd_t *pgd, pmd_t *pmd);


/* in arch/vax/mm/init.c */
extern int do_check_pgt_cache(int, int);

#define pgd_free(pgd)	   free_pgd_fast(pgd)


/* tlb routines */

#include <asm/mm/tlb.h>

#endif /* __ASM_VAX_PGALLOC_H */
