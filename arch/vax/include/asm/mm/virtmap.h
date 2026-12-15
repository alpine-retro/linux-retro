#ifndef _VAX_ASM_VIRT_H
#define _VAX_ASM_VIRT_H


#define __io_virt(x)		((void *)(PAGE_OFFSET | (unsigned long)(x)))
#define __io_phys(x)		((unsigned long)(x) & ~PAGE_OFFSET)

/*
 * Change virtual addresses to physical addresses and vv.
 * These are pretty trivial
 */
extern inline unsigned long virt_to_phys(volatile void * address)
{
	return __io_phys(address);
}

extern inline void * phys_to_virt(unsigned long address)
{
	return __io_virt(address);
}

extern void *ioremap(unsigned long offset, unsigned long size);

/*
 * This one maps high address device memory and turns off caching for that area.
 * it's useful if some control registers are in such an area and write combining
 * or read caching is not desirable.
 * 
 * I don't think this needs to be treated differently on a VAX.  IO space 
 * is handled slightly different wrt caching and accesses, and I think that
 * will take care of everything for us.
 */
extern inline void * ioremap_nocache (unsigned long offset, unsigned long size)
{
        return ioremap(offset, size );
}

extern void iounmap(void *addr);

/* the VAX has no write combining or write through mapping */
#define ioremap_wc(offset, size)	ioremap((offset), (size))
#define ioremap_wt(offset, size)	ioremap((offset), (size))
#define ioremap_cache(offset, size)	ioremap((offset), (size))


/* Needed for BIO layer.  Convert a struct page * to a physical address */
#define page_to_phys(page)     (((page) - mem_map) << PAGE_SHIFT)

#endif /* _VAX_ASM_VIRT_H */
