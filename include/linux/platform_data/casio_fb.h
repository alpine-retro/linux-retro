/* SPDX-License-Identifier: GPL-2.0+ */
#ifndef __PLATFORM_DATA_CASIO_FB_H
#define __PLATFORM_DATA_CASIO_FB_H

struct casio_fb_pdata {
	unsigned long phys;		/* VRAM physical address */
	unsigned long vram_size;
	unsigned int xres;
	unsigned int yres;
	unsigned int stride;		/* bytes per scanline */
	void (*backlight)(int on);
};

#endif
