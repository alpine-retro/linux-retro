// SPDX-License-Identifier: GPL-2.0
/*
 * Sega Dreamcast PowerVR2 tile-accelerator submission device (/dev/pvr).
 *
 * A deliberately thin shim that hands a userland 3D stack (libpvr/GLdc) the
 * privileged primitives it needs, while pvr2fb keeps owning modeset/scanout:
 *
 *   - mmap of the three hardware windows (VRAM, the PVR/TA register block, and
 *     the TA input FIFO at 0x10000000), uncached, selected by the mmap offset =
 *     physical base.  Userland programs the render/TA registers directly and
 *     issues STARTRENDER through the mapped register block.
 *   - write() streams a polygon-parameter buffer into the TA input FIFO.  The
 *     FIFO only accepts 32-byte burst transactions; ordinary uncached CPU word
 *     stores (all a userland mmap can do) are silently dropped by real Holly,
 *     so submission goes through the PowerVR2 CH2 cascade DMA -- the same DMA
 *     path pvr2fb uses to blit to VRAM, redirected at the TA FIFO.
 *   - blocking waits for the vertical-blank and end-of-render interrupts, for
 *     page flipping and scene completion.
 *
 * The TA/ISP/TSP themselves live in hardware (and in QEMU's dc-ta model); this
 * driver adds no rendering logic of its own.
 *
 * Copyright (c) 2026 Florian Fuchs
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/mm.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/gfp.h>
#include <linux/mutex.h>
#include <linux/miscdevice.h>
#include <linux/interrupt.h>
#include <linux/wait.h>
#include <linux/sched.h>
#include <linux/atomic.h>
#include <linux/err.h>
#include <linux/uaccess.h>
#include <linux/minmax.h>
#include <mach/sysasic.h>
#include <mach/dma.h>
#include <asm/dma.h>
#include <asm/cacheflush.h>

#include "pvr2_dc_abi.h"

/* Dreamcast physical windows (the P2 aliases pvr2fb uses map to these). */
#define PVR2_VRAM_PHYS     0x05000000
#define PVR2_VRAM_SIZE     (8 * 1024 * 1024)
#define PVR2_REGS_PHYS     0x005f8000
#define PVR2_REGS_SIZE     0x00002000
#define PVR2_TAFIFO_PHYS   0x10000000
#define PVR2_TAFIFO_SIZE   (16 * 1024 * 1024)

/*
 * TA submission via the PowerVR2 CH2 cascade DMA.
 *
 * The SH-4 on-chip DMAC channel 2 (PVR2_CASCADE_CHAN) supplies the data; the
 * PVR2 DMA controller (channel CONFIG_NR_ONCHIP_DMA_CHANNELS) drives it onto
 * the G2/PVR bus.  pvr2fb already proves this path against VRAM; we point the
 * destination at the TA input FIFO (0x10000000) instead.  The parameters are
 * copied into a physically-contiguous, cache-writeback bounce buffer, flushed,
 * then DMA'd; completion is the HW_EVENT_PVR2_DMA interrupt (raised by
 * arch/sh/drivers/dma/dma-pvr2.c, which we depend on via CONFIG_PVR2_DMA).
 */
#define PVR2_TA_BOUNCE     (256 * 1024)          /* max bytes per DMA burst */

static const unsigned int shdma   = PVR2_CASCADE_CHAN;
static const unsigned int pvr2dma = CONFIG_NR_ONCHIP_DMA_CHANNELS;

struct pvr2_dc {
	struct miscdevice misc;
	wait_queue_head_t vsync_wq;
	wait_queue_head_t render_wq;
	atomic_t vsync_count;
	atomic_t render_count;
};

static struct pvr2_dc *pvr2;

/* ------------------------------ TA submit -------------------------------- */

static u8 *ta_bounce;                  /* contiguous DMA bounce for the params */
static DEFINE_MUTEX(ta_submit_lock);

