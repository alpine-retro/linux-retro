/* 
 * pagelet_pmd.h 
 *  
 * Defines the page mid level directory in our fake 3 level paging scheme.
 * 
 * Copyright atp Jan 2001.
 *           atp Jul 2001. Go to a fake 3 level. 
 *           atp Feb 2002. Add in pmd_populate needed for 2.4.3 changes to mm.
 */


/* PMD_SHIFT determines the size of the area a second-level page table entry can map */
/*  1 page of ptes maps 128x4096 bytes = 512kb.
 *  Each "pmd" here is infact a 2 page = 8kb region at the start of the 
 *  process page table region.  It makes the accounting a lot easier.
 */
#define PMD_SHIFT	19
#define PMD_SIZE	(1UL << PMD_SHIFT)
#define PMD_MASK	(~(PMD_SIZE-1))

/*
 * entries per page directory level: the VAX is single level, so
 * we don't really have any PMD directory physically, or real pgd for 
 * that matter. Its just an 8kb region.
 */
#define PTRS_PER_PMD	2048

#define pmd_ERROR(e) \
	printk("%s:%d: bad pmd entry %p.\n", __FILE__, __LINE__, (e).pte_page)


/* pmd_xxx functions   */
/* These are really operating on the first two pages of a balance slot */

/* 
 * we dont want linux mucking about with our pmd pages.  It will get it 
 * wrong.  pmd_alloc and pmd_free do the business there.
 *  
 *  Changes for 2.4.3 and above. pmd_alloc is no more. we have pgd
 *  and pmd_populate now. 
 *  -- Change to a pmd that is a two page block of memeory. 
 *  -- remove special flag. 
 */

static inline int pmd_none(pmd_t pmd)		{ return (pmd.pte_page == NULL); }
static inline int pmd_bad(pmd_t pmd)		{ return (pmd.pte_page == NULL); }
static inline int pmd_present(pmd_t pmd)	{ return (pmd.pte_page != NULL); }

/* Implemented in arch/vax/mm/pgalloc.c */
void pmd_clear(pmd_t *pmd);

/*
 * the pmd page can be thought of an array like this: pmd_t[PTRS_PER_PMD]
 *
 * this macro returns the index of the entry in the pmd page which would
 * control the given virtual address
 */
#define pmd_index(address)     ((address >> PMD_SHIFT) & (PTRS_PER_PMD-1))

/* Given an PMD entry (which points to a page of PTEs), return the
   struct page * for that page */
#define pmd_page(p) virt_to_page((p).pte_page)

/* pmd_offset() comes from the generic header, via pud_pgtable() */

/* the pmd holds the address of the first page table entry block */
#define pmd_page_vaddr(pmd)	((unsigned long)(pmd).pte_page)

#define pmd_page(pmd)		virt_to_page((pmd).pte_page)
#define pmd_pfn(pmd)		(page_to_pfn(pmd_page(pmd)))

/* there are no huge pages, pmd_leaf()/pmd_special() default to false */
#define pud_populate(mm, pud, pmd)	pgd_populate(mm, (pgd_t *)(pud), pmd)


