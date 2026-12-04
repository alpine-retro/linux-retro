// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-9800 EGC/GRCG 16-color framebuffer driver
 *
 * The EGC stores four bits per pixel in separate bit planes.  A frame is
 * 640x400 pixels, 80 bytes per line, with bit 7 of a plane byte holding
 * the leftmost pixel.  The B, R and G planes are packed together at
 * 0xa8000 and the intensity (E) plane lives at 0xe0000.  With the GRCG
 * colour-generation bit cleared (port 0x7c), the CPU can address each
 * plane directly, so this driver renders the console in software.
 *
 * Between the planes, the EGC can expand a bit pattern into a colour,
 * move bit ranges with shifts, and copy with raster operations, so the
 * console fill, scroll and glyph blits run through it; reads and writes
 * outside those operations still address the planes directly.
 *
 * Based on the Linux 2.4.7 egcfb and fbcon-egc drivers by Satoshi
 * YAMADA.
 */

#include <linux/errno.h>
#include <linux/fb.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/minmax.h>
#include <linux/module.h>
#include <linux/selection.h>
#include <linux/string.h>
#include <linux/uaccess.h>

#include <asm/io.h>

#define DRV_NAME	"egcfb"

#define EGC_RGB_PHYS	0x0a8000
#define EGC_RGB_LEN	0x18000
#define EGC_E_PHYS	0x0e0000
#define EGC_E_LEN	0x8000
#define EGC_FB_LEN	(EGC_RGB_LEN + EGC_E_LEN)

#define EGC_WIDTH	640
#define EGC_HEIGHT	400
#define EGC_LINE_LEN	80
#define EGC_BPP		4
#define EGC_NCOLORS	16

/* mode flip-flop 2: colour mode and EGC/GRCG selection */
#define EGC_MODE2	0x6a
/* GRCG colour-generation mode */
#define EGC_GRCG	0x7c
/* CRT sync control */
#define EGC_SYNC_CTRL	0x9a2

/* graphics GDC (slave) */
#define EGC_GDC_GFX_PARAM	0xa0
#define EGC_GDC_GFX_CMD		0xa2
/* text GDC (master) */
#define EGC_GDC_TXT_CMD		0x62
#define EGC_GDC_DISP_BANK	0xa4
#define EGC_GDC_DRAW_BANK	0xa6

/* 16-color palette */
#define EGC_PAL_INDEX	0xa8
#define EGC_PAL_GREEN	0xaa
#define EGC_PAL_RED	0xac
#define EGC_PAL_BLUE	0xae

#define EGC_GDC_STOP	0x0c
#define EGC_GDC_START	0x0d
#define EGC_GDC_PITCH	0x47

/* system common area */
#define EGC_SYS_RAM	0x54c
#define EGC_SYS_EGC	0x54d

/* EGC registers */
#define EGC_EGC_R0	0x4a0
#define EGC_EGC_R1	0x4a2
#define EGC_EGC_R2	0x4a4
#define EGC_EGC_R3	0x4a6
#define EGC_EGC_R4	0x4a8
#define EGC_EGC_R5	0x4aa
#define EGC_EGC_R6	0x4ac
#define EGC_EGC_R7	0x4ae
/* EGC access latch in the extended system common area */
#define EGC_EGC_ACC	0x495

/* R2 opcodes: put the pattern bits in the fg colour, keep the rest */
#define EGC_OP_PUT	0x2cac
/* R2 opcode: shifted copy from the source reads */
#define EGC_OP_BMOVE	0x29f0

struct egcfb_par {
	u8 __iomem *rgb;
	u8 __iomem *e;
	bool palette_blanked;
};

