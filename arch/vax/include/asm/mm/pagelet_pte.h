#ifndef _VAX_MM_PAGELET_PTE_H
#define _VAX_MM_PAGELET_PTE_H

/* 
 * pagelet_pte.h 
 *  
 * Defines the page table entries in our fake 2 level paging scheme.
 * Each physical page (512 byte page) is here called a "pagelet" to 
 * distinguish between these and the logical pages we are trying to 
 * construct which are 4096 bytes.
 * 
 *  PAGE_SIZE = 4096 
 *  number of physical pages (pagelets)/ logical page = 8 
 *  => Size of pte_t  = 8 * 4 = 32 bytes. 
 * 
 * In a 4kb page you can fit 4096/32 = 128 ptes  
 * 
 * Terminology:
 * 		A pagelet is one 512 byte chunk == hardware page
 * 		A page  is 4096 bytes == 8 pagelets
 * 		A pagelet_pte == hwpte_t == unsigned long
 * 		A pte_t is also an unsigned long. 
 * 		A pagecluster_t is the 8 hwptes that govern one page.
 * 
 *   The (pte_t) pte  that linux expects is actually 
 * 	 (hwpte_t) pagecluster_struct.pte
 *   With some knowledge of the other ptes in some of the accessor 
 *   routines. 
 * 
 * Copyright atp Jan 2001.
 */

/* This is the definition of the pagelet_t.
 * Note that the first hwpte is the one that linux sees. 
 * The first hwpte is used for all tests except 
 * the dirty test, which has to be applied to all */

typedef struct pagelet_pagecluster {
   unsigned long pte;
   unsigned long    pte1;
   unsigned long    pte2;
   unsigned long    pte3;
   unsigned long    pte4;
   unsigned long    pte5;  
   unsigned long    pte6;
   unsigned long    pte7;
} pagecluster_t;

/* each ptr is 32 bytes in size */
#define PTRS_PER_PTE	128

#define pte_ERROR(e) \
	printk("%s:%d: bad pte %08lx.\n", __FILE__, __LINE__, pte_val(e))


/* number of bits that fit into a memory pointer */
#define BITS_PER_PTR                    (8*sizeof(unsigned long))
/* number of bits that fit into a pte_t (and pagecluster_t)         */
#define BITS_PER_PTE			(32*8*4)
#define BYTES_PER_PTE_T			(8*4)

/* sizeof(void*)==1<<SIZEOF_PTR_LOG2 */
/* 64-bit machines, beware!  SRB. */
#define SIZEOF_PTR_LOG2                 2
#define SIZEOF_PTE_LOG2                 5

/* to align the pointer to a pointer address */
#define PTR_MASK                        (~(sizeof(void*)-1))
#define PTE_MASK                        (~((2<<5)-1))

/* to find an entry in a page-table */
#define PAGE_PTR(address) \
	((unsigned long)(((address)>>PAGE_SHIFT)<<SIZEOF_PTE_LOG2)&PTE_MASK&~PAGE_MASK)


/* Certain architectures need to do special things when PTEs
 * within a page table are directly modified.  Thus, the following
 * hook is made available. - Yup, thats us.
 */
/* This presupposes that the 4k pages are contiguous in physical ram. 
 * Its going to be a real headache if they are not. 
 * 
 *  - if any direct modification is made to a page table entry, which 
 *    does not use set_pte, then nasty things will happen. 
 */

/* Rules for using set_pte: the pte being assigned *must* be
 * either not present or in a state where the hardware will
 * not attempt to update the pte.  In places where this is
 * not possible, use pte_get_and_clear to obtain the old pte
 * value and then use set_pte to update it.  -ben
 */
static inline void set_pte(pte_t *ptep, pte_t pte)
{
   ptep->pte =  pte_val(pte);
   ptep->pte1 = pte_val(pte)+1;
   ptep->pte2 = pte_val(pte)+2;
   ptep->pte3 = pte_val(pte)+3;
   ptep->pte4 = pte_val(pte)+4;
   ptep->pte5 = pte_val(pte)+5;
   ptep->pte6 = pte_val(pte)+6;
   ptep->pte7 = pte_val(pte)+7;
}

static inline void print_pte(pte_t *ptep)
{
   printk(KERN_DEBUG "%8p: %8lx %8lx %8lx %8lx %8lx %8lx %8lx %8lx\n", ptep, ptep->pte,ptep->pte1,ptep->pte2,ptep->pte3,ptep->pte4,ptep->pte5,ptep->pte6,ptep->pte7);
}
/*
 * Conversion functions: convert a page and protection to a page entry,
 * and a page entry and page directory to the page they refer to.
 */
