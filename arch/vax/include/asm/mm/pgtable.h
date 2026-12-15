/* (c) 2001 Vax Porting Project, atp, kenn, airlied */

/* FIXME: this is a mess its confusing and badly documented
 *        - needs cleaning  up atp jul 2001 */
#ifndef _VAX_MM_PGTABLE_H
#define _VAX_MM_PGTABLE_H

#ifndef __ASSEMBLY__
#include <linux/config.h>
#include <linux/types.h>
#include <asm/mm/virtmap.h>
#endif  /* !__ASSEMBLY__ */

#include <asm/mtpr.h>

/* FIXME: we should really use <asm-generic/pgtable-nopmd.h> */
#include <asm-generic/4level-fixup.h>

/*  the pagelet stuff */
#include <asm/mm/pgtable_pagelet.h>

/* TASK address space sizing, for sizing SPT and so forth */
#include <asm/mm/task.h>

/*
 * See Documentation/arch/vax/memory.txt
 * for up to date memory layout
 */

#define KERNEL_START_PHYS	0x00100000
#define KERNEL_START_VIRT	(KERNEL_START_PHYS + PAGE_OFFSET)
#define FIRST_USER_ADDRESS	0

/*
 * How many extra entries in the system page table for I/O space
 * and vmalloc mappings?  The SPT_MAX_xxx macros define the max
 * space (in kB) that we'll allocate for each purpose.  The
 * SPT_ENTRIES_xxx macros are then calculated accordingly.
 *
 * The IOMAP limit isn't necessarily a hard limit.  Once we run out
 * of IOMAP entries in the SPT, we could use get_free_page() to
 * alloc a real page of RAM and hijack its SPTE.
 */

#define SPT_MAX_IOMAP	(16 * 1024)
#define SPT_MAX_VMALLOC	4096
/* entries is (1024 * 1024) >> PAGELET_SIZE */
#define SPT_HWPTES_IOMAP (SPT_MAX_IOMAP<<1)
#define SPT_PTES_IOMAP (SPT_MAX_IOMAP >> 2)
			   /*/>> (PAGE_SHIFT-10)) */
/* FIXME: (PAGE_SHIFT-10) is hardwired here to 2. asm bug in head.S */
#define SPT_HWPTES_VMALLOC (SPT_MAX_VMALLOC << 1)
#define SPT_PTES_VMALLOC  (SPT_MAX_VMALLOC >> 2)

#define SPT_BASE ((unsigned long)( (swapper_pg_dir[2]).br ))
/* SPT_LEN can be an lvalue, and is the length in longwords */
#define SPT_LEN swapper_pg_dir[2].lr
/* SPT_SIZE is the size in BYTES */
#define SPT_SIZE ((unsigned long)( (swapper_pg_dir[2]).lr ) << 2)

/*
 * Macros to get page table addresses + offsets.
 *
 * If they are 4K PTEs then set_pte needs to be used on the results,
 */

/* macro to get linear page table entry for a physical address */
#define GET_HWSPTE_PHYS(x)	 ((hwpte_t *) (SPT_BASE + ( ((x) >> PAGELET_SHIFT) << SIZEOF_PTR_LOG2) ))

/* this is like it is for a reason - we need to wipe out the lower bits, the old
 * calculation using page_shift-sizeof_pte_log2 gave the wrong answer sometimes */
#define GET_SPTE_PHYS(x)	 ((pte_t *)(SPT_BASE + ( ((x) >> PAGE_SHIFT) << SIZEOF_PTE_LOG2)))

/* macro to get linear page table entry for a virtual address
   (only works for addresses in S0 space) */
#define GET_HWSPTE_VIRT(x)       GET_HWSPTE_PHYS(((unsigned long)x) - PAGE_OFFSET)
#define GET_SPTE_VIRT(x)         GET_SPTE_PHYS(((unsigned long)x) - PAGE_OFFSET)
/* macro to get the virtual address represented by an SPTE, given the
   address of the SPTE */
#define SPTE_TO_VIRT(p)	      ((void *)((((unsigned long)p - (unsigned long)swapper_pg_dir[2].br) << (PAGE_SHIFT-SIZEOF_PTE_LOG2)) + PAGE_OFFSET))

#ifndef __ASSEMBLY__
/* Other architectures put a virtual hole between the end of
   mapped physical memory and lowest address that vmalloc() will
   hand out.  This isn't really practical on the VAX, since the
   system page table must be contiguous, so virtual holes in S0
   space waste precious SPTEs.
*/

