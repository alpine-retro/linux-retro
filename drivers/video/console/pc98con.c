// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-9800 GDC text console.
 *
 * Copyright (C) 2026 Awe Morris
 *
 * The character/attribute plane layout and visible attribute value come from
 * the last official Linux PC-9800 boot console.  The consw implementation is
 * newly written for the Linux 7.1 console API.
 */

#include <linux/console.h>
#include <linux/delay.h>
#ifdef CONFIG_CONSOLE_KANJI
#include <linux/townskanji.h>
#endif
#include <linux/cjk_font.h>
#include <linux/init.h>
#include <linux/kd.h>
#include <linux/module.h>
#include <linux/pc98_cgrom.h>
#include <linux/pc98_gaiji.h>
#include <linux/selection.h>
#include <linux/types.h>
#include <linux/vt_buffer.h>
#include <linux/vt_kern.h>

#include <asm/io.h>
#include <asm/vga.h>

#define PC98_TEXT_PHYS		0x000a0000
#define PC98_TEXT_MAP_SIZE	0x00004000
#define PC98_ATTR_OFFSET	0x00002000
#define PC98_COLUMNS		80
#define PC98_LINES		25
#define PC98_NORMAL_ATTR	0x00e1
#define PC98_GDC_STATUS		0x0060
#define PC98_GDC_PARAMETER	0x0060
#define PC98_GDC_COMMAND	0x0062
#define PC98_GDC_FIFO_FULL	0x02
#define PC98_GDC_CSRW		0x49
#define PC98_GDC_CSRFORM		0x4b
#define PC98_GDC_TIMEOUT	100000
#define PC98_IO_WAIT		0x005f
#define PC98_CURSOR_RASTER	0x0f
#define PC98_CURSOR_START	0x00
#define PC98_CURSOR_END		0x7b

static u16 *pc98_chars;
static u16 *pc98_attrs;
static struct vc_data *pc98_foreground;

static bool pc98_gdc_write(u16 port, u8 value)
{
	int timeout;

	for (timeout = PC98_GDC_TIMEOUT; timeout > 0; timeout--)
		if (!(inb(PC98_GDC_STATUS) & PC98_GDC_FIFO_FULL))
			break;
	if (!timeout)
		return false;

	outb(value, port);
	/* Port 0x5f provides the fixed GDC recovery delay used on PC-98. */
	outb(0, PC98_IO_WAIT);
	outb(0, PC98_IO_WAIT);
	return true;
}

static inline u16 *pc98_char_at(unsigned int x, unsigned int y)
{
	return pc98_chars + y * PC98_COLUMNS + x;
}

static inline u16 *pc98_attr_at(unsigned int x, unsigned int y)
{
	return pc98_attrs + y * PC98_COLUMNS + x;
}

static const char *pc98con_startup(void)
{
	pc98_chars = (u16 *)VGA_MAP_MEM(PC98_TEXT_PHYS, PC98_TEXT_MAP_SIZE);
	pc98_attrs = pc98_chars + PC98_ATTR_OFFSET / sizeof(*pc98_attrs);

	return "PC-98-TEXT";
}

static void pc98con_init(struct vc_data *vc, bool init)
{
	vc->vc_can_do_color = true;
	vc->vc_complement_mask = 0x0400;
	vc->vc_display_fg = &pc98_foreground;

#ifdef CONFIG_CONSOLE_KANJI
	/*
	 * The GDC renders JIS kanji in hardware: a double-width glyph is
	 * simply two adjacent character cells holding the JIS byte pair,
	 * which is exactly the encoding the vt layer stores in the screen
	 * buffer when vc_kanji_flag is set.  With the kanji code set to
	 * "off" the vt stores Unicode text instead and the encoder uses
	 * the CG-ROM directly or the dynamic gaiji cache.
	 */
	vc->vc_kanji_flag = 0x8000;
#endif

	/*
	 * The PC-9800 font is JIS X 0201; con_set_default_unimap() builds
	 * the matching Unicode map on this platform.  console_map_init()
	 * has usually run before the first bind, but consoles allocated
	 * later need it here, as fbcon does for its VCs.
	 */
	if (!*vc->uni_pagedict_loc)
		con_set_default_unimap(vc);

	if (init) {
		vc->vc_cols = PC98_COLUMNS;
		vc->vc_rows = PC98_LINES;
	} else {
		vc_resize(vc, PC98_COLUMNS, PC98_LINES);
	}

	if (!pc98_foreground)
		pc98_foreground = vc;
}