static void egcfb_set_mode(void)
{
	/*
	 * Select 16-color mode and the plain GRCG path: with the EGC bit
	 * clear and port 0x7c bit 7 clear, reads and writes hit the bit
	 * planes one-to-one.
	 */
	outb(0x07, EGC_MODE2);
	outb(0x04, EGC_MODE2);
	outb(0x06, EGC_MODE2);
	outb(0x01, EGC_MODE2);
	outb(0x00, EGC_GRCG);

	/* 80-byte pitch, banks 0, graphics displayed, text hidden */
	outb_p(EGC_GDC_PITCH, EGC_GDC_GFX_CMD);
	outb_p(EGC_LINE_LEN, EGC_GDC_GFX_PARAM);
	outb_p(0x00, EGC_GDC_DISP_BANK);
	outb_p(0x00, EGC_GDC_DRAW_BANK);
	outb_p(EGC_GDC_START, EGC_GDC_GFX_CMD);
	outb_p(EGC_GDC_STOP, EGC_GDC_TXT_CMD);
}

static void egcfb_set_palette(u8 index, u8 red, u8 green, u8 blue)
{
	outb_p(index, EGC_PAL_INDEX);
	outb_p(green, EGC_PAL_GREEN);
	outb_p(red, EGC_PAL_RED);
	outb_p(blue, EGC_PAL_BLUE);
}

static void egcfb_load_default_palette(void)
{
	int i;

	for (i = 0; i < EGC_NCOLORS; i++) {
		int c = color_table[i];

		egcfb_set_palette(i, default_red[c] >> 4,
				  default_grn[c] >> 4, default_blu[c] >> 4);
	}
}

static void egcfb_blank_palette(void)
{
	int i;

	for (i = 0; i < EGC_NCOLORS; i++)
		egcfb_set_palette(i, 0, 0, 0);
}

static inline u8 __iomem *egc_plane(struct egcfb_par *par, int plane,
				    unsigned int ofs)
{
	if (plane < 3)
		return par->rgb + plane * 0x8000 + ofs;
	return par->e + ofs;
}

/*
 * Draw a run of single-bit pixels: bits[] is a packed, MSB-first
 * bitmap starting at pixel x.
 */
static void egcfb_put_bits(struct egcfb_par *par, int x, int y, int width,
			   const u8 *bits, u8 fg, u8 bg)
{
	unsigned int row = y * EGC_LINE_LEN;
	int first = x >> 3;
	int last = (x + width - 1) >> 3;
	int p, b, i;

	for (b = first; b <= last; b++) {
		u8 mask = 0, fgmask = 0, bgmask;
		bool full;

		for (i = 0; i < 8; i++) {
			int pix = (b << 3) + i - x;
			u8 bit = 0x80 >> i;

			if (pix < 0 || pix >= width)
				continue;
			mask |= bit;
			if (bits[pix >> 3] & (0x80 >> (pix & 7)))
				fgmask |= bit;
		}
		bgmask = mask & ~fgmask;
		full = (mask == 0xff);

		for (p = 0; p < 4; p++) {
			u8 __iomem *addr = egc_plane(par, p, row + b);
			u8 val = 0;

			if ((fg >> p) & 1)
				val |= fgmask;
			if ((bg >> p) & 1)
				val |= bgmask;
			if (!full)
				val |= readb(addr) & ~mask;
			writeb(val, addr);
		}
	}
}

/*
 * The EGC is swung in around each operation and handed back afterwards,
 * as the 2.4.7 fbcon-egc driver did: GRCG colour generation on, EGC
 * opcodes active, then back to the plain direct plane access the rest
 * of this driver uses.
 */
static void egcfb_egc_begin(void)
{
	outb(0xcf, EGC_GRCG);
	outb(inb(EGC_EGC_ACC) | 0x80, EGC_EGC_ACC);
	outb(0x07, EGC_MODE2);	/* unprotect */
	outb(0x05, EGC_MODE2);	/* EGC mode */
	outb(0x06, EGC_MODE2);	/* protect */
	outw(0xfff0, EGC_EGC_R0);
	outw(0x00ff, EGC_EGC_R1);
	outw(0xffff, EGC_EGC_R4);
	outw(0x0000, EGC_EGC_R6);
	outw(0x000f, EGC_EGC_R7);
}

