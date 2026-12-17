/*
 *  linux/drivers/video/offb.c -- Open Firmware based frame buffer device
 *
 *	Copyright (C) 1997 Geert Uytterhoeven
 *
 *  This driver is partly based on the PowerMac console driver:
 *
 *	Copyright (C) 1996 Paul Mackerras
 *
 *  This file is subject to the terms and conditions of the GNU General Public
 *  License. See the file COPYING in the main directory of this archive for
 *  more details.
 */

#include <linux/aperture.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/mm.h>
#include <linux/vmalloc.h>
#include <linux/delay.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/interrupt.h>
#include <linux/fb.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/pci.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <asm/io.h>

#ifdef CONFIG_PPC32
#include <asm/bootx.h>
#endif

#include "macmodes.h"

/* Supported palette hacks */
enum {
	cmap_unknown,
	cmap_simple,		/* ATI Mach64 */
	cmap_r128,		/* ATI Rage128 */
	cmap_M3A,		/* ATI Rage Mobility M3 Head A */
	cmap_M3B,		/* ATI Rage Mobility M3 Head B */
	cmap_radeon,		/* ATI Radeon */
	cmap_gxt2000,		/* IBM GXT2000 */
	cmap_avivo,		/* ATI R5xx */
	cmap_qemu,		/* qemu vga */
	cmap_pdm,		/* PDM ariel2 / Keystone DAC */
	cmap_av,		/* A/V CLUT */
	cmap_hpv,		/* HPV (VDS) CLUT */
};

struct offb_par {
	volatile void __iomem *cmap_adr;
	volatile void __iomem *cmap_data;
	void __iomem *cmap_map;
	void __iomem *aux_map;
	void __iomem *pdm_map;
	int cmap_type;
	int blanked;
	u32 pseudo_palette[16];
	resource_size_t base;
	resource_size_t size;
	spinlock_t cmap_lock;
	u8 pdm_screens;
	int pdm_screen;
	u8 pdm_bpp;
};

#ifdef CONFIG_PPC32
extern boot_infos_t *boot_infos;
#endif

/* Definitions used by the Avivo palette hack */
#define AVIVO_DC_LUT_RW_SELECT                  0x6480
#define AVIVO_DC_LUT_RW_MODE                    0x6484
#define AVIVO_DC_LUT_RW_INDEX                   0x6488
#define AVIVO_DC_LUT_SEQ_COLOR                  0x648c
#define AVIVO_DC_LUT_PWL_DATA                   0x6490
#define AVIVO_DC_LUT_30_COLOR                   0x6494
#define AVIVO_DC_LUT_READ_PIPE_SELECT           0x6498
#define AVIVO_DC_LUT_WRITE_EN_MASK              0x649c
#define AVIVO_DC_LUT_AUTOFILL                   0x64a0

#define AVIVO_DC_LUTA_CONTROL                   0x64c0
#define AVIVO_DC_LUTA_BLACK_OFFSET_BLUE         0x64c4
#define AVIVO_DC_LUTA_BLACK_OFFSET_GREEN        0x64c8
#define AVIVO_DC_LUTA_BLACK_OFFSET_RED          0x64cc
#define AVIVO_DC_LUTA_WHITE_OFFSET_BLUE         0x64d0
#define AVIVO_DC_LUTA_WHITE_OFFSET_GREEN        0x64d4
#define AVIVO_DC_LUTA_WHITE_OFFSET_RED          0x64d8

#define AVIVO_DC_LUTB_CONTROL                   0x6cc0
#define AVIVO_DC_LUTB_BLACK_OFFSET_BLUE         0x6cc4
#define AVIVO_DC_LUTB_BLACK_OFFSET_GREEN        0x6cc8
#define AVIVO_DC_LUTB_BLACK_OFFSET_RED          0x6ccc
#define AVIVO_DC_LUTB_WHITE_OFFSET_BLUE         0x6cd0
#define AVIVO_DC_LUTB_WHITE_OFFSET_GREEN        0x6cd4
#define AVIVO_DC_LUTB_WHITE_OFFSET_RED          0x6cd8

/* PDM motherboard video (Ariel II) */
#define PDM_FRAMEBUF_MAX_SIZE	0x96000
#define PDM_VIDEO_MODE		0
#define PDM_VIDEO_PIXELDEPTH	1
#define PDM_MONITOR_ID		2
#define PDM_CLUT_CONTROL	2

#define KEYSTONE_POWER_REG	0x21
#define KEYSTONE_DAC_OFFSET	0xe000

/* A/V onboard video CLUT and VBL registers */
#define AV_VBL_STATUS		0x00
#define AV_CLEAR_VBL		0x120
#define AV_CLUT_DATA_OFFSET	0x10

/* HPV (Radacal VDS) video CLUT and VBL registers */
#define HPV_OVERFLOW_REG	0xf0
#define HPV_INT_MASK_REG	0x108
#define HPV_INT_STATUS_REG	0x110
#define HPV_CLEAR_VBL_REG	0x128
#define HPV_CLUT_ADDR_REG	0x207
#define HPV_CLUT_DATA_REG	0x237

enum {
	OFFB_PDM_SCREEN_512x384_60,
	OFFB_PDM_SCREEN_640x480_VGA,
	OFFB_PDM_SCREEN_640x480_67,
	OFFB_PDM_SCREEN_640x870_75,
	OFFB_PDM_SCREEN_832x624_75,
};

struct offb_pdm_screen {
	u8 value;
	u16 width;
	u16 height;
	u8 maxdepth;
};

static const struct offb_pdm_screen offb_pdm_screens[] = {
	[OFFB_PDM_SCREEN_512x384_60]	= { 0x02, 512, 384, 16 },
	[OFFB_PDM_SCREEN_640x480_VGA]	= { 0x0b, 640, 480, 8 },
	[OFFB_PDM_SCREEN_640x480_67]	= { 0x06, 640, 480, 16 },
	[OFFB_PDM_SCREEN_640x870_75]	= { 0x01, 640, 870, 8 },
	[OFFB_PDM_SCREEN_832x624_75]	= { 0x09, 832, 624, 8 },
};

enum {
	OFFB_DISPLAY_12INCH		= 2,
	OFFB_DISPLAY_STANDARD		= 3,
	OFFB_DISPLAY_PORTRAIT		= 4,
	OFFB_DISPLAY_PORTRAIT_MONO	= 5,
	OFFB_DISPLAY_16INCH		= 6,
	OFFB_DISPLAY_19INCH		= 7,
	OFFB_DISPLAY_21INCH		= 8,
	OFFB_DISPLAY_21INCH_MONO	= 9,
	OFFB_DISPLAY_VGA		= 10,
	OFFB_DISPLAY_NTSC		= 11,
	OFFB_DISPLAY_PAL		= 12,
	OFFB_DISPLAY_MULTISCAN_BAND1	= 13,
	OFFB_DISPLAY_MULTISCAN_BAND2	= 14,
	OFFB_DISPLAY_MULTISCAN_BAND3	= 15,
};

