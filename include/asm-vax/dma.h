#ifndef _VAX_DMA_H
#define _VAX_DMA_H 1

/* Some peripherals are limited by their PC/ISA designs/heritage. */

/* max dma address is 16mb used in mm/init.c*/ 
#define MAX_DMA_ADDRESS (PAGE_OFFSET+0x1000000)
#define MAX_DMA_CHANNELS 8

extern int request_dma(unsigned int dmanr, const char * device_id);	/* reserve a DMA channel */
extern void free_dma(unsigned int dmanr);	/* release it again */

#endif /* _VAX_DMA_H */