static void egcfb_egc_end(void)
{
	outb(0x07, EGC_MODE2);	/* unprotect */
	outb(0x04, EGC_MODE2);	/* GRCG mode */
	outb(0x06, EGC_MODE2);	/* protect */
	outb(0x00, EGC_GRCG);
	outb(inb(EGC_EGC_ACC) & 0x7f, EGC_EGC_ACC);
}

/*
 * Ask the opcodes to paint the pattern bits in a single colour: R1 bit
 * 14 selects fg-colour expansion and R3 carries the palette index.
 */
static void egcfb_egc_set_color(u8 color)
{
	outw(0x40ff, EGC_EGC_R1);
	outw(color & 0xf, EGC_EGC_R3);
}

/*
 * Pattern bit of pixel @p (0..15) in a 16-pixel word: the low byte of
 * the little-endian word is the left byte of the row, so pixel 0 is
 * bit 7 of the value and pixel 8 is bit 15.
 */
static u16 egcfb_egc_pixel_bit(u32 p)
{
	return 1u << (p < 8 ? 7 - p : 23 - p);
}

/*
 * Mask of the pixels of the 16-pixel word at byte offset @b (even)
 * that lie inside [x, x + width).
 */
static u16 egcfb_egc_cover(int x, int width, int b)
{
	u32 lo = max(x, b << 3);
	u32 hi = min(x + width, (b << 3) + 16);
	u16 mask = 0;
	u32 p;

	for (p = lo; p < hi; p++)
		mask |= egcfb_egc_pixel_bit(p - (b << 3));
	return mask;
}

static void egcfb_egc_fillrect(struct egcfb_par *par, int x, int y,
			       int width, int height, u8 color)
{
	unsigned int row = y * EGC_LINE_LEN;
	int first = (x >> 3) & ~1;
	int last = (x + width - 1) >> 3;
	int i, b;

	egcfb_egc_begin();
	outw(EGC_OP_PUT, EGC_EGC_R2);
	egcfb_egc_set_color(color);

	for (i = 0; i < height; i++) {
		u8 __iomem *p = par->rgb + row + first;

		for (b = first; b <= last; b += 2, p += 2)
			writew(egcfb_egc_cover(x, width, b),
			       (u16 __iomem *)p);
		row += EGC_LINE_LEN;
	}
	egcfb_egc_end();
}

static void egcfb_egc_copyarea(struct egcfb_par *par, int sx, int sy,
			       int dx, int dy, int width, int height)
{
	u8 __iomem *src, *dst, *save_src, *save_dst;
	int x, y, word_cnt;

	egcfb_egc_begin();
	outw(EGC_OP_BMOVE, EGC_EGC_R2);

	if (dy < sy || (dy == sy && dx < sx)) {
		src = par->rgb + sy * EGC_LINE_LEN + (sx >> 3);
		dst = par->rgb + dy * EGC_LINE_LEN + (dx >> 3);
		src = (u8 __iomem *)((unsigned long)src & ~1UL);
		dst = (u8 __iomem *)((unsigned long)dst & ~1UL);

		outw((sx & 0xf) | ((dx & 0xf) << 4), EGC_EGC_R6);
		word_cnt = ((dx & 0xf) + width + 15) >> 4;
		if ((sx & 0xf) != (dx & 0xf) &&
		    ((sx & 0xf) > (dx & 0xf) ||
		     (((sx & 0xf) + width + 15) >> 4) >
		     (((dx & 0xf) + width + 15) >> 4))) {
			word_cnt++;
			dst -= 2;
		}
		outw(width - 1, EGC_EGC_R7);

		for (y = 0; y < height; y++) {
			save_src = src;
			save_dst = dst;
			for (x = 0; x < word_cnt; x++) {
				u16 v = readw((u16 __iomem *)src);

				writew(v, (u16 __iomem *)dst);
				src += 2;
				dst += 2;
			}
			src = save_src + EGC_LINE_LEN;
			dst = save_dst + EGC_LINE_LEN;
		}
	} else {
		int sb = (16 - ((sx + width) & 0xf)) & 0xf;
		int db = (16 - ((dx + width) & 0xf)) & 0xf;

		src = par->rgb + (sy + height - 1) * EGC_LINE_LEN +
		      ((sx + width - 1) >> 3);
		dst = par->rgb + (dy + height - 1) * EGC_LINE_LEN +
		      ((dx + width - 1) >> 3);
		src = (u8 __iomem *)((unsigned long)src & ~1UL);
		dst = (u8 __iomem *)((unsigned long)dst & ~1UL);

		outw(width - 1, EGC_EGC_R7);
		outw(0x1000 | (db << 4) | sb, EGC_EGC_R6);
		word_cnt = (db + width + 15) >> 4;
		if (sb > db || (sb < db &&
		    (sb + width + 15) >> 4 > (db + width + 15) >> 4)) {
			word_cnt++;
			dst += 2;
		}

		for (y = 0; y < height; y++) {
			save_src = src;
			save_dst = dst;
			for (x = 0; x < word_cnt; x++) {
				u16 v = readw((u16 __iomem *)src);

				writew(v, (u16 __iomem *)dst);
				src -= 2;
				dst -= 2;
			}
			src = save_src - EGC_LINE_LEN;
			dst = save_dst - EGC_LINE_LEN;
		}
	}
	egcfb_egc_end();
}

