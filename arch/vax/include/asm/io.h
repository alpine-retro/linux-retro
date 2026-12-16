#ifndef __VAX_IO_H
#define __VAX_IO_H
/* atp Jan 2001, junked old io.h. 
 * 		 wasnt sure about old one, so it was easiest to 
 *		 start afresh. 
 */


#ifdef __KERNEL__

#include <linux/vmalloc.h>
#include <asm/page.h>
#include <asm/mm/virtmap.h>  /* virt_to_phys stuff */


/* FIXME: What is the proper value for this ? */

#define IO_SPACE_LIMIT 0xffffffff

#define __io_virt(x)            ((void *)(PAGE_OFFSET | (unsigned long)(x)))
#define __io_phys(x)            ((unsigned long)(x) & ~PAGE_OFFSET)

/*
 * readX/writeX() are used to access memory mapped devices. On some
 * architectures the memory mapped IO stuff needs to be accessed
 * differently.
 */

#define readb(addr) (*(volatile unsigned char *) __io_virt(addr))
#define readw(addr) (*(volatile unsigned short *) __io_virt(addr))
#define readl(addr) (*(volatile unsigned int *) __io_virt(addr))

#define writeb(b,addr) (*(volatile unsigned char *) __io_virt(addr) = (b))
#define writew(b,addr) (*(volatile unsigned short *) __io_virt(addr) = (b))
#define writel(b,addr) (*(volatile unsigned int *) __io_virt(addr) = (b))

/* The __raw variants are the ones the generic I/O helpers build on. */
#define __raw_readb(addr)	(*(volatile unsigned char *) __io_virt(addr))
#define __raw_readw(addr)	(*(volatile unsigned short *) __io_virt(addr))
#define __raw_readl(addr)	(*(volatile unsigned int *) __io_virt(addr))

#define __raw_writeb(b, addr)	(*(volatile unsigned char *) __io_virt(addr) = (b))
#define __raw_writew(b, addr)	(*(volatile unsigned short *) __io_virt(addr) = (b))
#define __raw_writel(b, addr)	(*(volatile unsigned int *) __io_virt(addr) = (b))

/* Anything we do not define ourselves (ioremap_uc, ioport_map, ...). */
#include <asm-generic/io.h>

#define memset_io(a,b,c)        memset(__io_virt(a),(b),(c))
#define memcpy_fromio(a,b,c)    memcpy((a),__io_virt(b),(c))
#define memcpy_toio(a,b,c)      memcpy(__io_virt(a),(b),(c))

#define inb_p(addr)		readb(addr)
#define inb(addr)		readb(addr)

#define outb(x, addr)		((void) writeb(x, addr))
#define outb_p(x, addr)		outb(x, addr)

#define xlate_dev_mem_ptr(p)	__va(p)
#define xlate_dev_kmem_ptr(p)	(p)

#endif /* __KERNEL__ */

#endif /* __VAX_IO_H */