struct offb_pdm_monitor {
	u8 basesense;
	u8 extsense;
	u8 display;
};

static const struct offb_pdm_monitor offb_pdm_monitors[] = {
	{ 0, 0x00, OFFB_DISPLAY_21INCH },
	{ 1, 0x14, OFFB_DISPLAY_PORTRAIT_MONO },
	{ 2, 0x21, OFFB_DISPLAY_12INCH },
	{ 3, 0x31, OFFB_DISPLAY_21INCH },
	{ 3, 0x34, OFFB_DISPLAY_21INCH_MONO },
	{ 3, 0x35, OFFB_DISPLAY_21INCH_MONO },
	{ 4, 0x0a, OFFB_DISPLAY_NTSC },
	{ 5, 0x1e, OFFB_DISPLAY_PORTRAIT },
	{ 6, 0x03, OFFB_DISPLAY_MULTISCAN_BAND1 },
	{ 6, 0x0b, OFFB_DISPLAY_MULTISCAN_BAND2 },
	{ 6, 0x23, OFFB_DISPLAY_MULTISCAN_BAND3 },
	{ 6, 0x2b, OFFB_DISPLAY_STANDARD },
	{ 7, 0x00, OFFB_DISPLAY_PAL },
	{ 7, 0x14, OFFB_DISPLAY_NTSC },
	{ 7, 0x17, OFFB_DISPLAY_VGA },
	{ 7, 0x2d, OFFB_DISPLAY_16INCH },
	{ 7, 0x30, OFFB_DISPLAY_PAL },
	{ 7, 0x3a, OFFB_DISPLAY_19INCH },
	{ 7, 0x3f, 0 },
};

struct offb_pdm_capability {
	u8 display;
	u8 modes;
	const char *name;
};

static const struct offb_pdm_capability offb_pdm_capabilities[] = {
	{ OFFB_DISPLAY_12INCH,		1 << OFFB_PDM_SCREEN_512x384_60,
	  "12 Inch Display" },
	{ OFFB_DISPLAY_STANDARD,	1 << OFFB_PDM_SCREEN_640x480_67,
	  "12/13/14 Inch Display" },
	{ OFFB_DISPLAY_PORTRAIT,	1 << OFFB_PDM_SCREEN_640x870_75,
	  "15 Inch Portrait RGB" },
	{ OFFB_DISPLAY_PORTRAIT_MONO,	1 << OFFB_PDM_SCREEN_640x870_75,
	  "14 Inch Portrait Mono" },
	{ OFFB_DISPLAY_16INCH,		1 << OFFB_PDM_SCREEN_832x624_75,
	  "16 Inch RGB" },
	{ OFFB_DISPLAY_VGA,		1 << OFFB_PDM_SCREEN_640x480_VGA,
	  "VGA Monitor" },
	{ OFFB_DISPLAY_MULTISCAN_BAND1,
	  (1 << OFFB_PDM_SCREEN_640x480_67) |
	  (1 << OFFB_PDM_SCREEN_512x384_60) |
	  (1 << OFFB_PDM_SCREEN_832x624_75),
	  "13-16 Inch Monitor" },
	{ OFFB_DISPLAY_MULTISCAN_BAND2,
	  (1 << OFFB_PDM_SCREEN_832x624_75) |
	  (1 << OFFB_PDM_SCREEN_640x480_67),
	  "13-19 Inch Monitor" },
	{ OFFB_DISPLAY_MULTISCAN_BAND3,
	  (1 << OFFB_PDM_SCREEN_832x624_75) |
	  (1 << OFFB_PDM_SCREEN_640x480_67),
	  "13-21 Inch Monitor" },
};

struct offb_pdm_depth {
	u8 depth;
	u8 control;
};

static const struct offb_pdm_depth offb_pdm_depths[] = {
	{ 1, 0x08 },
	{ 2, 0x09 },
	{ 4, 0x0a },
	{ 8, 0x0b },
	{ 16, 0x0c },
};

static bool offb_is_nbpmac_video(struct device_node *dp)
{
	return dp && (of_node_name_eq(dp, "ariel2") ||
		      of_node_name_eq(dp, "keystone") ||
		      of_node_name_eq(dp, "av") ||
		      of_node_name_eq(dp, "hpv"));
}

static u8 offb_cmap_hw_index(unsigned int regno, unsigned int bpp)
{
	if (bpp > 0 && bpp < 8)
		return (regno << (8 - bpp)) | (0xff >> bpp);
	return regno;
}

static int offb_pdm_depth_index(unsigned int bpp)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(offb_pdm_depths); i++)
		if (offb_pdm_depths[i].depth == bpp)
			return (int)i;
	return -EINVAL;
}

static int offb_pdm_find_screen(struct offb_par *par, unsigned int xres,
				unsigned int yres, unsigned int bpp)
{
	const struct offb_pdm_screen *screen;
	unsigned int i;

	if (par->pdm_screen >= 0 &&
	    par->pdm_screen < (int)ARRAY_SIZE(offb_pdm_screens)) {
		screen = &offb_pdm_screens[par->pdm_screen];
		if (screen->width == xres && screen->height == yres &&
		    bpp <= screen->maxdepth)
			return par->pdm_screen;
	}
	for (i = 0; i < ARRAY_SIZE(offb_pdm_screens); i++) {
		screen = &offb_pdm_screens[i];
		if (!(par->pdm_screens & (1U << i)))
			continue;
		if (screen->width == xres && screen->height == yres &&
		    bpp <= screen->maxdepth)
			return (int)i;
	}
	return -EINVAL;
}

static int offb_pdm_check_var(struct fb_var_screeninfo *var,
			      struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *)info->par;
	unsigned int bpp = var->bits_per_pixel;
	u64 size;

	if (var->nonstd ||
	    (var->vmode & FB_VMODE_MASK) != FB_VMODE_NONINTERLACED)
		return -EINVAL;
	if (offb_pdm_depth_index(bpp) < 0)
		return -EINVAL;
	if (offb_pdm_find_screen(par, var->xres, var->yres, bpp) < 0)
		return -EINVAL;
	size = (((u64)var->xres * bpp + 7) >> 3) * var->yres;
	if (size > PDM_FRAMEBUF_MAX_SIZE)
		return -EINVAL;

	var->xres_virtual = var->xres;
	var->yres_virtual = var->yres;
	var->xoffset = var->yoffset = 0;
	var->grayscale = 0;
	var->nonstd = 0;
	var->vmode = FB_VMODE_NONINTERLACED;
	var->transp.offset = 0;
	var->transp.length = 0;
	var->transp.msb_right = 0;
	switch (bpp) {
	case 1:
	case 2:
	case 4:
		var->red.offset = 0;
		var->red.length = bpp;
		var->green.offset = 0;
		var->green.length = bpp;
		var->blue.offset = 0;
		var->blue.length = bpp;
		break;
	case 8:
		var->red.offset = 0;
		var->red.length = 8;
		var->green.offset = 0;
		var->green.length = 8;
		var->blue.offset = 0;
		var->blue.length = 8;
		break;
	case 16:
		var->red.offset = 10;
		var->red.length = 5;
		var->green.offset = 5;
		var->green.length = 5;
		var->blue.offset = 0;
		var->blue.length = 5;
		break;
	}
	var->red.msb_right = 0;
	var->green.msb_right = 0;
	var->blue.msb_right = 0;
	return 0;
}