static void egcfb_egc_imageblit(struct egcfb_par *par,
				const struct fb_image *image,
				int dx, int dy, int width, int height)
{
	int stride = (image->width + 7) >> 3;
	int first = (dx >> 3) & ~1;
	int last = (dx + width - 1) >> 3;
	const u8 *data = image->data;
	int pass, i, b;

	egcfb_egc_begin();
	outw(EGC_OP_PUT, EGC_EGC_R2);

	/* Opaque blit: paint the set bits in fg, then the rest in bg. */
	for (pass = 0; pass < 2; pass++) {
		egcfb_egc_set_color(pass ? image->bg_color : image->fg_color);

		for (i = 0; i < height; i++) {
			const u8 *line = data + i * stride;
			unsigned int row = (dy + i) * EGC_LINE_LEN;
			u8 __iomem *p = par->rgb + row + first;

			for (b = first; b <= last; b += 2, p += 2) {
				u16 cover = egcfb_egc_cover(dx, width, b);
				u16 bits = 0;
				int k;

				for (k = 0; k < 16; k++) {
					u16 bit = egcfb_egc_pixel_bit(k);
					int px = (b << 3) + k - dx;

					if (!(cover & bit))
						continue;
					if (line[px >> 3] & (0x80 >> (px & 7)))
						bits |= bit;
				}
				writew(pass ? cover & ~bits : bits,
				       (u16 __iomem *)p);
			}
		}
	}
	egcfb_egc_end();
}

static void egcfb_fillrect(struct fb_info *info,
			   const struct fb_fillrect *rect)
{
	struct egcfb_par *par = info->par;
	u8 ones[EGC_WIDTH / 8];
	int x = rect->dx, y = rect->dy;
	int width = rect->width, height = rect->height;
	int i;

	if (x >= EGC_WIDTH || y >= EGC_HEIGHT)
		return;
	width = min(width, EGC_WIDTH - x);
	height = min(height, EGC_HEIGHT - y);
	if (width <= 0 || height <= 0)
		return;

	if (rect->rop == ROP_COPY) {
		egcfb_egc_fillrect(par, x, y, width, height, rect->color);
		return;
	}

	memset(ones, 0xff, sizeof(ones));
	for (i = 0; i < height; i++)
		egcfb_put_bits(par, x, y + i, width, ones,
			       rect->color & 0xf, rect->color & 0xf);
}

