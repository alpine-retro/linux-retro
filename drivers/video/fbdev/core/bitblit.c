/*
 *  linux/drivers/video/console/bitblit.c -- BitBlitting Operation
 *
 *  Originally from the 'accel_*' routines in drivers/video/console/fbcon.c
 *
 *      Copyright (C) 2004 Antonino Daplas <adaplas @pol.net>
 *
 *  This file is subject to the terms and conditions of the GNU General Public
 *  License.  See the file COPYING in the main directory of this archive for
 *  more details.
 */

#include <linux/module.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/fb.h>
#include <linux/vt_kern.h>
#include <linux/console.h>
#include <linux/selection.h>
#include <linux/font.h>
#include <linux/cjk_font.h>
#include <linux/printk.h>
#include <asm/types.h>
#include "fbcon.h"
#include "fbcon_rotate.h"

/*
 * Accelerated handlers.
 */
static void update_attr(u8 *dst, u8 *src, int attribute,
			       struct vc_data *vc)
{
	int i, offset = (vc->vc_font.height < 10) ? 1 : 2;
	int width = DIV_ROUND_UP(vc->vc_font.width, 8);
	unsigned int cellsize = vc->vc_font.height * width;
	u8 c;

	offset = cellsize - (offset * width);
	for (i = 0; i < cellsize; i++) {
		c = src[i];
		if (attribute & FBCON_ATTRIBUTE_UNDERLINE && i >= offset)
			c = 0xff;
		if (attribute & FBCON_ATTRIBUTE_BOLD)
			c |= c >> 1;
		if (attribute & FBCON_ATTRIBUTE_REVERSE)
			c = ~c;
		dst[i] = c;
	}
}

static u32 fbcon_unicode_at(struct vc_data *vc, const u16 *s)
{
	unsigned long p = (unsigned long)s;

	if (p < vc->vc_origin || p >= vc->vc_scr_end)
		return 0;

	return screen_glyph_unicode(vc, (p - vc->vc_origin) >> 1);
}

/*
 * Is the neighbouring cell the other marker half of the same wide
 * character?  Both halves must sit in the same row: with autowrap off a
 * wide character squeezed into the last column spills its right half
 * into the first cell of the next row, which is not a pair.
 */
static bool fbcon_wide_neighbor(struct vc_data *vc, const u16 *s, int dir,
				u16 charmask, u16 marker, u32 uc)
{
	unsigned long rel = (unsigned long)s - vc->vc_origin;
	unsigned long nrel;
	const u16 *n = s + dir;

	if (dir > 0) {
		if (rel + 4 > vc->vc_screenbuf_size)
			return false;
		nrel = rel + 2;
	} else {
		if (rel < 2)
			return false;
		nrel = rel - 2;
	}

	if (nrel / vc->vc_size_row != rel / vc->vc_size_row)
		return false;

	return (scr_readw(n) & charmask) == marker &&
	       fbcon_unicode_at(vc, n) == uc;
}

/*
 * Resolve a marker cell through the CJK provider chain, which reads
 * the machine's font ROM (or a font module) at runtime.  The provider
 * returns the whole bitmap at the requested size; a 2x-wide glyph is
 * split into halves on the fly and the half is rotated on demand.
 * Returns buf on success and NULL when no provider has a glyph, in
 * which case the caller falls back to a RAM font.
 */
