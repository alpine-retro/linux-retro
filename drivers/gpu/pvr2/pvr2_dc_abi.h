/* SPDX-License-Identifier: GPL-2.0 */
/*
 * pvr2_dc_abi.h - userland ABI for the Dreamcast PowerVR2 submission device.
 *
 * /dev/pvr lets a userland 3D stack (libpvr/GLdc) drive the PowerVR2 directly:
 *   - mmap(fd, .., offset = physical base): maps one of the hardware windows
 *     reported by PVR2_DC_IOC_INFO (VRAM, the register block, or the TA input
 *     FIFO), uncached.  The offset is the physical address of the window.
 *   - PVR2_DC_IOC_WAIT_VSYNC / _WAIT_RENDER: block until the next vertical
 *     blank / end-of-render interrupt, for page flipping and scene completion.
 *
 * This header is shared verbatim with the userland library.
 */
#ifndef _PVR2_DC_ABI_H
#define _PVR2_DC_ABI_H

#include <linux/types.h>
#include <linux/ioctl.h>

struct pvr2_dc_info {
	__u32 vram_phys, vram_size;
	__u32 regs_phys, regs_size;
	__u32 ta_fifo_phys, ta_fifo_size;
};

#define PVR2_DC_IOC_MAGIC 'P'
#define PVR2_DC_IOC_INFO        _IOR(PVR2_DC_IOC_MAGIC, 0, struct pvr2_dc_info)
#define PVR2_DC_IOC_WAIT_VSYNC  _IO(PVR2_DC_IOC_MAGIC, 1)
#define PVR2_DC_IOC_WAIT_RENDER _IO(PVR2_DC_IOC_MAGIC, 2)

#endif /* _PVR2_DC_ABI_H */