static void pc98con_deinit(struct vc_data *vc)
{
	if (pc98_foreground == vc)
		pc98_foreground = NULL;
}

/*
 * Bit 15 of a screen cell can be the kanji-pair marker, so the vt
 * attribute byte cannot carry hardware bit 7 (green).  con_build_attr
 * uses bit 4 for green instead and the encoder expands it here; the
 * hardware vertical-line bit 4 is never used.
 */
static u8 pc98con_hw_attr(u16 cell)
{
	u8 attr = (cell >> 8) & 0x7f;

	if (attr & 0x10)
		attr = (attr & ~0x10) | 0x80;
	return attr;
}

static void pc98con_write_cell(unsigned int idx, u16 word, u8 attr)
{
	scr_writew(word, pc98_chars + idx);
	scr_writew(attr, pc98_attrs + idx);
}

#if IS_ENABLED(CONFIG_PC98_GAJI)

/* Halfwidth katakana is the only ANK the Unicode marker path needs. */
static int pc98con_ank_code(u32 uc)
{
	if (uc >= 0xff61 && uc <= 0xff9f)
		return 0xa1 + (uc - 0xff61);
	return -1;
}

static void pc98con_emit_wide(struct vc_data *vc, unsigned int idx, u32 uc,
			      u8 attr)
{
	u16 jis, word;

	if (!cjk_jis0208_lookup(uc, &jis) && !pc98_cgrom_is_gaiji_jis(jis)) {
		word = pc98_cgrom_kanji_code(jis);
		pc98con_write_cell(idx, word, attr);
		/* The GDC ignores the second cell of a kanji pair. */
		pc98con_write_cell(idx + 1, word | 0x80, attr);
		return;
	}

	/*
	 * Not in the CG-ROM: use a CG-RAM user character slot.  The GDC
	 * renders the two halves from consecutive cells carrying the
	 * same gaiji code.  Until the upload worker has run the cell
	 * shows the replacement glyph.
	 */
	word = pc98_gaiji_resolve(uc);
	if (!word)
		word = ' ';
	pc98con_write_cell(idx, word, attr);
	pc98con_write_cell(idx + 1, word, attr);
}

static void pc98con_emit_marker(struct vc_data *vc, unsigned int idx, u16 cell)
{
	u16 *plane = (u16 *)vc->vc_origin;
	u16 next;
	u32 uc = screen_glyph_unicode(vc, idx);
	u8 attr = pc98con_hw_attr(cell);
	bool wide;
	int code;

	/* A wide character is a 0xff/0xfe pair carrying the same scalar. */
	next = idx % PC98_COLUMNS + 1 < PC98_COLUMNS ?
	       scr_readw(plane + idx + 1) : 0;
	wide = !(next & 0x8000) && (next & 0xff) == 0xfe &&
	       screen_glyph_unicode(vc, idx + 1) == uc;

	if (wide)
		pc98con_emit_wide(vc, idx, uc, attr);
	else {
		code = pc98con_ank_code(uc);
		pc98con_write_cell(idx, code < 0 ? ' ' : code, attr);
	}
}

/* The vt may repaint the right half of a wide character on its own. */
static void pc98con_emit_marker_right(struct vc_data *vc, unsigned int idx,
				      u16 cell)
{
	u16 *plane = (u16 *)vc->vc_origin;
	u16 prev = idx ? scr_readw(plane + idx - 1) : 0;

	if (!(prev & 0x8000) && (prev & 0xff) == 0xff &&
	    screen_glyph_unicode(vc, idx - 1) == screen_glyph_unicode(vc, idx)) {
		pc98con_emit_marker(vc, idx - 1, prev);
		return;
	}
	pc98con_write_cell(idx, ' ', pc98con_hw_attr(cell));
}

#else /* !CONFIG_PC98_GAJI */

static void pc98con_emit_marker(struct vc_data *vc, unsigned int idx, u16 cell)
{
	pc98con_write_cell(idx, ' ', pc98con_hw_attr(cell));
}

static void pc98con_emit_marker_right(struct vc_data *vc, unsigned int idx,
				      u16 cell)
{
	pc98con_write_cell(idx, ' ', pc98con_hw_attr(cell));
}

#endif /* CONFIG_PC98_GAJI */

