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
	printk("%s:%d: bad pmd %08lx.\n", __FILE__, __LINE__, pmd_val(e))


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
#define set_pmd(pmdptr, pmdval)  

static inline int pmd_none(pmd_t pmd)           
{ 
   return (pmd_val(pmd) == 0); 
}
static inline int pmd_bad(pmd_t pmd)            { return (pmd_val(pmd) == 0); }
static inline int pmd_present(pmd_t pmd)        { return (pmd_val(pmd) != 0); }

/* clear the pmd entry */ 
static inline void pmd_clear(pmd_t * pmdp)      { pmd_val(*pmdp) = 0; }

/* Find an entry in the second-level page table.. */
#define pmd_index(address)     ((address >> PMD_SHIFT) & (PTRS_PER_PMD-1))


static inline pmd_t * pmd_offset(pgd_t * dir, unsigned long address)
{
  /* locate the pmd entry according to address */
  pmd_t *ptr;
  ptr = (pmd_t *)pmd_val(*dir) + pmd_index(address);
//   printk("pmd_offset: pgd %8p, pmd_val %8lx, address %8lx, index %8lx, offset %8p\n",dir,pmd_val(*dir),address,pmd_index(address),ptr);
   return ptr;
}