/* the previous definition of VMALLOC START relied on the
 * VAX phy memory being an exact 4k multiple,
 * my VAX has 7f1f hw-pages so isn't aligned on 4K
 * workout the VMALLOC_START from the vmallocmap_base and the
 * system base register.-
 */

/* VMALLOC_OFFSET is the gap between the end of mapping of physical
 * ram and the start of VMALLOC ?? */
#define VMALLOC_OFFSET          (SPT_MAX_IOMAP * 1024)
#define VMALLOC_START           (PAGE_OFFSET+((vmallocmap_base-swapper_pg_dir[2].br)<<(PAGELET_SHIFT-2)))
#define VMALLOC_VMADDR(x)       ((unsigned long)(x))
#define VMALLOC_END		(VMALLOC_START + (SPT_MAX_VMALLOC * 1024))

/* Start of task page table area - the variables this is based on
 * are defined in asm-vax/mm/task.h  */

/* address in S0 space of where the process page table area starts and ends.*/
#define TASKPTE_START	   PTE_TASK_ALIGN(VMALLOC_END)
#define TASKPTE_END	   (TASKPTE_START+(PTE_TASK_SLOTSIZE * TASK_MAXUPRC))
/* the number of hwptes to map this space */
#define SPT_HWPTES_TASKPTE (((PTE_TASK_SLOTSIZE)>>PAGELET_SHIFT)*TASK_MAXUPRC)
#define SPT_PTES_TASKPTE   (SPT_HWPTES_TASKPTE >> 3)

/* find a slot in the pagetable area for pgd (x), x is 0->TASK_MAXUPRC-1 */
#define GET_TASKSLOT(x)	   (TASKPTE_START+((x) * PTE_TASK_SLOTSIZE))


/* page table for 0-4MB for everybody */
/* This is a c reference to the start of the system page table
 * (see arch/vax/boot/head.S). The spt is initialised to cover physical
 * memory by early boot code, based on VMB supplied information. Further
 * expansion happens later in the boot sequence in paging_init */
extern pte_t *pg0;

/* Number of SPTEs in system page table */
extern unsigned int spt_size;

/* external pointer to vmallocmap_base in head.S */
extern unsigned long vmallocmap_base;

/* zero page used for uninitialized stuff */
/* extern unsigned long empty_zero_page[1024]; */

/*
 * BAD_PAGETABLE is used when we need a bogus page-table, while
 * BAD_PAGE is used for a bogus page.
 */
extern pte_t __bad_page(void);
extern pte_t * __bad_pagetable(void);


#define BAD_PAGETABLE __bad_pagetable()
#define BAD_PAGE __bad_page()

/*
 *  * The VAX doesn't have any external MMU info: the kernel page
 *  * tables contain all the necessary information.
 *  */
#define update_mmu_cache(vma,address,pte) do { } while (0)


/*
 * ZERO_PAGE is a global shared page that is always zero: used
 * for zero-mapped memory areas etc..
 */
extern unsigned long empty_zero_page[1024] __attribute__ ((__aligned__(PAGE_SIZE)));
#define ZERO_PAGE(vaddr) (virt_to_page(empty_zero_page))

/* Encode and de-code a swap entry */
#define __swp_type(x)			(((x).val >> 1) & 0x3f)
#define __swp_offset(x)			((x).val >> 8)
#define __swp_entry(type, offset)	((swp_entry_t) { ((type) << 1) | ((offset) << 8) })
#define __pte_to_swp_entry(x)		((swp_entry_t) { pte_val(x) })
#define __swp_entry_to_pte(x)		((pte_t) { (x).val })

/* Memory sizing.  You'll need to #include <asm/rpb.h> to get
 *     the declaration of boot_rpb. */
#define max_hwpfn (boot_rpb.l_pfncnt)
extern unsigned long max_pfn;

#define set_pte_at(mm,addr,ptep,pteval)	set_pte(ptep,pteval)

/* generic stuff */
#include <asm-generic/pgtable.h>

#endif /*! assembly */

/* Needs to be defined here and not in linux/mm.h, as it is arch dependent
 * This is used on sparc processors to implement memory holes */
#define PageSkip(page)		0
#define kern_addr_valid(addr)	1

/*
 * No page table caches to initialise or prune
 */
#define pgtable_cache_init()	do { } while (0)
#define check_pgt_cache()	do { } while (0)

#define io_remap_page_range(vma, vaddr, paddr, size, prot)	\
	remap_pfn_range (vma, vaddr, (paddr) >> PAGE_SHIFT, size, prot)
#define io_remap_pfn_range(vma, vaddr, pfn, size, prot)		\
	remap_pfn_range (vma, vaddr, pfn, size, prot)

#endif