static int offb_pdm_set_par(struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *)info->par;
	struct fb_var_screeninfo *var = &info->var;
	unsigned int bpp = var->bits_per_pixel;
	unsigned int new_len;
	unsigned long flags;
	int screen, depth_idx, ret;

	if (!par->pdm_map || !par->cmap_map)
		return 0;
	screen = offb_pdm_find_screen(par, var->xres, var->yres, bpp);
	if (screen < 0)
		return -EINVAL;
	depth_idx = offb_pdm_depth_index(bpp);
	if (depth_idx < 0)
		return -EINVAL;

	new_len = bpp < 8 ? 1 << bpp : 256;
	if (info->cmap.len != new_len) {
		ret = fb_alloc_cmap(&info->cmap, new_len, 0);
		if (ret)
			return ret;
	}

	if (par->pdm_screen != screen || par->pdm_bpp != bpp) {
		spin_lock_irqsave(&par->cmap_lock, flags);
		writeb(offb_pdm_screens[screen].value,
		       par->pdm_map + PDM_VIDEO_MODE);
		writeb(depth_idx, par->pdm_map + PDM_VIDEO_PIXELDEPTH);
		udelay(2);
		writeb(offb_pdm_depths[depth_idx].control,
		       par->cmap_map + PDM_CLUT_CONTROL);
		spin_unlock_irqrestore(&par->cmap_lock, flags);
	}
	par->pdm_screen = screen;
	par->pdm_bpp = bpp;
	info->fix.line_length = ((var->xres * bpp) + 7) / 8;
	if (bpp == 1)
		info->fix.visual = FB_VISUAL_MONO01;
	else if (bpp <= 8)
		info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
	else
		info->fix.visual = FB_VISUAL_TRUECOLOR;
	return 0;
}

static void offb_av_wait_vbl(struct offb_par *par)
{
	writeb(0, par->aux_map + AV_CLEAR_VBL);
	writeb(1, par->aux_map + AV_CLEAR_VBL);
	while (!(readb(par->aux_map + AV_VBL_STATUS) & 1)) {
		/* Order the status read before the next palette write. */
		rmb();
	}
}

static void offb_hpv_wait_vbl(struct offb_par *par)
{
	writeb(0, par->aux_map + HPV_OVERFLOW_REG);
	writeb(1, par->aux_map + HPV_INT_MASK_REG);
	readb(par->aux_map + HPV_CLEAR_VBL_REG);
	while (!(readb(par->aux_map + HPV_INT_STATUS_REG) & 1)) {
		readb(par->aux_map + HPV_OVERFLOW_REG);
		/* Order the status read before the next palette write. */
		rmb();
	}
	readb(par->aux_map + HPV_OVERFLOW_REG);
	writeb(0, par->aux_map + HPV_OVERFLOW_REG);
	writeb(0, par->aux_map + HPV_INT_MASK_REG);
}

static void offb_av_write_color(struct offb_par *par, u8 index,
				u8 red, u8 green, u8 blue)
{
	writeb(index, par->cmap_adr);
	writeb(red, par->cmap_data);
	writeb(green, par->cmap_data);
	writeb(blue, par->cmap_data);
	writeb(0, par->cmap_data);
}

static void offb_hpv_write_color(struct offb_par *par, u8 index,
				 u8 red, u8 green, u8 blue)
{
	writeb(index, par->cmap_adr);
	writeb(red, par->cmap_data);
	writeb(green, par->cmap_data);
	writeb(blue, par->cmap_data);
}

    /*
     *  Set a single color register. The values supplied are already
     *  rounded down to the hardware's capabilities (according to the
     *  entries in the var structure). Return != 0 for invalid regno.
     */

static int offb_setcolreg(u_int regno, u_int red, u_int green, u_int blue,
			  u_int transp, struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *) info->par;

	if (info->fix.visual == FB_VISUAL_TRUECOLOR) {
		u32 *pal = info->pseudo_palette;
		u32 cr = red >> (16 - info->var.red.length);
		u32 cg = green >> (16 - info->var.green.length);
		u32 cb = blue >> (16 - info->var.blue.length);
		u32 value;

		if (regno >= 16)
			return -EINVAL;

		value = (cr << info->var.red.offset) |
			(cg << info->var.green.offset) |
			(cb << info->var.blue.offset);
		if (info->var.transp.length > 0) {
			u32 mask = (1 << info->var.transp.length) - 1;
			mask <<= info->var.transp.offset;
			value |= mask;
		}
		pal[regno] = value;
		return 0;
	}

	if (regno > 255)
		return -EINVAL;

	red >>= 8;
	green >>= 8;
	blue >>= 8;

	if (!par->cmap_adr)
		return 0;

	switch (par->cmap_type) {
	case cmap_simple:
		writeb(regno, par->cmap_adr);
		writeb(red, par->cmap_data);
		writeb(green, par->cmap_data);
		writeb(blue, par->cmap_data);
		break;
	case cmap_M3A:
		/* Clear PALETTE_ACCESS_CNTL in DAC_CNTL */
		out_le32(par->cmap_adr + 0x58,
			 in_le32(par->cmap_adr + 0x58) & ~0x20);
		fallthrough;
	case cmap_r128:
		/* Set palette index & data */
		out_8(par->cmap_adr + 0xb0, regno);
		out_le32(par->cmap_adr + 0xb4,
			 (red << 16 | green << 8 | blue));
		break;
	case cmap_M3B:
		/* Set PALETTE_ACCESS_CNTL in DAC_CNTL */
		out_le32(par->cmap_adr + 0x58,
			 in_le32(par->cmap_adr + 0x58) | 0x20);
		/* Set palette index & data */
		out_8(par->cmap_adr + 0xb0, regno);
		out_le32(par->cmap_adr + 0xb4, (red << 16 | green << 8 | blue));
		break;
	case cmap_radeon:
		/* Set palette index & data (could be smarter) */
		out_8(par->cmap_adr + 0xb0, regno);
		out_le32(par->cmap_adr + 0xb4, (red << 16 | green << 8 | blue));
		break;
	case cmap_gxt2000:
		out_le32(((unsigned __iomem *) par->cmap_adr) + regno,
			 (red << 16 | green << 8 | blue));
		break;
	case cmap_avivo:
		/* Write to both LUTs for now */
		writel(1, par->cmap_adr + AVIVO_DC_LUT_RW_SELECT);
		writeb(regno, par->cmap_adr + AVIVO_DC_LUT_RW_INDEX);
		writel(((red) << 22) | ((green) << 12) | ((blue) << 2),
		       par->cmap_adr + AVIVO_DC_LUT_30_COLOR);
		writel(0, par->cmap_adr + AVIVO_DC_LUT_RW_SELECT);
		writeb(regno, par->cmap_adr + AVIVO_DC_LUT_RW_INDEX);
		writel(((red) << 22) | ((green) << 12) | ((blue) << 2),
		       par->cmap_adr + AVIVO_DC_LUT_30_COLOR);
		break;
	case cmap_pdm: {
		unsigned int bpp = info->var.bits_per_pixel;
		unsigned long flags;

		regno = offb_cmap_hw_index(regno, bpp);
		spin_lock_irqsave(&par->cmap_lock, flags);
		writeb(regno, par->cmap_adr);
		udelay(1);
		writeb(red, par->cmap_data);
		writeb(green, par->cmap_data);
		writeb(blue, par->cmap_data);
		udelay(1);
		spin_unlock_irqrestore(&par->cmap_lock, flags);
		break;
	}
	case cmap_av: {
		unsigned int bpp = info->var.bits_per_pixel;
		unsigned long flags;

		spin_lock_irqsave(&par->cmap_lock, flags);
		offb_av_wait_vbl(par);
		offb_av_write_color(par, offb_cmap_hw_index(regno, bpp),
				    red, green, blue);
		spin_unlock_irqrestore(&par->cmap_lock, flags);
		break;
	}
	case cmap_hpv: {
		unsigned int bpp = info->var.bits_per_pixel;
		unsigned long flags;

		spin_lock_irqsave(&par->cmap_lock, flags);
		offb_hpv_wait_vbl(par);
		offb_hpv_write_color(par, offb_cmap_hw_index(regno, bpp),
				     red, green, blue);
		spin_unlock_irqrestore(&par->cmap_lock, flags);
		break;
	}
	}

	return 0;
}