/*
 * A pair stored by the vt kanji mode: the first half carries the JIS
 * first byte, the second half the second byte with bit 7 set.  A
 * double-width character at the right margin may wrap, so the partner
 * is simply the neighbouring cell in the screen buffer.
 */
static void pc98con_emit_jis(struct vc_data *vc, unsigned int idx, u16 cell)
{
	u16 *plane = (u16 *)vc->vc_origin;
	unsigned int limit = vc->vc_screenbuf_size / 2;
	bool have_second;
	u16 first, second, word;

	if (cell & 0x80) {
		/* Right half repainted on its own: redo the whole pair. */
		if (!idx)
			goto blank;
		first = scr_readw(plane + idx - 1);
		if (!(first & 0x8000) || (first & 0x80))
			goto blank;
		idx--;
		second = cell;
		have_second = true;
	} else {
		first = cell;
		second = 0;
		have_second = idx + 1 < limit;
		if (have_second) {
			second = scr_readw(plane + idx + 1);
			have_second = (second & 0x8000) && (second & 0x80);
		}
		if (!have_second)
			second = 0x21;	/* lone half: blank second byte */
	}

	word = pc98_cgrom_kanji_code(((first & 0x7f) << 8) | (second & 0x7f));
	pc98con_write_cell(idx, word, pc98con_hw_attr(first));
	if (have_second)
		pc98con_write_cell(idx + 1, word | 0x80, pc98con_hw_attr(first));
	return;
blank:
	pc98con_write_cell(idx, ' ', pc98con_hw_attr(cell));
}

static void pc98con_emit_cell(struct vc_data *vc, unsigned int idx, u16 cell)
{
	u8 lo = cell & 0xff;

	if (cell & 0x8000) {
		pc98con_emit_jis(vc, idx, cell);
		return;
	}
	if (lo == 0xfe) {
		pc98con_emit_marker_right(vc, idx, cell);
		return;
	}
	if (lo == 0xff) {
		pc98con_emit_marker(vc, idx, cell);
		return;
	}
	pc98con_write_cell(idx, lo, pc98con_hw_attr(cell));
}

static void pc98con_putc(struct vc_data *vc, u16 cell,
			 unsigned int y, unsigned int x)
{
	pc98con_emit_cell(vc, y * PC98_COLUMNS + x, cell);
}

static void pc98con_putcs(struct vc_data *vc, const u16 *source,
			  unsigned int count, unsigned int y,
			  unsigned int x)
{
	unsigned int idx = y * PC98_COLUMNS + x;
	unsigned int i;

	for (i = 0; i < count; i++)
		pc98con_emit_cell(vc, idx + i, scr_readw(source + i));
}

static void pc98con_clear(struct vc_data *vc, unsigned int y,
			  unsigned int x, unsigned int count)
{
	u16 *chars = pc98_char_at(x, y);
	u16 *attrs = pc98_attr_at(x, y);

	while (count--) {
		scr_writew(' ', chars++);
		scr_writew(PC98_NORMAL_ATTR, attrs++);
	}
}

static bool pc98con_scroll(struct vc_data *vc, unsigned int top,
			   unsigned int bottom, enum con_scroll direction,
			   unsigned int lines)
{
	unsigned int cells;

	if (!lines || top >= bottom)
		return false;
	if (lines > bottom - top)
		lines = bottom - top;

	cells = (bottom - top - lines) * PC98_COLUMNS;
	if (direction == SM_UP) {
		scr_memmovew(pc98_char_at(0, top), pc98_char_at(0, top + lines),
			     cells * sizeof(u16));
		scr_memmovew(pc98_attr_at(0, top), pc98_attr_at(0, top + lines),
			     cells * sizeof(u16));
		pc98con_clear(vc, bottom - lines, 0, lines * PC98_COLUMNS);
	} else {
		scr_memmovew(pc98_char_at(0, top + lines), pc98_char_at(0, top),
			     cells * sizeof(u16));
		scr_memmovew(pc98_attr_at(0, top + lines), pc98_attr_at(0, top),
			     cells * sizeof(u16));
		pc98con_clear(vc, top, 0, lines * PC98_COLUMNS);
	}

	return false;
}