/*
 * DMA one already-populated bounce buffer (src is a kernel-logical address,
 * len is a 32-byte multiple) into the TA input FIFO.
 *
 * pvr2fb leaves LMMODE0 = 1 for its linear 32-bit VRAM window; the TA polygon
 * FIFO wants the 64-bit area-0 view (LMMODE0 = 0, as KOS's pvr_dma sets it), so
 * flip it for the transfer and restore what pvr2fb expects afterwards.  Called
 * under ta_submit_lock; the DMA channels are shared with pvr2fb's console
 * writes, which are serialised against rendering by userland in practice.
 */
static void pvr2_ta_dma(unsigned long src, size_t len)
{
	unsigned long lmmode0;

	dma_configure_channel(shdma, 0x12c1);

	/*
	 * The params were just written through the cacheable kernel mapping;
	 * write the dcache back or the DMAC reads stale lines (32-byte holes).
	 */
	flush_cache_all();

	lmmode0 = __raw_readl(PVR2_DMA_LMMODE0);
	__raw_writel(0, PVR2_DMA_LMMODE0);

	dma_write(shdma, src, 0, len);
	dma_write(pvr2dma, 0, PVR2_TAFIFO_PHYS, len);
	dma_wait_for_completion(pvr2dma);

	__raw_writel(lmmode0, PVR2_DMA_LMMODE0);
}

static ssize_t pvr2_write(struct file *file, const char __user *ubuf,
			  size_t len, loff_t *off)
{
	size_t done = 0;
	int ret;

	if (len == 0)
		return 0;
	if (len % 32)
		return -EINVAL;

	mutex_lock(&ta_submit_lock);
	while (done < len) {
		size_t chunk = min(len - done, (size_t)PVR2_TA_BOUNCE);

		if (copy_from_user(ta_bounce, ubuf + done, chunk)) {
			ret = -EFAULT;
			goto out;
		}
		pvr2_ta_dma((unsigned long)ta_bounce, chunk);
		done += chunk;
	}
	ret = len;
out:
	mutex_unlock(&ta_submit_lock);
	return ret;
}

/* --------------------------------- IRQs ---------------------------------- */

static irqreturn_t pvr2_vsync_isr(int irq, void *dev_id)
{
	struct pvr2_dc *d = dev_id;

	atomic_inc(&d->vsync_count);
	wake_up_all(&d->vsync_wq);
	return IRQ_HANDLED;
}

static irqreturn_t pvr2_render_isr(int irq, void *dev_id)
{
	struct pvr2_dc *d = dev_id;

	atomic_inc(&d->render_count);
	wake_up_all(&d->render_wq);
	return IRQ_HANDLED;
}

/* --------------------------------- mmap ---------------------------------- */

static bool pvr2_window_ok(unsigned long phys, unsigned long size)
{
	static const struct {
		unsigned long base, len;
	} win[] = {
		{ PVR2_VRAM_PHYS,   PVR2_VRAM_SIZE },
		{ PVR2_REGS_PHYS,   PVR2_REGS_SIZE },
		{ PVR2_TAFIFO_PHYS, PVR2_TAFIFO_SIZE },
	};
	int i;

	if (!size || (phys + size) < phys) {
		return false;
	}
	for (i = 0; i < ARRAY_SIZE(win); i++) {
		if (phys >= win[i].base &&
		    phys + size <= win[i].base + win[i].len) {
			return true;
		}
	}
	return false;
}

static int pvr2_mmap(struct file *file, struct vm_area_struct *vma)
{
	unsigned long size = vma->vm_end - vma->vm_start;
	unsigned long phys = vma->vm_pgoff << PAGE_SHIFT;

	if (!pvr2_window_ok(phys, size)) {
		return -EINVAL;
	}

	/* Registers and the TA FIFO must be uncached; VRAM too for coherence
	 * with the display/TA hardware that also touches it. */
	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);

	if (io_remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff, size,
			       vma->vm_page_prot)) {
		return -EAGAIN;
	}
	return 0;
}

/* -------------------------------- ioctl ---------------------------------- */