/*  Caution, mk_pte only operates on a single unsigned long
 *  The nominal "master hwpte" or first element in a pagecluster  
 *  - for examples of usage of mk_pte see linux/mm/memory.c
 *    You must use set_pte to actually manipulate the  pte's. 
 * 
 *   See asm-i386/pgtable-3level.h for background.
 */

#define pte_page(x) 	pfn_to_page(pte_pfn(x))

#define pte_pfn(x) 	((unsigned long)(((pte_val(x) & PAGE_PFN_MASK) \
				     >> (PAGE_SHIFT - PAGELET_SHIFT))))

/* Create a PTE from a PFN and a page protection.  Note that the PFN
   passed in is a PAGE-sized PFN, not a PAGELET-sized PFN */
static inline pte_t pfn_pte(unsigned long pfn, pgprot_t pgprot)
{
   	pte_t pte;
   	pte_val(pte) = (pfn << (PAGE_SHIFT - PAGELET_SHIFT)) | pgprot_val(pgprot);
   	return pte;
}

#define mk_pte(page, pgprot)	pfn_pte(page_to_pfn(page), pgprot)


/*  
 * This requires that pte_set is called after pte_modify 
 *  -- There is (7/2/2001) one reference to this in mm/mprotect.c 
 */ 
static inline pte_t pte_modify(pte_t pte, pgprot_t newprot)
{ 
   pte_val(pte) &= _PAGE_CHG_MASK;
   pte_val(pte) |= pgprot_val(newprot);
   return pte; 
}

/* Clear a pagecluster  */
static inline void pte_clear(struct mm_struct *mm, unsigned long addr,
		pte_t *ptep)
{
   ptep->pte  = 0;
   ptep->pte1 = 0;
   ptep->pte2 = 0;
   ptep->pte3 = 0;
   ptep->pte4 = 0;
   ptep->pte5 = 0;
   ptep->pte6 = 0;
   ptep->pte7 = 0;
}

#define PTE_INIT(x) pte_clear(x)

/*
 * The following only work if pte_present() is true.
 * Undefined behaviour if not..
 */

/* We need to check each one for the hardware dirty bit */
static inline int pte_dirty(pte_t pte)          
{ 
   return (( (pte).pte | (pte).pte1 | (pte).pte2 | (pte).pte3 | \
           (pte).pte4 | (pte).pte5 | (pte).pte6 | (pte).pte7) & _PAGE_DIRTY);

}


/* who needs that
 * extern inline int pte_read(pte_t pte)           { return !(pte_val(pte) & _PAGE_INVALID); }
 * extern inline int pte_exec(pte_t pte)           { return !(pte_val(pte) & _PAGE_INVALID); }
 * extern inline pte_t pte_rdprotect(pte_t pte)    { pte_val(pte) |= _PAGE_INVALID; return pte; }
 * extern inline pte_t pte_exprotect(pte_t pte)    { pte_val(pte) |= _PAGE_INVALID; return pte; }
 * extern inline pte_t pte_mkread(pte_t pte)       { pte_val(pte) &= _PAGE_INVALID; return pte; }
 * extern inline pte_t pte_mkexec(pte_t pte)       { pte_val(pte) &= _PAGE_INVALID; return pte; }
 */

/* 
 * these manipulate various bits in each hwpte.
 */
static inline pte_t pte_wrprotect(pte_t pte)    
{ 
   (pte).pte |= _PAGE_RO;
   return pte; 
}

static inline pte_t pte_mkwrite_novma(pte_t pte)      
{ 
   (pte).pte &=  ~(_PAGE_RO);
   if ( !((pte).pte & _PAGE_UW) ) { 
      (pte).pte |= _PAGE_KW;
   }
   return pte; 
}

static inline pte_t pte_mkclean(pte_t pte)      
{ 
   (pte).pte &= ~(_PAGE_DIRTY);
   return pte; 
}

static inline pte_t pte_mkdirty(pte_t pte)      
{ 
   (pte).pte |= _PAGE_DIRTY;
   return pte; 
}

/* used in arch/vax/mm/pgalloc.c */
static inline pte_t pte_mkinvalid(pte_t pte)        
{ 
   pte_val(pte) &= ~_PAGE_VALID; 
   return pte; 
}