static int offb_setcmap(struct fb_cmap *cmap, struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *)info->par;
	unsigned int bpp = info->var.bits_per_pixel;
	unsigned int i;

	if ((par->cmap_type == cmap_av || par->cmap_type == cmap_hpv) &&
	    par->cmap_adr && info->fix.visual != FB_VISUAL_TRUECOLOR) {
		unsigned int count = bpp < 8 ? 1U << bpp : 256;
		unsigned long flags;

		if (par->blanked)
			return 0;
		spin_lock_irqsave(&par->cmap_lock, flags);
		if (par->cmap_type == cmap_av)
			offb_av_wait_vbl(par);
		else
			offb_hpv_wait_vbl(par);
		for (i = 0; i < count; i++) {
			u16 r, g, b;
			u8 index = offb_cmap_hw_index(i, bpp);

			if (i >= cmap->start && i - cmap->start < cmap->len) {
				unsigned int off = i - cmap->start;

				r = cmap->red[off];
				g = cmap->green[off];
				b = cmap->blue[off];
			} else if (i >= info->cmap.start &&
				   i - info->cmap.start < info->cmap.len) {
				unsigned int off = i - info->cmap.start;

				r = info->cmap.red[off];
				g = info->cmap.green[off];
				b = info->cmap.blue[off];
			} else {
				continue;
			}
			if (par->cmap_type == cmap_av)
				offb_av_write_color(par, index, r >> 8,
						    g >> 8, b >> 8);
			else
				offb_hpv_write_color(par, index, r >> 8,
						     g >> 8, b >> 8);
		}
		spin_unlock_irqrestore(&par->cmap_lock, flags);
		return 0;
	}

	for (i = 0; i < cmap->len; i++) {
		if (offb_setcolreg(cmap->start + i, cmap->red[i],
				   cmap->green[i], cmap->blue[i],
				   cmap->transp ? cmap->transp[i] : 0xffff,
				   info))
			break;
	}
	return 0;
}

static void offb_pdm_blank(struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *)info->par;
	unsigned int bpp = info->var.bits_per_pixel;
	unsigned int count = bpp < 8 ? 1U << bpp : 256;
	unsigned long flags;
	unsigned int i;

	spin_lock_irqsave(&par->cmap_lock, flags);
	for (i = 0; i < count; i++) {
		writeb(offb_cmap_hw_index(i, bpp), par->cmap_adr);
		writeb(0, par->cmap_data);
		writeb(0, par->cmap_data);
		writeb(0, par->cmap_data);
	}
	spin_unlock_irqrestore(&par->cmap_lock, flags);
}

static void offb_hpv_blank(struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *)info->par;
	unsigned int bpp = info->var.bits_per_pixel;
	unsigned int count = bpp < 8 ? 1U << bpp : 256;
	unsigned long flags;
	unsigned int i;

	spin_lock_irqsave(&par->cmap_lock, flags);
	offb_hpv_wait_vbl(par);
	for (i = 0; i < count; i++)
		offb_hpv_write_color(par, offb_cmap_hw_index(i, bpp),
				     0, 0, 0);
	spin_unlock_irqrestore(&par->cmap_lock, flags);
}

    /*
     *  Blank the display.
     */

static int offb_blank(int blank, struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *) info->par;
	int i, j;

	if (!par->cmap_adr || info->fix.visual == FB_VISUAL_TRUECOLOR)
		return 0;

	if (!par->blanked)
		if (!blank)
			return 0;

	par->blanked = blank;

	if (blank) {
		switch (par->cmap_type) {
		case cmap_av:
			/* The A/V CLUT has no soft blanking; keep colors. */
			break;
		case cmap_pdm:
			offb_pdm_blank(info);
			break;
		case cmap_hpv:
			offb_hpv_blank(info);
			break;
		default:
			for (i = 0; i < 256; i++) {
				switch (par->cmap_type) {
				case cmap_simple:
					writeb(i, par->cmap_adr);
					for (j = 0; j < 3; j++)
						writeb(0, par->cmap_data);
					break;
				case cmap_M3A:
					/* Clear PALETTE_ACCESS_CNTL in DAC_CNTL */
					out_le32(par->cmap_adr + 0x58,
						 in_le32(par->cmap_adr + 0x58) & ~0x20);
					fallthrough;
				case cmap_r128:
					/* Set palette index & data */
					out_8(par->cmap_adr + 0xb0, i);
					out_le32(par->cmap_adr + 0xb4, 0);
					break;
				case cmap_M3B:
					/* Set PALETTE_ACCESS_CNTL in DAC_CNTL */
					out_le32(par->cmap_adr + 0x58,
						 in_le32(par->cmap_adr + 0x58) | 0x20);
					/* Set palette index & data */
					out_8(par->cmap_adr + 0xb0, i);
					out_le32(par->cmap_adr + 0xb4, 0);
					break;
				case cmap_radeon:
					out_8(par->cmap_adr + 0xb0, i);
					out_le32(par->cmap_adr + 0xb4, 0);
					break;
				case cmap_gxt2000:
					out_le32(((unsigned __iomem *) par->cmap_adr) + i,
						 0);
					break;
				case cmap_avivo:
					writel(1, par->cmap_adr + AVIVO_DC_LUT_RW_SELECT);
					writeb(i, par->cmap_adr + AVIVO_DC_LUT_RW_INDEX);
					writel(0, par->cmap_adr + AVIVO_DC_LUT_30_COLOR);
					writel(0, par->cmap_adr + AVIVO_DC_LUT_RW_SELECT);
					writeb(i, par->cmap_adr + AVIVO_DC_LUT_RW_INDEX);
					writel(0, par->cmap_adr + AVIVO_DC_LUT_30_COLOR);
					break;
				}
			}
			break;
		}
	} else {
		fb_set_cmap(&info->cmap, info);
	}
	return 0;
}

