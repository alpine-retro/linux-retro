#ifndef _VAX_MM_PAGE_H
#define _VAX_MM_PAGE_H

/* PAGE_SIZE definitions */
#include <asm/mm/pagelet.h>       

/* This was based on the alpha version */

#ifdef __KERNEL__

#ifndef __ASSEMBLY__

#define STRICT_MM_TYPECHECKS

#define BUG() do { \
        printk("kernel BUG at %s:%d!\n", __FILE__, __LINE__); \
        __asm__ __volatile__("bugw $0"); \
} while (0)                                       

#define PAGE_BUG(page) do { \
        BUG(); \
} while (0)                      

/* Pure 2^n version of get_order */
extern __inline__ int get_order(unsigned long size)
{
        int order;

        size = (size-1) >> (PAGE_SHIFT-1);
        order = -1;
        do {
                size >>= 1;
                order++;
        } while (size);
        return order;
}

#define clear_page(page)	memset((void *)(page), 0, PAGE_SIZE)
#define copy_page(to,from)	memcpy((void *)(to), (void *)(from), PAGE_SIZE)

#define clear_user_page(page, vaddr, pg)     clear_page(page)
#define copy_user_page(to, from, vaddr, pg)  copy_page(to, from)


/* The hardware pushes this info on the stack when an access violation
   occurs */

struct accvio_info {
	unsigned int reason;
	unsigned int addr;
	unsigned int pc;
	unsigned int psl;
};

#define ACCVIO_LENGTH   1	/* Attempt to read past end of region
				   as defined by P0LR, P1LR or S0LR */
#define ACCVIO_PTE_READ 2	/* Unable to access PTE */
#define ACCVIO_WRITE    4	/* Attempted access was a write */

#endif /* !ASSEMBLY */

/* To align the pointer to the next or previous page boundary.
   The pointer is unchanged if it is already on a page boundary */
#define PAGE_ALIGN(addr)	(((addr)+PAGE_SIZE-1)&PAGE_MASK)
#define PAGE_ALIGN_PREV(addr)	((addr)&PAGE_MASK)


#ifndef __ASSEMBLY__

extern int console_loglevel;

#endif /* __ASSEMBLY__ */

/* This handles the memory map. (i hope) 
 * taking the lead from the alpha port the VAX PAGE_OFFSET is 
 * identified as being the start of kernel S0 (KSEG) space */

#define __PAGE_OFFSET		(0x80000000)
#define PAGE_OFFSET		__PAGE_OFFSET
#define __pa(x)			((unsigned long) (x) - PAGE_OFFSET)
#define __va(x)			((void *)((unsigned long) (x) + PAGE_OFFSET))

/* Find this SPTE for addr and extract the PFN from that.  This is safe
   to use for _any_ S0 address */
#define MAP_NR(addr)		(((GET_HWSPTE_VIRT(addr))->hwpte & PAGELET_PFN_MASK) >> 3)

#define virt_to_page(kaddr)	(mem_map + MAP_NR(kaddr))
#define pfn_valid(pfn)		((pfn) < max_mapnr)

#define pfn_to_page(pfn)	(mem_map + (pfn))
#define page_to_pfn(page)	((unsigned long)((page) - mem_map))

#define virt_addr_valid(kaddr)	pfn_valid(MAP_NR(kaddr))

#define VM_DATA_DEFAULT_FLAGS	(VM_READ | VM_WRITE | VM_EXEC | \
					VM_MAYREAD | VM_MAYWRITE | VM_MAYEXEC)

#endif /* __KERNEL__ */

#endif /* _VAX_PAGE_H */