/* software only - only bother with first pagelet pte in the pagecluster */
static inline pte_t pte_mkold(pte_t pte)        
{ 
   pte_val(pte) &= ~_PAGE_ACCESSED; 
   return pte; 
}

static inline pte_t pte_mkyoung(pte_t pte)      
{ 
   pte_val(pte) |= _PAGE_ACCESSED; 
   return pte; 
}

static inline int pte_read(pte_t pte)
{
	/* If the page protection is non-zero, page is always kernel readable */
	return (pte_val(pte) & PAGE_PROT_MASK);
}

static inline int pte_write(pte_t pte)          
{ 
   return !(pte_val(pte) & _PAGE_RO); 
}

/* software accessed bit.  only bother to test the first one */
static inline int pte_young(pte_t pte)          
{ 
   return pte_val(pte) & _PAGE_ACCESSED; 
}

static inline int pte_none(pte_t pte)           { return (!pte_val(pte)); } 
static inline int pte_present(pte_t pte)        { return (pte_val(pte) & _PAGE_VALID); }

/*
 * A pte_t is a cluster of eight hardware page table entries, which is far
 * too big for READ_ONCE(), so the generic ptep_get() cannot be used.
 */
static inline pte_t ptep_get(pte_t *ptep)
{
	return *ptep;
}
#define ptep_get ptep_get

/* pte_offset_kernel() comes from the generic header, via pmd_page_vaddr() */

/*
 * There is no highmem, so the generic pte_offset_map() and pte_unmap() do
 * the right thing.
 */



/* items to manipulate a hwpte (for the S0 tables ) */

static inline void set_hwpte(hwpte_t *ptep, hwpte_t pte)
{
     *ptep = pte;
}

static inline hwpte_t mk_hwpte(void *page, pgprot_t pgprot)
{
   	hwpte_t hwpte;
   	hwpte_val(hwpte) = (__pa(page) >> PAGELET_SHIFT) | pgprot_val(pgprot);
   	return hwpte;
}

static inline int hwpte_none(hwpte_t pte)         { return !hwpte_val(pte); } 
static inline int hwpte_present(hwpte_t pte)	{ return hwpte_val(pte) & _PAGE_VALID; }

static inline hwpte_t hwpte_mkinvalid(hwpte_t pte)        
{ 
   hwpte_val(pte) &= ~_PAGE_VALID; 
   return pte; 
}

/* Support for non-linear page mappings.  Linux implements this by using
   one bit in a non-VALID PTE to distinguish a page in swap from a page
   in a file mapping.  All remaining PTE bits that are not used by the
   hardware (for non-VALID PTEs, i.e. non-resident pages) are used to
   encode the file offset.  VAX has bits 25-23, 21-0 available.  We'll
   use bit 25 as the SWAP-vs-mappedfile selector and bits 23, 21-0 as
   file offset bits. */

/* exclusive swap entries, used by the generic rmap code */
static inline int pte_swp_exclusive(pte_t pte)
{
	return pte_val(pte) & _PAGE_SWP_EXCLUSIVE;
}

static inline pte_t pte_swp_mkexclusive(pte_t pte)
{
	return __pte(pte_val(pte) | _PAGE_SWP_EXCLUSIVE);
}

static inline pte_t pte_swp_clear_exclusive(pte_t pte)
{
	return __pte(pte_val(pte) & ~_PAGE_SWP_EXCLUSIVE);
}

#define _PAGE_FILE		0x02000000
#define PTE_FILE_MAX_BITS	23

#define pte_to_pgoffX(p) \
	(((pte >> 1) & 0x00800000) + ((p).pte & 0x003fffff))

static inline unsigned long pte_to_pgoff(pte_t pte) {
	return ((pte_val(pte) & 0x00800000) >> 1) + (pte_val(pte) & 0x003fffff);
}

static inline pte_t pgoff_to_pte(unsigned long pgoff) {
   	pte_t pte;

	/* This only sets the first hwpte in the resulting PTE structure,
	   but that's OK, since set_pte() will be used to actually store
	   this in a real hardware-visible page table entry */
   	pte_val(pte) = ((pgoff << 1) & 0x00800000) + (pgoff & 0x003fffff);
   	return pte;
}

static inline int pte_file(pte_t pte) {
	return (pte_val(pte) & _PAGE_FILE);
}

#endif