static int offb_set_par(struct fb_info *info)
{
	struct offb_par *par = (struct offb_par *) info->par;
	int ret;

	if (par->pdm_map && par->cmap_map) {
		ret = offb_pdm_set_par(info);
		if (ret)
			return ret;
	}

	/* On avivo, initialize palette control */
	if (par->cmap_type == cmap_avivo) {
		writel(0, par->cmap_adr + AVIVO_DC_LUTA_CONTROL);
		writel(0, par->cmap_adr + AVIVO_DC_LUTA_BLACK_OFFSET_BLUE);
		writel(0, par->cmap_adr + AVIVO_DC_LUTA_BLACK_OFFSET_GREEN);
		writel(0, par->cmap_adr + AVIVO_DC_LUTA_BLACK_OFFSET_RED);
		writel(0x0000ffff, par->cmap_adr + AVIVO_DC_LUTA_WHITE_OFFSET_BLUE);
		writel(0x0000ffff, par->cmap_adr + AVIVO_DC_LUTA_WHITE_OFFSET_GREEN);
		writel(0x0000ffff, par->cmap_adr + AVIVO_DC_LUTA_WHITE_OFFSET_RED);
		writel(0, par->cmap_adr + AVIVO_DC_LUTB_CONTROL);
		writel(0, par->cmap_adr + AVIVO_DC_LUTB_BLACK_OFFSET_BLUE);
		writel(0, par->cmap_adr + AVIVO_DC_LUTB_BLACK_OFFSET_GREEN);
		writel(0, par->cmap_adr + AVIVO_DC_LUTB_BLACK_OFFSET_RED);
		writel(0x0000ffff, par->cmap_adr + AVIVO_DC_LUTB_WHITE_OFFSET_BLUE);
		writel(0x0000ffff, par->cmap_adr + AVIVO_DC_LUTB_WHITE_OFFSET_GREEN);
		writel(0x0000ffff, par->cmap_adr + AVIVO_DC_LUTB_WHITE_OFFSET_RED);
		writel(1, par->cmap_adr + AVIVO_DC_LUT_RW_SELECT);
		writel(0, par->cmap_adr + AVIVO_DC_LUT_RW_MODE);
		writel(0x0000003f, par->cmap_adr + AVIVO_DC_LUT_WRITE_EN_MASK);
		writel(0, par->cmap_adr + AVIVO_DC_LUT_RW_SELECT);
		writel(0, par->cmap_adr + AVIVO_DC_LUT_RW_MODE);
		writel(0x0000003f, par->cmap_adr + AVIVO_DC_LUT_WRITE_EN_MASK);
	}
	return 0;
}

static void offb_unmap_palette(struct offb_par *par)
{
	if (par->cmap_map)
		iounmap(par->cmap_map);
	if (par->aux_map)
		iounmap(par->aux_map);
	if (par->pdm_map)
		iounmap(par->pdm_map);
	par->cmap_map = NULL;
	par->aux_map = NULL;
	par->pdm_map = NULL;
	par->cmap_adr = NULL;
	par->cmap_data = NULL;
}

static void offb_destroy(struct fb_info *info)
{
	struct offb_par *par = info->par;

	if (info->screen_base)
		iounmap(info->screen_base);
	release_mem_region(par->base, par->size);
	fb_dealloc_cmap(&info->cmap);
	offb_unmap_palette(par);
	framebuffer_release(info);
}

static const struct fb_ops offb_ops = {
	.owner		= THIS_MODULE,
	FB_DEFAULT_IOMEM_OPS,
	.fb_destroy	= offb_destroy,
	.fb_setcolreg	= offb_setcolreg,
	.fb_setcmap	= offb_setcmap,
	.fb_set_par	= offb_set_par,
	.fb_blank	= offb_blank,
};

static const struct fb_ops offb_pdm_ops = {
	.owner		= THIS_MODULE,
	FB_DEFAULT_IOMEM_OPS,
	.fb_destroy	= offb_destroy,
	.fb_check_var	= offb_pdm_check_var,
	.fb_setcolreg	= offb_setcolreg,
	.fb_setcmap	= offb_setcmap,
	.fb_set_par	= offb_set_par,
	.fb_blank	= offb_blank,
};

static void __iomem *offb_map_reg(struct device_node *np, int index,
				  unsigned long offset, unsigned long size)
{
	const __be32 *addrp;
	u64 asize, taddr;
	unsigned int flags;

	addrp = of_get_pci_address(np, index, &asize, &flags);
	if (addrp == NULL)
		addrp = of_get_address(np, index, &asize, &flags);
	if (addrp == NULL)
		return NULL;
	if ((flags & (IORESOURCE_IO | IORESOURCE_MEM)) == 0)
		return NULL;
	if ((offset + size) > asize)
		return NULL;
	taddr = of_translate_address(np, addrp);
	if (taddr == OF_BAD_ADDR)
		return NULL;
	return ioremap(taddr + offset, size);
}

static u8 offb_pdm_sense_line(struct offb_par *par, u8 drive)
{
	writeb(drive, par->pdm_map + PDM_MONITOR_ID);
	udelay(3);
	return (readb(par->pdm_map + PDM_MONITOR_ID) & 0x70) >> 4;
}

static u8 offb_pdm_monitor_modes(struct offb_par *par)
{
	u8 basesense = offb_pdm_sense_line(par, 0x07);
	unsigned int display = OFFB_DISPLAY_MULTISCAN_BAND2;
	unsigned int i;
	u8 exta, extb, extc, extsense;

	exta = (offb_pdm_sense_line(par, 0x03) << 4) & 0x30;
	extb = offb_pdm_sense_line(par, 0x05);
	extb = ((extb >> 2) << 3) | ((extb & 1) << 2);
	extc = (offb_pdm_sense_line(par, 0x06) >> 1) & 0x3;
	writeb(0x07, par->pdm_map + PDM_MONITOR_ID);
	extsense = exta | extb | extc;

	for (i = 0; i < ARRAY_SIZE(offb_pdm_monitors); i++) {
		if (offb_pdm_monitors[i].basesense == basesense &&
		    offb_pdm_monitors[i].extsense == extsense) {
			display = offb_pdm_monitors[i].display;
			break;
		}
	}
	for (i = 0; i < ARRAY_SIZE(offb_pdm_capabilities); i++) {
		if (offb_pdm_capabilities[i].display == display) {
			pr_info("offb: PDM %s (sense %u/%u)\n",
				offb_pdm_capabilities[i].name,
				basesense, extsense);
			return offb_pdm_capabilities[i].modes;
		}
	}
	pr_info("offb: PDM unknown monitor (sense %u/%u), using %s\n",
		basesense, extsense, offb_pdm_capabilities[0].name);
	return offb_pdm_capabilities[0].modes;
}