static void egcfb_copyarea(struct fb_info *info,
			   const struct fb_copyarea *area)
{
	struct egcfb_par *par = info->par;
	int sx = area->sx, sy = area->sy;
	int dx = area->dx, dy = area->dy;
	int width = area->width, height = area->height;

	if (sx >= EGC_WIDTH || sy >= EGC_HEIGHT ||
	    dx >= EGC_WIDTH || dy >= EGC_HEIGHT)
		return;
	width = min(width, EGC_WIDTH - sx);
	width = min(width, EGC_WIDTH - dx);
	height = min(height, EGC_HEIGHT - sy);
	height = min(height, EGC_HEIGHT - dy);
	if (width <= 0 || height <= 0)
		return;
	if (sx == dx && sy == dy)
		return;

	egcfb_egc_copyarea(par, sx, sy, dx, dy, width, height);
}

static void egcfb_imageblit(struct fb_info *info,
			    const struct fb_image *image)
{
	struct egcfb_par *par = info->par;
	int x = image->dx, y = image->dy;
	int width = image->width, height = image->height;

	if (image->depth != 1)
		return;
	if (x >= EGC_WIDTH || y >= EGC_HEIGHT)
		return;
	width = min(width, EGC_WIDTH - x);
	height = min(height, EGC_HEIGHT - y);
	if (width <= 0 || height <= 0)
		return;

	egcfb_egc_imageblit(par, image, x, y, width, height);
}

static int egcfb_check_var(struct fb_var_screeninfo *var,
			   struct fb_info *info)
{
	if (var->xres != EGC_WIDTH || var->xres_virtual != EGC_WIDTH)
		return -EINVAL;
	if (var->yres != EGC_HEIGHT || var->yres_virtual != EGC_HEIGHT)
		return -EINVAL;
	if (var->bits_per_pixel != EGC_BPP)
		return -EINVAL;
	if (var->xoffset || var->yoffset)
		return -EINVAL;
	return 0;
}

static int egcfb_set_par(struct fb_info *info)
{
	egcfb_set_mode();
	return 0;
}

static int egcfb_setcolreg(unsigned regno, unsigned red, unsigned green,
			   unsigned blue, unsigned transp,
			   struct fb_info *info)
{
	if (regno >= EGC_NCOLORS)
		return -EINVAL;

	egcfb_set_palette(regno, red >> 12, green >> 12, blue >> 12);
	return 0;
}

static int egcfb_blank(int blank, struct fb_info *info)
{
	struct egcfb_par *par = info->par;

	switch (blank) {
	case FB_BLANK_UNBLANK:
		outb(0x00, EGC_SYNC_CTRL);
		if (par->palette_blanked) {
			fb_set_cmap(&info->cmap, info);
			par->palette_blanked = false;
		}
		break;
	case FB_BLANK_NORMAL:
		egcfb_blank_palette();
		par->palette_blanked = true;
		break;
	case FB_BLANK_VSYNC_SUSPEND:
		outb(0x80, EGC_SYNC_CTRL);
		break;
	case FB_BLANK_HSYNC_SUSPEND:
		outb(0x40, EGC_SYNC_CTRL);
		break;
	case FB_BLANK_POWERDOWN:
		outb(0xc0, EGC_SYNC_CTRL);
		break;
	}
	return 0;
}

static int egcfb_pan_display(struct fb_var_screeninfo *var,
			     struct fb_info *info)
{
	if (var->xoffset || var->yoffset)
		return -EINVAL;
	return 0;
}

static const void __iomem *egc_logical_map(struct egcfb_par *par,
					   unsigned long off)
{
	if (off < EGC_RGB_LEN)
		return par->rgb + off;
	return par->e + (off - EGC_RGB_LEN);
}

static ssize_t egcfb_read(struct fb_info *info, char __user *buf,
			  size_t count, loff_t *ppos)
{
	struct egcfb_par *par = info->par;
	unsigned long p = *ppos;
	size_t done = 0;
	u8 tmp[256];

	if (p >= EGC_FB_LEN)
		return 0;
	count = min(count, (size_t)(EGC_FB_LEN - p));

	while (count) {
		const void __iomem *src = egc_logical_map(par, p);
		size_t n = min(count, sizeof(tmp));

		if (p < EGC_RGB_LEN)
			n = min(n, (size_t)(EGC_RGB_LEN - p));
		memcpy_fromio(tmp, src, n);
		if (copy_to_user(buf, tmp, n))
			return done ? done : -EFAULT;
		p += n;
		buf += n;
		count -= n;
		done += n;
	}

	*ppos = p;
	return done;
}

