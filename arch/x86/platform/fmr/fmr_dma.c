// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fujitsu FMR uPD71071 DMA controller.
 *
 * Four channels at 0xa0..0xaf.  Unlike the PC's 8237 there are no page
 * registers and no first/last flip-flop: the address is a plain 24 bit
 * register written as three bytes, and the low/high halves of the count and
 * address are separate ports.  Writes reach both the base and the current
 * register of the selected channel, so there is no separate "set base" step
 * for a one-shot transfer.
 *
 * Register map (offset from 0xa0):
 *	0x00	reset (bit 0) and bus width (bit 1)
 *	0x01	channel select (bits 0-1), base register set (bit 2)
 *	0x02/0x03	count, low byte and high byte
 *	0x04..0x06  address, low, middle and high byte
 *	0x08/0x09  command, low and high byte
 *	0x0a	mode of the selected channel
 *	0x0b	status: bits 0-3 terminal count, bits 4-7 request; a read
 *		clears the terminal count bits
 *	0x0e	software request
 *	0x0f	mask: one bit per channel, set means masked
 *
 * Mode bits used here: 0x40 single transfer, 0x20 address decrement,
 * 0x04 I/O to memory, 0x08 memory to I/O, bits 0-1 channel.
 *
 * Register numbers come from the cscp-linux fmr70 machine
 * (src/vm/upd71071.cpp) and have not been checked against FMR hardware
 * documentation.
 */

#include <linux/errno.h>
#include <linux/export.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/spinlock.h>

#include <asm/fmr.h>
#include <asm/io.h>

#define FMR_DMA_RESET		0x00
#define FMR_DMA_CHSEL		0x01
#define FMR_DMA_COUNT_LO	0x02
#define FMR_DMA_COUNT_HI	0x03
#define FMR_DMA_ADDR_LO		0x04
#define FMR_DMA_ADDR_MID	0x05
#define FMR_DMA_ADDR_HI		0x06
#define FMR_DMA_MODE		0x0a
#define FMR_DMA_STATUS		0x0b
#define FMR_DMA_MASK		0x0f

#define FMR_DMA_MODE_MEM_TO_IO	0x08
#define FMR_DMA_MODE_IO_TO_MEM	0x04
#define FMR_DMA_MODE_SINGLE	0x40

#define FMR_DMA_MASK_ALL	0x0f

/* Polls of the status register while a transfer is running. */
#define FMR_DMA_POLLS		200000

static DEFINE_SPINLOCK(fmr_dma_lock);

static void fmr_dma_select(unsigned int channel)
{
	outb(channel & 0x03, FMR_DMA_BASE + FMR_DMA_CHSEL);
}

/*
 * Program a one-shot transfer and unmask the channel.  @phys must be a
 * 24 bit physical address; @count is a byte count.
 */
int fmr_dma_start(unsigned int channel, unsigned long phys, unsigned int count,
		  bool to_memory)
{
	unsigned long flags;
	u8 mode;

	if (!count || phys + count > 0x1000000)
		return -EINVAL;

	mode = FMR_DMA_MODE_SINGLE | (channel & 0x03) |
	       (to_memory ? FMR_DMA_MODE_IO_TO_MEM : FMR_DMA_MODE_MEM_TO_IO);

	spin_lock_irqsave(&fmr_dma_lock, flags);

	fmr_dma_select(channel);
	outb((count - 1) & 0xff, FMR_DMA_BASE + FMR_DMA_COUNT_LO);
	outb(((count - 1) >> 8) & 0xff, FMR_DMA_BASE + FMR_DMA_COUNT_HI);
	outb(phys & 0xff, FMR_DMA_BASE + FMR_DMA_ADDR_LO);
	outb((phys >> 8) & 0xff, FMR_DMA_BASE + FMR_DMA_ADDR_MID);
	outb((phys >> 16) & 0xff, FMR_DMA_BASE + FMR_DMA_ADDR_HI);
	outb(mode, FMR_DMA_BASE + FMR_DMA_MODE);

	/* Unmask this channel, everything else stays masked. */
	outb(FMR_DMA_MASK_ALL & ~(1 << (channel & 0x03)),
	     FMR_DMA_BASE + FMR_DMA_MASK);

	spin_unlock_irqrestore(&fmr_dma_lock, flags);

	return 0;
}
EXPORT_SYMBOL_GPL(fmr_dma_start);

void fmr_dma_stop(unsigned int channel)
{
	unsigned long flags;

	spin_lock_irqsave(&fmr_dma_lock, flags);
	outb(FMR_DMA_MASK_ALL, FMR_DMA_BASE + FMR_DMA_MASK);
	spin_unlock_irqrestore(&fmr_dma_lock, flags);
}
EXPORT_SYMBOL_GPL(fmr_dma_stop);

/* Wait for the terminal count of one channel. */
int fmr_dma_wait(unsigned int channel)
{
	int i;

	for (i = 0; i < FMR_DMA_POLLS; i++) {
		/* A read of the status register clears the count bits. */
		u8 status = inb(FMR_DMA_BASE + FMR_DMA_STATUS);

		if (status & (1 << (channel & 0x03)))
			return 0;
		cpu_relax();
	}

	return -ETIMEDOUT;
}
EXPORT_SYMBOL_GPL(fmr_dma_wait);

/* Bytes still to move in the current transfer. */
unsigned int fmr_dma_remaining(unsigned int channel)
{
	unsigned int count;

	spin_lock(&fmr_dma_lock);
	fmr_dma_select(channel);
	count = inb(FMR_DMA_BASE + FMR_DMA_COUNT_HI) << 8;
	count |= inb(FMR_DMA_BASE + FMR_DMA_COUNT_LO);
	spin_unlock(&fmr_dma_lock);

	return count + 1;
}
EXPORT_SYMBOL_GPL(fmr_dma_remaining);

void __init fmr_dma_init(void)
{
	/* Reset the controller: all channels masked, mode registers clear. */
	outb(0x01, FMR_DMA_BASE + FMR_DMA_RESET);
	outb(0x00, FMR_DMA_BASE + FMR_DMA_RESET);
	outb(FMR_DMA_MASK_ALL, FMR_DMA_BASE + FMR_DMA_MASK);
}

/*
 * A buffer the controller can address: contiguous physical memory below
 * 16 MiB.  dma_alloc_coherent() cannot be trusted here because fmr_defconfig
 * builds without ZONE_DMA, so the pages are found by hand and freed again
 * when they are out of reach.
 *
 * A smaller block is accepted when the requested size does not fit, and
 * @size is updated to what was really allocated, so a caller that gets the
 * buffer back cannot talk itself into moving more than it owns.  Returns
 * NULL, with @size unchanged, when even a single page is out of reach.
 */
void *fmr_dma_alloc(size_t *size, dma_addr_t *addr)
{
	unsigned int order = get_order(*size);
	int i;

	for (i = order; i >= 0; i--) {
		struct page *page = alloc_pages(GFP_KERNEL | __GFP_ZERO |
						__GFP_NOWARN, i);

		if (!page)
			continue;
		if (page_to_phys(page) + (PAGE_SIZE << i) <= 0x1000000) {
			*addr = page_to_phys(page);
			*size = PAGE_SIZE << i;
			return page_address(page);
		}
		__free_pages(page, i);
	}

	return NULL;
}
EXPORT_SYMBOL_GPL(fmr_dma_alloc);

void fmr_dma_free(void *buf, size_t size)
{
	free_pages((unsigned long)buf, get_order(size));
}
EXPORT_SYMBOL_GPL(fmr_dma_free);