static unsigned int offb_pdm_get_hw_depth(struct offb_par *par)
{
	u8 value = readb(par->cmap_map + PDM_CLUT_CONTROL) & 0x7f;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(offb_pdm_depths); i++)
		if (offb_pdm_depths[i].control == value)
			return offb_pdm_depths[i].depth;
	return 0;
}

static int offb_pdm_find_current_screen(struct offb_par *par,
					unsigned int width, unsigned int height)
{
	u8 mode = readb(par->pdm_map + PDM_VIDEO_MODE) & 0x7f;
	const struct offb_pdm_screen *screen;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(offb_pdm_screens); i++) {
		screen = &offb_pdm_screens[i];
		if (screen->value == mode && screen->width == width &&
		    screen->height == height)
			return (int)i;
	}
	for (i = 0; i < ARRAY_SIZE(offb_pdm_screens); i++) {
		screen = &offb_pdm_screens[i];
		if ((par->pdm_screens & (1U << i)) &&
		    screen->width == width && screen->height == height)
			return (int)i;
	}
	for (i = 0; i < ARRAY_SIZE(offb_pdm_screens); i++) {
		screen = &offb_pdm_screens[i];
		if (screen->width == width && screen->height == height)
			return (int)i;
	}
	return -EINVAL;
}

static void offb_init_pdm(struct fb_info *info, struct device_node *dp,
			  unsigned int width, unsigned int height, int depth)
{
	struct offb_par *par = (struct offb_par *)info->par;
	unsigned int hw_depth;

	par->cmap_map = offb_map_reg(dp, 0, 0, 4);
	if (par->cmap_map) {
		par->cmap_adr = par->cmap_map;
		par->cmap_data = par->cmap_map + 1;
		par->cmap_type = cmap_pdm;
	}
	par->pdm_map = offb_map_reg(dp, 1, 0, 4);
	if (!par->pdm_map || !par->cmap_map)
		return;

	par->pdm_screens = offb_pdm_monitor_modes(par);
	hw_depth = offb_pdm_get_hw_depth(par);
	if (!hw_depth)
		hw_depth = depth == 15 ? 16 : depth;
	par->pdm_bpp = hw_depth;
	par->pdm_screen = offb_pdm_find_current_screen(par, width, height);
}

static void offb_init_keystone(struct offb_par *par, struct device_node *dp)
{
	/*
	 * TODO: Keystone mode/timing registers and video cmode are
	 * undocumented; leave the firmware mode alone and only enable
	 * the DAC and palette.
	 */
	par->cmap_map = offb_map_reg(dp, 0, KEYSTONE_DAC_OFFSET, 4);
	par->aux_map = offb_map_reg(dp, 0, 0, KEYSTONE_POWER_REG + 1);
	if (!par->cmap_map || !par->aux_map) {
		offb_unmap_palette(par);
		return;
	}
	writeb(1, par->aux_map + KEYSTONE_POWER_REG);
	par->cmap_adr = par->cmap_map;
	par->cmap_data = par->cmap_map + 1;
	par->cmap_type = cmap_pdm;
}

static void offb_init_palette_hacks(struct fb_info *info, struct device_node *dp,
				    unsigned long address)
{
	struct offb_par *par = (struct offb_par *) info->par;

	if (of_node_name_prefix(dp, "ATY,Rage128")) {
		par->cmap_map = offb_map_reg(dp, 2, 0, 0x1fff);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map;
			par->cmap_type = cmap_r128;
		}
	} else if (of_node_name_prefix(dp, "ATY,RageM3pA") ||
		   of_node_name_prefix(dp, "ATY,RageM3p12A")) {
		par->cmap_map = offb_map_reg(dp, 2, 0, 0x1fff);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map;
			par->cmap_type = cmap_M3A;
		}
	} else if (of_node_name_prefix(dp, "ATY,RageM3pB")) {
		par->cmap_map = offb_map_reg(dp, 2, 0, 0x1fff);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map;
			par->cmap_type = cmap_M3B;
		}
	} else if (of_node_name_prefix(dp, "ATY,Rage6")) {
		par->cmap_map = offb_map_reg(dp, 1, 0, 0x1fff);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map;
			par->cmap_type = cmap_radeon;
		}
	} else if (of_node_name_prefix(dp, "ATY,")) {
		unsigned long base = address & 0xff000000UL;

		par->cmap_map = ioremap(base + 0x7ff000, 0x1000);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map + 0xcc0;
			par->cmap_data = par->cmap_adr + 1;
			par->cmap_type = cmap_simple;
		}
	} else if (dp && of_node_name_prefix(dp, "ecsc")) {
		printk(KERN_DEBUG "offb: Installing palette hack for ECSC\n");
		par->cmap_map = offb_map_reg(dp, 0, 0x40, 0x7);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map;
			par->cmap_data = par->cmap_adr + 2;
			par->cmap_type = cmap_simple;
		}
	} else if (dp && of_node_name_eq(dp, "av")) {
		par->aux_map = offb_map_reg(dp, 1, 0, 0x400);
		par->cmap_map = offb_map_reg(dp, 2, 0x10000, 0x100);
		if (!par->aux_map || !par->cmap_map) {
			offb_unmap_palette(par);
		} else {
			par->cmap_adr = par->cmap_map;
			par->cmap_data = par->cmap_map + AV_CLUT_DATA_OFFSET;
			par->cmap_type = cmap_av;
		}
	} else if (dp && of_node_name_eq(dp, "hpv")) {
		par->aux_map = offb_map_reg(dp, 1, 0, 0x1000);
		if (par->aux_map) {
			par->cmap_adr = par->aux_map + HPV_CLUT_ADDR_REG;
			par->cmap_data = par->aux_map + HPV_CLUT_DATA_REG;
			par->cmap_type = cmap_hpv;
		}
	} else if (dp && (of_device_is_compatible(dp, "pci1014,b7") ||
			  of_device_is_compatible(dp, "pci1014,21c"))) {
		par->cmap_map = offb_map_reg(dp, 0, 0x6000, 0x1000);
		if (par->cmap_map) {
			par->cmap_adr = par->cmap_map;
			par->cmap_type = cmap_gxt2000;
		}
	} else if (of_node_name_prefix(dp, "vga,Display-")) {
		/* Look for AVIVO initialized by SLOF */
		struct device_node *pciparent __free(device_node) = of_get_parent(dp);
		const u32 *vid, *did;
		vid = of_get_property(pciparent, "vendor-id", NULL);
		did = of_get_property(pciparent, "device-id", NULL);
		/* This will match most R5xx */
		if (vid && did && *vid == 0x1002 &&
		    ((*did >= 0x7100 && *did < 0x7800) ||
		     (*did >= 0x9400))) {
			par->cmap_map = offb_map_reg(pciparent, 2, 0, 0x10000);
			if (par->cmap_map) {
				par->cmap_adr = par->cmap_map;
				par->cmap_type = cmap_avivo;
			}
		}
	} else if (dp && of_device_is_compatible(dp, "qemu,std-vga")) {
#ifdef __BIG_ENDIAN
		const __be32 io_of_addr[3] = { 0x01000000, 0x0, 0x0 };
#else
		const __be32 io_of_addr[3] = { 0x00000001, 0x0, 0x0 };
#endif
		u64 io_addr = of_translate_address(dp, io_of_addr);
		if (io_addr != OF_BAD_ADDR) {
			par->cmap_map = ioremap(io_addr + 0x3c8, 2);
			if (par->cmap_map) {
				par->cmap_adr = par->cmap_map;
				par->cmap_type = cmap_simple;
				par->cmap_data = par->cmap_adr + 1;
			}
		}
	}
	info->fix.visual = (par->cmap_type != cmap_unknown) ?
		FB_VISUAL_PSEUDOCOLOR : FB_VISUAL_STATIC_PSEUDOCOLOR;
}

