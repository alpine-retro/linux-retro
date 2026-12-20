/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef _PLATFORM_DATA_TX3912FB_H
#define _PLATFORM_DATA_TX3912FB_H

struct tx3912fb_pdata {
	unsigned int xres;
	unsigned int yres;
	unsigned int bpp;
	unsigned long smem_start;
	unsigned long smem_len;
};

#endif
