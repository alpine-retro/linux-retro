#ifndef _VAX_DMA_H
#define _VAX_DMA_H 1


/* This structure is used to keep track of bug map register
   allocations.  You get one from a bus driver's alloc_mapreg
   function and release it by calling the bus driver's unmap
   function.  */

struct vax_dmamap {
        unsigned int reg;
        unsigned int pagelets;
        void *virtaddr;
        unsigned int busaddr;
};


/* Some peripherals are limited by their PC/ISA designs/heritage. */

/* max dma address is 16mb used in mm/init.c*/ 
#define MAX_DMA_ADDRESS (PAGE_OFFSET+0x1000000)

#endif /* _VAX_DMA_H */