static ssize_t egcfb_write(struct fb_info *info, const char __user *buf,
			   size_t count, loff_t *ppos)
{
	struct egcfb_par *par = info->par;
	unsigned long p = *ppos;
	size_t done = 0;
	u8 tmp[256];

	if (p >= EGC_FB_LEN)
		return 0;
	count = min(count, (size_t)(EGC_FB_LEN - p));

	while (count) {
		void __iomem *dst = (void __iomem *)egc_logical_map(par, p);
		size_t n = min(count, sizeof(tmp));

		if (p < EGC_RGB_LEN)
			n = min(n, (size_t)(EGC_RGB_LEN - p));
		if (copy_from_user(tmp, buf, n))
			return done ? done : -EFAULT;
		memcpy_toio(dst, tmp, n);
		p += n;
		buf += n;
		count -= n;
		done += n;
	}

	*ppos = p;
	return done;
}

static int egcfb_mmap(struct fb_info *info, struct vm_area_struct *vma)
{
	unsigned long start = vma->vm_start;
	unsigned long size = vma->vm_end - vma->vm_start;
	unsigned long off = vma->vm_pgoff << PAGE_SHIFT;
	unsigned long n;

	if (off >= EGC_FB_LEN || size > EGC_FB_LEN - off)
		return -EINVAL;

	vma->vm_page_prot = vm_get_page_prot(vma->vm_flags);
	vma->vm_page_prot = pgprot_framebuffer(vma->vm_page_prot,
					       vma->vm_start, vma->vm_end,
					       EGC_RGB_PHYS);

	if (off < EGC_RGB_LEN) {
		n = min(size, (unsigned long)(EGC_RGB_LEN - off));
		if (remap_pfn_range(vma, start,
				    (EGC_RGB_PHYS + off) >> PAGE_SHIFT, n,
				    vma->vm_page_prot))
			return -EAGAIN;
		start += n;
		size -= n;
		off += n;
	}

	if (size) {
		if (remap_pfn_range(vma, start,
				    (EGC_E_PHYS + off - EGC_RGB_LEN) >> PAGE_SHIFT,
				    size, vma->vm_page_prot))
			return -EAGAIN;
	}

	return 0;
}

static const struct fb_ops egcfb_ops = {
	.owner		= THIS_MODULE,
	.fb_read	= egcfb_read,
	.fb_write	= egcfb_write,
	.fb_check_var	= egcfb_check_var,
	.fb_set_par	= egcfb_set_par,
	.fb_setcolreg	= egcfb_setcolreg,
	.fb_blank	= egcfb_blank,
	.fb_pan_display	= egcfb_pan_display,
	.fb_fillrect	= egcfb_fillrect,
	.fb_copyarea	= egcfb_copyarea,
	.fb_imageblit	= egcfb_imageblit,
	.fb_mmap	= egcfb_mmap,
};

static struct fb_info *egcfb_info;