static void pc98con_cursor(struct vc_data *vc, bool enable)
{
	unsigned int address;

	/*
	 * The loader is allowed to leave the firmware cursor disabled.  Program
	 * CSRFORM explicitly so that taking over the console always restores a
	 * visible 16-raster blinking cursor.  Clearing bit 7 hides it when the VT
	 * core asks us to undraw the cursor.
	 */
	if (!pc98_gdc_write(PC98_GDC_COMMAND, PC98_GDC_CSRFORM) ||
	    !pc98_gdc_write(PC98_GDC_PARAMETER,
			      PC98_CURSOR_RASTER | (enable ? 0x80 : 0)) ||
	    !pc98_gdc_write(PC98_GDC_PARAMETER, PC98_CURSOR_START) ||
	    !pc98_gdc_write(PC98_GDC_PARAMETER, PC98_CURSOR_END) ||
	    !enable)
		return;

	address = vc->state.y * PC98_COLUMNS + vc->state.x;
	if (!pc98_gdc_write(PC98_GDC_COMMAND, PC98_GDC_CSRW) ||
	    !pc98_gdc_write(PC98_GDC_PARAMETER, address & 0xff))
		return;
	pc98_gdc_write(PC98_GDC_PARAMETER, (address >> 8) & 0xff);
}

static bool pc98con_switch(struct vc_data *vc)
{
	pc98_foreground = vc;
	return true;
}

static bool pc98con_blank(struct vc_data *vc, enum vesa_blank_mode blank,
			  bool mode_switch)
{
	if (blank)
		pc98con_clear(vc, 0, 0, PC98_COLUMNS * PC98_LINES);
	return true;
}

static u8 pc98con_build_attr(struct vc_data *vc, u8 color,
			     enum vc_intensity intensity, bool blink,
			     bool underline, bool reverse, bool italic)
{
	u8 foreground = color & 0x07;
	u8 background = (color >> 4) & 0x07;
	u8 rgb = foreground;
	u8 attr = 0x01;

	/*
	 * PC-98 has one RGB colour plus reverse video, rather than independent
	 * VGA foreground/background nibbles.  A coloured background with black
	 * text is represented exactly by selecting that colour and reversing.
	 *
	 * Green goes to bit 4: bit 7 of the attribute byte would collide
	 * with the kanji-pair marker in bit 15 of a screen cell.
	 */
	if (!foreground && background) {
		rgb = background;
		reverse = !reverse;
	}
	if (rgb & 0x01)
		attr |= 0x20;
	if (rgb & 0x02)
		attr |= 0x10;
	if (rgb & 0x04)
		attr |= 0x40;
	if (blink)
		attr |= 0x02;
	if (reverse)
		attr |= 0x04;
	if (underline)
		attr |= 0x08;
	if (!(attr & 0x70) && !reverse)
		attr |= 0x70;

	return attr;
}

static void pc98con_invert_region(struct vc_data *vc, u16 *p, int count)
{
	while (count--) {
		scr_writew(scr_readw(p) ^ vc->vc_complement_mask, p);
		p++;
	}
}

static const struct consw pc98_con = {
	.owner = THIS_MODULE,
	.con_startup = pc98con_startup,
	.con_init = pc98con_init,
	.con_deinit = pc98con_deinit,
	.con_clear = pc98con_clear,
	.con_putc = pc98con_putc,
	.con_putcs = pc98con_putcs,
	.con_cursor = pc98con_cursor,
	.con_scroll = pc98con_scroll,
	.con_switch = pc98con_switch,
	.con_blank = pc98con_blank,
	.con_build_attr = pc98con_build_attr,
	.con_invert_region = pc98con_invert_region,
};

#ifdef CONFIG_CONSOLE_KANJI
/*
 * The vt ioctl layer unconditionally references this for CONSOLE_KANJI.
 * On FM-TOWNS it manages the software-rendered user font; on PC-9800 the
 * GDC renders kanji from the fixed CG ROM and there is no user font
 * interface in this driver, so there is nothing to get or set.
 */
int set_get_kanji_font(struct kanji_font_map __user *arg, int set)
{
	return -ENOSYS;
}
#endif

void __init pc98con_register_screen(void)
{
	conswitchp = &pc98_con;
}

static int __init pc98_console_init(void)
{
	int error;

	if (conswitchp == &pc98_con)
		return 0;

	console_lock();
	error = do_take_over_console(&pc98_con, 0, MAX_NR_CONSOLES - 1, 1);
	console_unlock();

	return error;
}
console_initcall(pc98_console_init);

MODULE_DESCRIPTION("NEC PC-9800 GDC text console");
MODULE_LICENSE("GPL");