static u8 *fbcon_provider_bits(struct vc_data *vc, u32 uc, bool wide,
			       bool right, struct fbcon_par *par, u8 *buf)
{
	struct cjk_glyph_request req = {
		.unicode = uc,
		.width = vc->vc_font.width,
		.height = vc->vc_font.height,
	};
	struct cjk_glyph g;
	u8 glyph[CJK_GLYPH_BUF_BYTES];
	unsigned int fw = vc->vc_font.width, fh = vc->vc_font.height;
	unsigned int hb = DIV_ROUND_UP(fw, 8);
	int i;

	if (wide)
		req.width *= 2;

	if (cjk_font_read_glyph(&req, &g, buf, CJK_GLYPH_BUF_BYTES))
		return NULL;
	if (g.width != req.width || g.height != req.height ||
	    g.pitch < hb * (wide ? 2 : 1))
		return NULL;

	for (i = 0; i < fh; i++)
		memcpy(glyph + i * hb,
		       g.data + i * g.pitch + (right ? hb : 0), hb);

	if (par && par->rotate) {
		switch (par->rotate) {
		case FB_ROTATE_CW:
			rotate_cw(glyph, buf, fw, fh);
			return buf;
		case FB_ROTATE_UD:
			rotate_ud(glyph, buf, fw, fh);
			return buf;
		case FB_ROTATE_CCW:
			rotate_ccw(glyph, buf, fw, fh);
			return buf;
		default:
			break;
		}
	}

	memcpy(buf, glyph, hb * fh);
	return buf;
}

/*
 * Map a cell to its glyph bitmap.  When the VT cannot map a codepoint to
 * the console font it stores a marker cell: 0xff/0xfe for the two halves
 * of a wide character, a single 0xff for a narrow one.  The Unicode
 * codepoint lives in the mirror, not in the screen buffer.
 *
 * The VT only produces a marker for a scalar above 0xff, so a 0xff/0xfe
 * cell whose mirror value is at most 0xff is an ordinary font index (a
 * 256- or 512-glyph font may use those positions) and is rendered from
 * the font.  Marker cells are not real font indices: the bitmap comes
 * from the CJK provider chain, and if no provider supplies the glyph the
 * renderer draws a blank cell.
 */
u8 *font_bits(struct vc_data *vc, const u16 *s, u32 cellsize, u16 charmask,
	      struct fbcon_par *par, u8 *buf)
{
	u8 *src, *base;
	u32 uc;
	bool wide, right = false;
	u16 c = scr_readw(s) & charmask;

	/* Clamp to the current font size (6.12.117 stable fix). */
	if (c >= vc->vc_font.charcount)
		c = 0;

	if (par && par->rotate && par->fontbuffer)
		base = par->fontbuffer;
	else
		base = vc->vc_font.data;

	src = base + c * cellsize;
	if (c != 0xff && c != 0xfe)
		return src;

	uc = fbcon_unicode_at(vc, s);
	if (!uc || uc <= 0xff)
		return src;

	/* A wide provider bitmap takes two halves of cellsize bytes. */
	if (2 * cellsize > CJK_GLYPH_BUF_BYTES)
		return src;

	if (c == 0xff) {
		wide = fbcon_wide_neighbor(vc, s, 1, charmask, 0xfe, uc);
	} else {
		wide = true;
		right = fbcon_wide_neighbor(vc, s, -1, charmask, 0xff, uc);
		/* A right half without its left half has nothing to draw. */
		if (!right)
			goto blank;
	}

	if (!oops_in_progress) {
		u8 *pb = fbcon_provider_bits(vc, uc, wide, right, par, buf);

		if (pb)
			return pb;
	}

blank:
	memset(buf, 0, cellsize);
	return buf;
}

static void bit_bmove(struct vc_data *vc, struct fb_info *info, int sy,
		      int sx, int dy, int dx, int height, int width)
{
	struct fb_copyarea area;

	area.sx = sx * vc->vc_font.width;
	area.sy = sy * vc->vc_font.height;
	area.dx = dx * vc->vc_font.width;
	area.dy = dy * vc->vc_font.height;
	area.height = height * vc->vc_font.height;
	area.width = width * vc->vc_font.width;

	info->fbops->fb_copyarea(info, &area);
}

static void bit_clear(struct vc_data *vc, struct fb_info *info, int sy,
		      int sx, int height, int width, int fg, int bg)
{
	struct fb_fillrect region;

	region.color = bg;
	region.dx = sx * vc->vc_font.width;
	region.dy = sy * vc->vc_font.height;
	region.width = width * vc->vc_font.width;
	region.height = height * vc->vc_font.height;
	region.rop = ROP_COPY;

	info->fbops->fb_fillrect(info, &region);
}