static long pvr2_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct pvr2_dc *d = pvr2;

	switch (cmd) {
	case PVR2_DC_IOC_INFO: {
		struct pvr2_dc_info info = {
			.vram_phys    = PVR2_VRAM_PHYS,
			.vram_size    = PVR2_VRAM_SIZE,
			.regs_phys    = PVR2_REGS_PHYS,
			.regs_size    = PVR2_REGS_SIZE,
			.ta_fifo_phys = PVR2_TAFIFO_PHYS,
			.ta_fifo_size = PVR2_TAFIFO_SIZE,
		};

		if (copy_to_user((void __user *)arg, &info, sizeof(info))) {
			return -EFAULT;
		}
		return 0;
	}
	case PVR2_DC_IOC_WAIT_VSYNC: {
		int cur = atomic_read(&d->vsync_count);

		return wait_event_interruptible(d->vsync_wq,
				atomic_read(&d->vsync_count) != cur);
	}
	case PVR2_DC_IOC_WAIT_RENDER: {
		int cur = atomic_read(&d->render_count);

		return wait_event_interruptible(d->render_wq,
				atomic_read(&d->render_count) != cur);
	}
	default:
		return -ENOTTY;
	}
}

static const struct file_operations pvr2_fops = {
	.owner		= THIS_MODULE,
	.mmap		= pvr2_mmap,
	.write		= pvr2_write,
	.unlocked_ioctl	= pvr2_ioctl,
	.llseek		= noop_llseek,
};

/* ------------------------------- lifecycle ------------------------------- */

static int __init pvr2_dc_init(void)
{
	struct pvr2_dc *d;
	int ret;

	d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (!d) {
		return -ENOMEM;
	}
	init_waitqueue_head(&d->vsync_wq);
	init_waitqueue_head(&d->render_wq);
	atomic_set(&d->vsync_count, 0);
	atomic_set(&d->render_count, 0);
	d->misc.minor = MISC_DYNAMIC_MINOR;
	d->misc.name = "pvr";
	d->misc.fops = &pvr2_fops;

	ret = misc_register(&d->misc);
	if (ret) {
		goto err_free;
	}

	/* VSYNC is shared with pvr2fb (which requests it IRQF_SHARED). */
	ret = request_irq(HW_EVENT_VSYNC, pvr2_vsync_isr, IRQF_SHARED,
			  "pvr2-vsync", d);
	if (ret) {
		goto err_misc;
	}
	ret = request_irq(HW_EVENT_PVR_RENDER, pvr2_render_isr, 0,
			  "pvr2-render", d);
	if (ret) {
		goto err_vsync;
	}

	/* Physically-contiguous bounce for the CH2 cascade DMA to the TA FIFO. */
	ta_bounce = (u8 *)__get_free_pages(GFP_KERNEL, get_order(PVR2_TA_BOUNCE));
	if (!ta_bounce) {
		ret = -ENOMEM;
		goto err_render;
	}

	pvr2 = d;
	pr_info("pvr2_dc: /dev/pvr ready (VRAM %uMB, regs, TA FIFO, CH2-DMA submit)\n",
		PVR2_VRAM_SIZE >> 20);
	return 0;

err_render:
	free_irq(HW_EVENT_PVR_RENDER, d);
err_vsync:
	free_irq(HW_EVENT_VSYNC, d);
err_misc:
	misc_deregister(&d->misc);
err_free:
	kfree(d);
	return ret;
}

static void __exit pvr2_dc_exit(void)
{
	struct pvr2_dc *d = pvr2;

	free_pages((unsigned long)ta_bounce, get_order(PVR2_TA_BOUNCE));
	free_irq(HW_EVENT_PVR_RENDER, d);
	free_irq(HW_EVENT_VSYNC, d);
	misc_deregister(&d->misc);
	kfree(d);
	pvr2 = NULL;
}

module_init(pvr2_dc_init);
module_exit(pvr2_dc_exit);

MODULE_AUTHOR("Florian Fuchs");
MODULE_DESCRIPTION("Dreamcast PowerVR2 tile-accelerator submission device");
MODULE_LICENSE("GPL v2");