static void offb_init_fb(struct platform_device *parent, const char *name,
			 int width, int height, int depth,
			 int pitch, unsigned long address,
			 int foreign_endian, struct device_node *dp)
{
	unsigned long res_size = pitch * height;
	unsigned long res_start = address;
	struct fb_fix_screeninfo *fix;
	struct fb_var_screeninfo *var;
	struct fb_info *info;
	struct offb_par *par;
	bool is_ariel2;

	is_ariel2 = dp && of_node_name_eq(dp, "ariel2");
	if (is_ariel2 && res_size < PDM_FRAMEBUF_MAX_SIZE)
		res_size = PDM_FRAMEBUF_MAX_SIZE;

	if (!request_mem_region(res_start, res_size, "offb"))
		return;

	printk(KERN_INFO
	       "Using unsupported %dx%d %s at %lx, depth=%d, pitch=%d\n",
	       width, height, name, address, depth, pitch);
	if (depth != 1 && depth != 2 && depth != 4 && depth != 8 &&
	    depth != 15 && depth != 16 && depth != 32) {
		printk(KERN_ERR "%pOF: can't use depth = %d\n", dp, depth);
		release_mem_region(res_start, res_size);
		return;
	}

	info = framebuffer_alloc(sizeof(*par), &parent->dev);
	if (!info) {
		release_mem_region(res_start, res_size);
		return;
	}
	platform_set_drvdata(parent, info);
	par = info->par;
	fix = &info->fix;
	var = &info->var;

	if (name)
		snprintf(fix->id, sizeof(fix->id), "OFfb %s", name);
	else
		snprintf(fix->id, sizeof(fix->id), "OFfb %pOFn", dp);


	var->xres = var->xres_virtual = width;
	var->yres = var->yres_virtual = height;
	fix->line_length = pitch;

	fix->smem_start = address;
	fix->smem_len = res_size;
	fix->type = FB_TYPE_PACKED_PIXELS;
	fix->type_aux = 0;

	par->cmap_type = cmap_unknown;
	par->pdm_screen = -1;
	spin_lock_init(&par->cmap_lock);
	if (is_ariel2)
		offb_init_pdm(info, dp, width, height, depth);
	else if (dp && of_node_name_eq(dp, "keystone"))
		offb_init_keystone(par, dp);

	if (depth == 8 || (depth < 8 && offb_is_nbpmac_video(dp))) {
		if (is_ariel2)
			fix->visual = (par->cmap_type != cmap_unknown) ?
				FB_VISUAL_PSEUDOCOLOR :
				FB_VISUAL_STATIC_PSEUDOCOLOR;
		else
			offb_init_palette_hacks(info, dp, address);
	} else {
		fix->visual = FB_VISUAL_TRUECOLOR;
	}
	if (depth == 1) {
		if (is_ariel2)
			fix->visual = FB_VISUAL_MONO01;
		else if (offb_is_nbpmac_video(dp))
			fix->visual = FB_VISUAL_MONO10;
	}

	var->xoffset = var->yoffset = 0;
	switch (depth) {
	case 1:
	case 2:
	case 4:
		var->bits_per_pixel = depth;
		var->red.offset = 0;
		var->red.length = depth;
		var->green.offset = 0;
		var->green.length = depth;
		var->blue.offset = 0;
		var->blue.length = depth;
		var->transp.offset = 0;
		var->transp.length = 0;
		break;
	case 8:
		var->bits_per_pixel = 8;
		var->red.offset = 0;
		var->red.length = 8;
		var->green.offset = 0;
		var->green.length = 8;
		var->blue.offset = 0;
		var->blue.length = 8;
		var->transp.offset = 0;
		var->transp.length = 0;
		break;
	case 15:		/* RGB 555 */
		var->bits_per_pixel = 16;
		var->red.offset = 10;
		var->red.length = 5;
		var->green.offset = 5;
		var->green.length = 5;
		var->blue.offset = 0;
		var->blue.length = 5;
		var->transp.offset = 0;
		var->transp.length = 0;
		break;
	case 16:		/* RGB 565 */
		var->bits_per_pixel = 16;
		var->red.offset = 11;
		var->red.length = 5;
		var->green.offset = 5;
		var->green.length = 6;
		var->blue.offset = 0;
		var->blue.length = 5;
		var->transp.offset = 0;
		var->transp.length = 0;
		break;
	case 32:		/* RGB 888 */
		var->bits_per_pixel = 32;
		var->red.offset = 16;
		var->red.length = 8;
		var->green.offset = 8;
		var->green.length = 8;
		var->blue.offset = 0;
		var->blue.length = 8;
		var->transp.offset = 24;
		var->transp.length = 8;
		break;
	}
	var->red.msb_right = var->green.msb_right = var->blue.msb_right =
	    var->transp.msb_right = 0;
	var->grayscale = 0;
	var->nonstd = 0;
	var->activate = 0;
	var->height = var->width = -1;
	var->pixclock = 10000;
	var->left_margin = var->right_margin = 16;
	var->upper_margin = var->lower_margin = 16;
	var->hsync_len = var->vsync_len = 8;
	var->sync = 0;
	var->vmode = FB_VMODE_NONINTERLACED;

	par->base = address;
	par->size = fix->smem_len;

	info->fbops = (par->pdm_map && par->cmap_map) ?
		&offb_pdm_ops : &offb_ops;
	info->screen_base = ioremap(address, fix->smem_len);
	info->pseudo_palette = par->pseudo_palette;
	info->flags = foreign_endian;

	fb_alloc_cmap(&info->cmap, depth < 8 ? 1 << depth : 256, 0);

	if (devm_aperture_acquire_for_platform_device(parent, par->base, par->size) < 0)
		goto out_err;
	if (register_framebuffer(info) < 0)
		goto out_err;

	fb_info(info, "Open Firmware frame buffer device on %pOF\n", dp);
	return;

out_err:
	fb_dealloc_cmap(&info->cmap);
	iounmap(info->screen_base);
	offb_unmap_palette(par);
	framebuffer_release(info);
	release_mem_region(res_start, res_size);
}