static inline void bit_putcs_aligned(struct vc_data *vc, struct fb_info *info,
				     const u16 *s, u32 attr, u32 cnt,
				     u32 d_pitch, u32 s_pitch, u32 cellsize,
				     struct fb_image *image, u8 *buf, u8 *dst)
{
	u16 charmask = vc->vc_hi_font_mask ? 0x1ff : 0xff;
	u32 idx = vc->vc_font.width >> 3;
	u8 glyphbuf[CJK_GLYPH_BUF_BYTES];
	u8 *src;

	while (cnt--) {
		src = font_bits(vc, s++, cellsize, charmask, NULL, glyphbuf);

		if (attr) {
			update_attr(buf, src, attr, vc);
			src = buf;
		}

		if (likely(idx == 1))
			__fb_pad_aligned_buffer(dst, d_pitch, src, idx,
						image->height);
		else
			fb_pad_aligned_buffer(dst, d_pitch, src, idx,
					      image->height);

		dst += s_pitch;
	}

	info->fbops->fb_imageblit(info, image);
}

static inline void bit_putcs_unaligned(struct vc_data *vc,
				       struct fb_info *info, const u16 *s,
				       u32 attr, u32 cnt, u32 d_pitch,
				       u32 s_pitch, u32 cellsize,
				       struct fb_image *image, u8 *buf,
				       u8 *dst)
{
	u16 charmask = vc->vc_hi_font_mask ? 0x1ff : 0xff;
	u32 shift_low = 0, mod = vc->vc_font.width % 8;
	u32 shift_high = 8;
	u32 idx = vc->vc_font.width >> 3;
	u8 glyphbuf[CJK_GLYPH_BUF_BYTES];
	u8 *src;

	while (cnt--) {
		src = font_bits(vc, s++, cellsize, charmask, NULL, glyphbuf);

		if (attr) {
			update_attr(buf, src, attr, vc);
			src = buf;
		}

		fb_pad_unaligned_buffer(dst, d_pitch, src, idx,
					image->height, shift_high,
					shift_low, mod);
		shift_low += mod;
		dst += (shift_low >= 8) ? s_pitch : s_pitch - 1;
		shift_low &= 7;
		shift_high = 8 - shift_low;
	}

	info->fbops->fb_imageblit(info, image);

}

static void bit_putcs(struct vc_data *vc, struct fb_info *info,
		      const unsigned short *s, int count, int yy, int xx,
		      int fg, int bg)
{
	struct fbcon_par *par = info->fbcon_par;
	struct fb_image image;
	u32 vyres = GETVYRES(par->p, info);
	u32 width = DIV_ROUND_UP(vc->vc_font.width, 8);
	u32 cellsize = width * vc->vc_font.height;
	u32 maxcnt = info->pixmap.size/cellsize;
	u32 scan_align = info->pixmap.scan_align - 1;
	u32 buf_align = info->pixmap.buf_align - 1;
	u32 mod = vc->vc_font.width % 8, cnt, pitch, size;
	u32 attribute = get_attribute(info, scr_readw(s));
	u8 *dst, *buf = NULL;

	image.fg_color = fg;
	image.bg_color = bg;
	image.dx = xx * vc->vc_font.width;
	image.dy = yy * vc->vc_font.height;
	image.height = vc->vc_font.height;
	image.depth = 1;

	if (image.dy >= vyres)
		return;

	image.height = min(image.height, vyres - image.dy);

	if (attribute) {
		buf = kmalloc(cellsize, GFP_ATOMIC);
		if (!buf)
			return;
	}

	while (count) {
		if (count > maxcnt)
			cnt = maxcnt;
		else
			cnt = count;

		image.width = vc->vc_font.width * cnt;

		if (image.dx >= info->var.xres)
			break;

		if (image.dx + image.width > info->var.xres) {
			image.width = info->var.xres - image.dx;
			cnt = image.width / vc->vc_font.width;
			if (cnt == 0)
				break;
			image.width = cnt * vc->vc_font.width;
		}

		pitch = DIV_ROUND_UP(image.width, 8) + scan_align;
		pitch &= ~scan_align;
		size = pitch * image.height + buf_align;
		size &= ~buf_align;
		dst = fb_get_buffer_offset(info, &info->pixmap, size);
		image.data = dst;

		if (!mod)
			bit_putcs_aligned(vc, info, s, attribute, cnt, pitch,
					  width, cellsize, &image, buf, dst);
		else
			bit_putcs_unaligned(vc, info, s, attribute, cnt,
					    pitch, width, cellsize, &image,
					    buf, dst);

		image.dx += cnt * vc->vc_font.width;
		count -= cnt;
		s += cnt;
	}

	/* buf is always NULL except when in monochrome mode, so in this case
	   it's a gain to check buf against NULL even though kfree() handles
	   NULL pointers just fine */
	if (unlikely(buf))
		kfree(buf);

}