static int __init egcfb_init(void)
{
	struct fb_var_screeninfo *var;
	struct egcfb_par *par;
	struct fb_info *info;
	u8 ram, egc;
	int ret;

	ram = readb((void __iomem *)(__ISA_IO_base + EGC_SYS_RAM));
	egc = readb((void __iomem *)(__ISA_IO_base + EGC_SYS_EGC));
	if (!(ram & 0x02)) {
		pr_info(DRV_NAME ": no GRCG, not a supported display\n");
		return -ENODEV;
	}
	if (!(ram & 0x04)) {
		pr_info(DRV_NAME ": display not in 16-color mode\n");
		return -ENODEV;
	}
	if (!(egc & 0x40)) {
		pr_info(DRV_NAME ": no EGC, not a supported display\n");
		return -ENODEV;
	}

	info = framebuffer_alloc(sizeof(*par), NULL);
	if (!info)
		return -ENOMEM;
	par = info->par;

	par->rgb = ioremap(EGC_RGB_PHYS, EGC_RGB_LEN);
	par->e = ioremap(EGC_E_PHYS, EGC_E_LEN);
	if (!par->rgb || !par->e) {
		ret = -ENOMEM;
		goto err_unmap;
	}

	strscpy(info->fix.id, DRV_NAME, sizeof(info->fix.id));
	info->fix.smem_start = EGC_RGB_PHYS;
	info->fix.smem_len = EGC_FB_LEN;
	info->fix.type = FB_TYPE_VGA_PLANES;
	info->fix.visual = FB_VISUAL_PSEUDOCOLOR;
	info->fix.xpanstep = 8;
	info->fix.ypanstep = 1;
	info->fix.ywrapstep = 0;
	info->fix.line_length = EGC_LINE_LEN;
	info->fix.accel = FB_ACCEL_NONE;

	var = &info->var;
	var->xres = EGC_WIDTH;
	var->yres = EGC_HEIGHT;
	var->xres_virtual = EGC_WIDTH;
	var->yres_virtual = EGC_HEIGHT;
	var->xoffset = 0;
	var->yoffset = 0;
	var->bits_per_pixel = EGC_BPP;
	var->grayscale = 0;
	var->red.length = 4;
	var->green.length = 4;
	var->blue.length = 4;
	var->transp.length = 0;
	var->red.offset = 0;
	var->green.offset = 0;
	var->blue.offset = 0;
	var->transp.offset = 0;
	var->nonstd = 0;
	var->activate = FB_ACTIVATE_NOW;
	var->height = -1;
	var->width = -1;
	var->accel_flags = 0;
	var->pixclock = 39708;
	var->left_margin = 32;
	var->right_margin = 32;
	var->upper_margin = 37;
	var->lower_margin = 2;
	var->hsync_len = 96;
	var->vsync_len = 2;
	var->sync = 0;
	var->vmode = FB_VMODE_NONINTERLACED;

	info->screen_base = (char __iomem *)par->rgb;
	info->screen_size = EGC_FB_LEN;
	info->fbops = &egcfb_ops;

	egcfb_set_mode();
	egcfb_load_default_palette();

	ret = fb_alloc_cmap(&info->cmap, EGC_NCOLORS, 0);
	if (ret)
		goto err_restore;

	ret = register_framebuffer(info);
	if (ret) {
		fb_dealloc_cmap(&info->cmap);
		goto err_restore;
	}

	egcfb_info = info;
	pr_info(DRV_NAME ": fb%d: %dx%d %dbpp EGC framebuffer\n",
		info->node, EGC_WIDTH, EGC_HEIGHT, EGC_BPP);
	return 0;

err_restore:
	/* give the text console its display back */
	outb_p(EGC_GDC_STOP, EGC_GDC_GFX_CMD);
	outb_p(EGC_GDC_START, EGC_GDC_TXT_CMD);
err_unmap:
	if (par->rgb)
		iounmap(par->rgb);
	if (par->e)
		iounmap(par->e);
	framebuffer_release(info);
	return ret;
}

static void __exit egcfb_exit(void)
{
	struct fb_info *info = egcfb_info;
	struct egcfb_par *par;

	if (!info)
		return;

	par = info->par;
	unregister_framebuffer(info);
	outb_p(EGC_GDC_STOP, EGC_GDC_GFX_CMD);
	outb_p(EGC_GDC_START, EGC_GDC_TXT_CMD);
	fb_dealloc_cmap(&info->cmap);
	iounmap(par->rgb);
	iounmap(par->e);
	framebuffer_release(info);
	egcfb_info = NULL;
}

module_init(egcfb_init);
module_exit(egcfb_exit);

MODULE_DESCRIPTION("NEC PC-9800 EGC/GRCG 16-color framebuffer");
MODULE_AUTHOR("Satoshi YAMADA");
MODULE_LICENSE("GPL");