static void offb_init_nodriver(struct platform_device *parent, struct device_node *dp,
			       int no_real_node)
{
	unsigned int len;
	int i, width = 640, height = 480, depth = 8, pitch = 640;
	unsigned int flags, rsize, addr_prop = 0;
	unsigned long max_size = 0;
	u64 rstart, address = OF_BAD_ADDR;
	const __be32 *pp, *addrp, *up;
	u64 asize;
	int foreign_endian = 0;

#ifdef __BIG_ENDIAN
	if (of_property_read_bool(dp, "little-endian"))
		foreign_endian = FBINFO_FOREIGN_ENDIAN;
#else
	if (of_property_read_bool(dp, "big-endian"))
		foreign_endian = FBINFO_FOREIGN_ENDIAN;
#endif

	pp = of_get_property(dp, "linux,bootx-depth", &len);
	if (pp == NULL)
		pp = of_get_property(dp, "depth", &len);
	if (pp && len == sizeof(u32))
		depth = be32_to_cpup(pp);

	if (dp && of_node_name_eq(dp, "ariel2") && depth == 16)
		depth = 15;

	pp = of_get_property(dp, "linux,bootx-width", &len);
	if (pp == NULL)
		pp = of_get_property(dp, "width", &len);
	if (pp && len == sizeof(u32))
		width = be32_to_cpup(pp);

	pp = of_get_property(dp, "linux,bootx-height", &len);
	if (pp == NULL)
		pp = of_get_property(dp, "height", &len);
	if (pp && len == sizeof(u32))
		height = be32_to_cpup(pp);

	pp = of_get_property(dp, "linux,bootx-linebytes", &len);
	if (pp == NULL)
		pp = of_get_property(dp, "linebytes", &len);
	if (pp && len == sizeof(u32) && (*pp != 0xffffffffu))
		pitch = be32_to_cpup(pp);
	else
		pitch = width * ((depth + 7) / 8);

	rsize = (unsigned long)pitch * (unsigned long)height;

	/* Ok, now we try to figure out the address of the framebuffer.
	 *
	 * Unfortunately, Open Firmware doesn't provide a standard way to do
	 * so. All we can do is a dodgy heuristic that happens to work in
	 * practice. On most machines, the "address" property contains what
	 * we need, though not on Matrox cards found in IBM machines. What I've
	 * found that appears to give good results is to go through the PCI
	 * ranges and pick one that is both big enough and if possible encloses
	 * the "address" property. If none match, we pick the biggest
	 */
	up = of_get_property(dp, "linux,bootx-addr", &len);
	if (up == NULL)
		up = of_get_property(dp, "address", &len);
	if (up && len == sizeof(u32))
		addr_prop = *up;

	/* Hack for when BootX is passing us */
	if (no_real_node)
		goto skip_addr;
	if (addr_prop && offb_is_nbpmac_video(dp)) {
		address = addr_prop;
		goto skip_addr;
	}

	for (i = 0; (addrp = of_get_address(dp, i, &asize, &flags))
		     != NULL; i++) {
		int match_addrp = 0;

		if (!(flags & IORESOURCE_MEM))
			continue;
		if (asize < rsize)
			continue;
		rstart = of_translate_address(dp, addrp);
		if (rstart == OF_BAD_ADDR)
			continue;
		if (addr_prop && (rstart <= addr_prop) &&
		    ((rstart + asize) >= (addr_prop + rsize)))
			match_addrp = 1;
		if (match_addrp) {
			address = addr_prop;
			break;
		}
		if (rsize > max_size) {
			max_size = rsize;
			address = OF_BAD_ADDR;
 		}

		if (address == OF_BAD_ADDR)
			address = rstart;
	}
 skip_addr:
	if (address == OF_BAD_ADDR && addr_prop)
		address = (u64)addr_prop;
	if (address != OF_BAD_ADDR) {
#ifdef CONFIG_PCI
		const __be32 *vidp, *didp;
		u32 vid, did;
		struct pci_dev *pdev;

		vidp = of_get_property(dp, "vendor-id", NULL);
		didp = of_get_property(dp, "device-id", NULL);
		if (vidp && didp) {
			vid = be32_to_cpup(vidp);
			did = be32_to_cpup(didp);
			pdev = pci_get_device(vid, did, NULL);
			if (!pdev)
				return;

			if (pci_enable_device(pdev)) {
				pci_dev_put(pdev);
				return;
			}
		}
#endif
		/* kludge for valkyrie */
		if (of_node_name_eq(dp, "valkyrie"))
			address += 0x1000;
		offb_init_fb(parent, no_real_node ? "bootx" : NULL,
			     width, height, depth, pitch, address,
			     foreign_endian, no_real_node ? NULL : dp);
	}
}

static void offb_remove(struct platform_device *pdev)
{
	struct fb_info *info = platform_get_drvdata(pdev);

	if (info)
		unregister_framebuffer(info);
}

static int offb_probe_bootx_noscreen(struct platform_device *pdev)
{
	offb_init_nodriver(pdev, of_chosen, 1);

	return 0;
}

static struct platform_driver offb_driver_bootx_noscreen = {
	.driver = {
		.name = "bootx-noscreen",
	},
	.probe = offb_probe_bootx_noscreen,
	.remove = offb_remove,
};

static int offb_probe_display(struct platform_device *pdev)
{
	offb_init_nodriver(pdev, pdev->dev.of_node, 0);

	return 0;
}

static const struct of_device_id offb_of_match_display[] = {
	{ .compatible = "display", },
	{ },
};
MODULE_DEVICE_TABLE(of, offb_of_match_display);

static struct platform_driver offb_driver_display = {
	.driver = {
		.name = "of-display",
		.of_match_table = offb_of_match_display,
	},
	.probe = offb_probe_display,
	.remove = offb_remove,
};

static int __init offb_init(void)
{
	if (fb_get_options("offb", NULL))
		return -ENODEV;

	platform_driver_register(&offb_driver_bootx_noscreen);
	platform_driver_register(&offb_driver_display);

	return 0;
}
module_init(offb_init);

static void __exit offb_exit(void)
{
	platform_driver_unregister(&offb_driver_display);
	platform_driver_unregister(&offb_driver_bootx_noscreen);
}
module_exit(offb_exit);

MODULE_DESCRIPTION("Open Firmware frame buffer device driver");
MODULE_LICENSE("GPL");