static void bit_clear_margins(struct vc_data *vc, struct fb_info *info,
			      int color, int bottom_only)
{
	unsigned int cw = vc->vc_font.width;
	unsigned int ch = vc->vc_font.height;
	unsigned int rw = info->var.xres - (vc->vc_cols*cw);
	unsigned int bh = info->var.yres - (vc->vc_rows*ch);
	unsigned int rs = info->var.xres - rw;
	unsigned int bs = info->var.yres - bh;
	struct fb_fillrect region;

	region.color = color;
	region.rop = ROP_COPY;

	if ((int) rw > 0 && !bottom_only) {
		region.dx = info->var.xoffset + rs;
		region.dy = 0;
		region.width = rw;
		region.height = info->var.yres_virtual;
		info->fbops->fb_fillrect(info, &region);
	}

	if ((int) bh > 0) {
		region.dx = info->var.xoffset;
		region.dy = info->var.yoffset + bs;
		region.width = rs;
		region.height = bh;
		info->fbops->fb_fillrect(info, &region);
	}
}

static void bit_cursor(struct vc_data *vc, struct fb_info *info, bool enable,
		       int fg, int bg)
{
	struct fb_cursor cursor;
	struct fbcon_par *par = info->fbcon_par;
	unsigned short charmask = vc->vc_hi_font_mask ? 0x1ff : 0xff;
	int w = DIV_ROUND_UP(vc->vc_font.width, 8), c;
	int y = real_y(par->p, vc->state.y);
	int attribute, use_sw = vc->vc_cursor_type & CUR_SW;
	int err = 1;
	char *src;

	cursor.set = 0;

	if (!vc->vc_font.data)
		return;

	c = scr_readw((u16 *) vc->vc_pos);
	attribute = get_attribute(info, c);
	src = (char *)font_bits(vc, (u16 *) vc->vc_pos,
				w * vc->vc_font.height, charmask, par,
				par->cursor_glyph);

	if (par->cursor_state.image.data != src ||
	    (c & charmask) == 0xff || (c & charmask) == 0xfe ||
	    par->cursor_reset) {
	    par->cursor_state.image.data = src;
	    cursor.set |= FB_CUR_SETIMAGE;
	}

	if (attribute) {
		u8 *dst;

		dst = kmalloc_array(w, vc->vc_font.height, GFP_ATOMIC);
		if (!dst)
			return;
		kfree(par->cursor_data);
		par->cursor_data = dst;
		update_attr(dst, src, attribute, vc);
		src = dst;
	}

	if (par->cursor_state.image.fg_color != fg ||
	    par->cursor_state.image.bg_color != bg ||
	    par->cursor_reset) {
		par->cursor_state.image.fg_color = fg;
		par->cursor_state.image.bg_color = bg;
		cursor.set |= FB_CUR_SETCMAP;
	}

	if ((par->cursor_state.image.dx != (vc->vc_font.width * vc->state.x)) ||
	    (par->cursor_state.image.dy != (vc->vc_font.height * y)) ||
	    par->cursor_reset) {
		par->cursor_state.image.dx = vc->vc_font.width * vc->state.x;
		par->cursor_state.image.dy = vc->vc_font.height * y;
		cursor.set |= FB_CUR_SETPOS;
	}

	if (par->cursor_state.image.height != vc->vc_font.height ||
	    par->cursor_state.image.width != vc->vc_font.width ||
	    par->cursor_reset) {
		par->cursor_state.image.height = vc->vc_font.height;
		par->cursor_state.image.width = vc->vc_font.width;
		cursor.set |= FB_CUR_SETSIZE;
	}

	if (par->cursor_state.hot.x || par->cursor_state.hot.y ||
	    par->cursor_reset) {
		par->cursor_state.hot.x = cursor.hot.y = 0;
		cursor.set |= FB_CUR_SETHOT;
	}

	if (cursor.set & FB_CUR_SETSIZE ||
	    vc->vc_cursor_type != par->p->cursor_shape ||
	    par->cursor_state.mask == NULL ||
	    par->cursor_reset) {
		char *mask = kmalloc_array(w, vc->vc_font.height, GFP_ATOMIC);
		int cur_height, size, i = 0;
		u8 msk = 0xff;

		if (!mask)
			return;

		kfree(par->cursor_state.mask);
		par->cursor_state.mask = mask;

		par->p->cursor_shape = vc->vc_cursor_type;
		cursor.set |= FB_CUR_SETSHAPE;

		switch (CUR_SIZE(par->p->cursor_shape)) {
		case CUR_NONE:
			cur_height = 0;
			break;
		case CUR_UNDERLINE:
			cur_height = (vc->vc_font.height < 10) ? 1 : 2;
			break;
		case CUR_LOWER_THIRD:
			cur_height = vc->vc_font.height/3;
			break;
		case CUR_LOWER_HALF:
			cur_height = vc->vc_font.height >> 1;
			break;
		case CUR_TWO_THIRDS:
			cur_height = (vc->vc_font.height << 1)/3;
			break;
		case CUR_BLOCK:
		default:
			cur_height = vc->vc_font.height;
			break;
		}
		size = (vc->vc_font.height - cur_height) * w;
		while (size--)
			mask[i++] = ~msk;
		size = cur_height * w;
		while (size--)
			mask[i++] = msk;
	}

	par->cursor_state.enable = enable && !use_sw;

	cursor.image.data = src;
	cursor.image.fg_color = par->cursor_state.image.fg_color;
	cursor.image.bg_color = par->cursor_state.image.bg_color;
	cursor.image.dx = par->cursor_state.image.dx;
	cursor.image.dy = par->cursor_state.image.dy;
	cursor.image.height = par->cursor_state.image.height;
	cursor.image.width = par->cursor_state.image.width;
	cursor.hot.x = par->cursor_state.hot.x;
	cursor.hot.y = par->cursor_state.hot.y;
	cursor.mask = par->cursor_state.mask;
	cursor.enable = par->cursor_state.enable;
	cursor.image.depth = 1;
	cursor.rop = ROP_XOR;

	if (info->fbops->fb_cursor)
		err = info->fbops->fb_cursor(info, &cursor);

	if (err)
		soft_cursor(info, &cursor);

	par->cursor_reset = 0;
}

static int bit_update_start(struct fb_info *info)
{
	struct fbcon_par *par = info->fbcon_par;
	int err;

	err = fb_pan_display(info, &par->var);
	par->var.xoffset = info->var.xoffset;
	par->var.yoffset = info->var.yoffset;
	par->var.vmode = info->var.vmode;
	return err;
}

void fbcon_set_bitops(struct fbcon_par *par)
{
	par->bmove = bit_bmove;
	par->clear = bit_clear;
	par->putcs = bit_putcs;
	par->clear_margins = bit_clear_margins;
	par->cursor = bit_cursor;
	par->update_start = bit_update_start;
	par->rotate_font = NULL;

	if (par->rotate)
		fbcon_set_rotate(par);
}
