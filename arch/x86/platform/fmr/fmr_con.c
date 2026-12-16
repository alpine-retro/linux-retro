// SPDX-License-Identifier: GPL-2.0-only
/*
 * Fujitsu FMR text plane console.
 *
 * The FMR has a character/attribute plane pair instead of a memory mapped
 * VGA text buffer: 0xf8000 holds two bytes per cell (character code low,
 * code high with bit 7 marking a kanji cell) and 0xfa000 holds the two
 * attribute bytes.  Both planes appear at those addresses only while bit 5
 * of the machine control register at 0x20 is clear; with it set the same
 * window shows main RAM, which is how the boot loader gets at the memory
 * above 0xf8000.  The low nibble of the first attribute byte selects one of
 * the 16 palette entries, bit 3 of the second one reverses the cell, bit 4
 * blinks and bit 6 blanks it.
 *
 * The cursor position comes from the HD46505 CRT controller at 0x500 (register
 * select) and 0x502 (data): registers 14/15 hold the cursor address in cells
 * and registers 12/13 the start address.
 *
 * The glyphs come from the machine's character generator ROM and are indexed
 * by the character code the driver writes, so the driver never sees font data:
 * ASCII, JIS X 0201 katakana and the console's own line drawing characters are
 * all just byte values.  Kanji cells would be pairs and are not supported yet,
 * which is why every cell is written with a zero high byte.
 *
 * Register and layout numbers come from the cscp-linux fmr70 machine
 * (src/vm/fmr50/memory.cpp:update_bank and draw_text, src/vm/hd46505.cpp)
 * and have not been checked against FMR hardware documentation.
 */

#include <linux/console.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/vt_buffer.h>
#include <linux/vt_kern.h>

#include <asm/fmr.h>

#define FMR_COLUMNS		80
#define FMR_ROWS		25
#define FMR_CELLS		(FMR_COLUMNS * FMR_ROWS)

/* HD46505 CRT controller registers, ports in <asm/fmr.h> */
#define FMR_CRTC_MAX_SCAN	9
#define FMR_CRTC_CURSOR_START	10
#define FMR_CRTC_CURSOR_END	11
#define FMR_CRTC_ROWS		6
#define FMR_CRTC_START_HI	12
#define FMR_CRTC_START_LO	13
#define FMR_CRTC_CURSOR_HI	14
#define FMR_CRTC_CURSOR_LO	15

/*
 * 30 scan lines per character row: the plane is rendered as 750 lines with
 * the 24 dot glyphs sitting in lines 3..26 of each row, so the cursor has to
 * stay inside that band to be visible at all.
 */
#define FMR_SCAN_LINES		29
#define FMR_CURSOR_TOP		0x10
#define FMR_CURSOR_BOTTOM	0x12

/*
 * Screen cell attribute, as returned by con_build_attr() and stored in the
 * high byte of the vt's 16 bit cell:
 *
 *	bits 0-3	FMR palette entry (bit 3 is the intensity bit)
 *	bit 4		blink
 *	bit 5		reverse video
 *
 * Everything the hardware needs is derivable from that one byte, which is what
 * con_invert_region() relies on when it flips the reverse bit.
 */
#define FMR_ATTR_COLOR		0x0f
#define FMR_ATTR_BLINK		0x10
#define FMR_ATTR_REVERSE	0x20
#define FMR_CELL_REVERSE	(FMR_ATTR_REVERSE << 8)

/* Attribute plane bytes: bit 3 reverses, bit 4 blinks, bit 6 blanks. */
#define FMR_HW_REVERSE		0x08
#define FMR_HW_BLINK		0x10

#define FMR_ATTR_DEFAULT	0x07

static void __iomem *fmr_chars;
static void __iomem *fmr_attrs;
static struct vc_data *fmr_foreground;

static void fmr_crtc_write(u8 reg, u8 value)
{
	outb(reg, FMR_CRTC_SELECT);
	outb(value, FMR_CRTC_DATA);
}

static void fmr_crtc_cursor(unsigned int cell)
{
	fmr_crtc_write(FMR_CRTC_CURSOR_HI, (cell >> 8) & 0xff);
	fmr_crtc_write(FMR_CRTC_CURSOR_LO, cell & 0xff);
}

/*
 * The palette nibble is ordered blue, red, green from bit 0 up (the emulator
 * builds RGB from bits 1, 2, 0), while the console nibble is the usual
 * blue, green, red, so red and green have to be swapped.
 */
static u8 fmr_palette(u8 color)
{
	return (color & 0x01) | ((color & 0x04) >> 1) | ((color & 0x02) << 1) |
	       (color & 0x08);
}

static void fmr_cell_write(unsigned int cell, u16 ca)
{
	u8 attr = ca >> 8;
	u8 attrh = 0;

	if (attr & FMR_ATTR_BLINK)
		attrh |= FMR_HW_BLINK;
	if (attr & FMR_ATTR_REVERSE)
		attrh |= FMR_HW_REVERSE;

	writeb(ca & 0xff, fmr_chars + cell * 2);
	writeb(0x00, fmr_chars + cell * 2 + 1);
	writeb(attr & FMR_ATTR_COLOR, fmr_attrs + cell * 2);
	writeb(attrh, fmr_attrs + cell * 2 + 1);
}

/* Read one 16 bit cell back out of the planes, attribute included. */
static u16 fmr_cell_read(unsigned int cell)
{
	u8 attrh = readb(fmr_attrs + cell * 2 + 1);
	u8 attr = readb(fmr_attrs + cell * 2) & FMR_ATTR_COLOR;

	if (attrh & FMR_HW_BLINK)
		attr |= FMR_ATTR_BLINK;
	if (attrh & FMR_HW_REVERSE)
		attr |= FMR_ATTR_REVERSE;

	return (attr << 8) | readb(fmr_chars + cell * 2);
}

static const char *fmrcon_startup(void)
{
	unsigned int cell;

	fmr_chars = ioremap(FMR_TEXT_PLANE, FMR_PLANE_SIZE);
	fmr_attrs = ioremap(FMR_ATTR_PLANE, FMR_PLANE_SIZE);
	if (!fmr_chars || !fmr_attrs)
		return NULL;

	/*
	 * Show the text planes instead of the RAM window over them.  Bits 4-5
	 * of the same register hold the address mask; 0x10 keeps the 32-bit
	 * mask the boot loader selected and only drops the RAM window.
	 */
	outb(FMR_CTRL_ADDR32, FMR_PORT_CTRL);

	/* Display geometry and start address; timing is left as it was. */
	fmr_crtc_write(FMR_CRTC_ROWS, FMR_ROWS);
	fmr_crtc_write(FMR_CRTC_MAX_SCAN, FMR_SCAN_LINES);
	fmr_crtc_write(FMR_CRTC_START_HI, 0);
	fmr_crtc_write(FMR_CRTC_START_LO, 0);

	for (cell = 0; cell < FMR_CELLS; cell++)
		fmr_cell_write(cell, (FMR_ATTR_DEFAULT << 8) | ' ');

	fmr_crtc_cursor(0);

	return "FMR-TEXT";
}

static void fmrcon_init(struct vc_data *vc, bool init)
{
	vc->vc_can_do_color = true;
	vc->vc_complement_mask = FMR_CELL_REVERSE;
	vc->vc_display_fg = &fmr_foreground;

	/*
	 * The FMR font is JIS X 0201; con_set_default_unimap() builds the
	 * matching Unicode map on this platform.  console_map_init() has
	 * usually run before the first bind, but consoles allocated later
	 * need it here, as fbcon does for its VCs.
	 */
	if (!*vc->uni_pagedict_loc)
		con_set_default_unimap(vc);

	if (init) {
		vc->vc_cols = FMR_COLUMNS;
		vc->vc_rows = FMR_ROWS;
	} else {
		vc_resize(vc, FMR_COLUMNS, FMR_ROWS);
	}

	if (!fmr_foreground)
		fmr_foreground = vc;
}

static void fmrcon_deinit(struct vc_data *vc)
{
	if (fmr_foreground == vc)
		fmr_foreground = NULL;
}

static void fmrcon_putc(struct vc_data *vc, u16 ca, unsigned int y,
			unsigned int x)
{
	fmr_cell_write(y * FMR_COLUMNS + x, ca);
}

static void fmrcon_putcs(struct vc_data *vc, const u16 *s, unsigned int count,
			 unsigned int ypos, unsigned int xpos)
{
	unsigned int cell = ypos * FMR_COLUMNS + xpos;
	unsigned int i;

	for (i = 0; i < count; i++)
		fmr_cell_write(cell + i, s[i]);
}

static void fmrcon_clear(struct vc_data *vc, unsigned int y, unsigned int x,
			 unsigned int count)
{
	unsigned int cell = y * FMR_COLUMNS + x;
	u16 blank = vc->vc_video_erase_char;

	while (count--)
		fmr_cell_write(cell++, blank);
}

static bool fmrcon_scroll(struct vc_data *vc, unsigned int top,
			  unsigned int bottom, enum con_scroll dir,
			  unsigned int lines)
{
	unsigned int base, cells, cell;

	if (!lines || top >= bottom)
		return false;
	if (lines > bottom - top)
		lines = bottom - top;

	base = top * FMR_COLUMNS;
	cells = (bottom - top - lines) * FMR_COLUMNS;

	if (dir == SM_UP) {
		for (cell = 0; cell < cells; cell++)
			fmr_cell_write(base + cell,
				       fmr_cell_read(base + cell +
						     lines * FMR_COLUMNS));
		fmrcon_clear(vc, bottom - lines, 0, lines * FMR_COLUMNS);
	} else {
		/* Backwards, so an overlapping copy stays correct. */
		for (cell = cells; cell-- > 0; )
			fmr_cell_write(base + lines * FMR_COLUMNS + cell,
				       fmr_cell_read(base + cell));
		fmrcon_clear(vc, top, 0, lines * FMR_COLUMNS);
	}

	/*
	 * The vt keeps a shadow of the screen and scrolls it itself when a
	 * driver returns false.  Returning true would need con_scrolldelta()
	 * and con_set_origin() to keep the two in step, which is not worth it
	 * for 4000 bytes per plane.
	 */
	return false;
}

static void fmrcon_cursor(struct vc_data *vc, bool enable)
{
	/*
	 * A cursor start raster greater than the end raster draws nothing, so
	 * hiding the cursor needs no help from the CRT controller's blanking
	 * or skew bits.  The emulator never renders a cursor on the FMR-60,
	 * -70 and -80 (the cursor block in its draw_text() is commented out),
	 * so the shape chosen here can only be checked on real hardware.
	 */
	fmr_crtc_write(FMR_CRTC_CURSOR_START, FMR_CURSOR_TOP);
	fmr_crtc_write(FMR_CRTC_CURSOR_END,
		       enable ? FMR_CURSOR_BOTTOM : FMR_CURSOR_TOP - 1);
	if (!enable)
		return;

	fmr_crtc_cursor(vc->state.y * FMR_COLUMNS + vc->state.x);
}

static bool fmrcon_switch(struct vc_data *vc)
{
	fmr_foreground = vc;

	return true;
}

static bool fmrcon_blank(struct vc_data *vc, enum vesa_blank_mode blank,
			 bool mode_switch)
{
	/*
	 * The attribute plane has no blanking bit that does what the name
	 * suggests - bit 6 inverts the glyph instead of hiding it - so
	 * clearing the screen is the only way to blank it.
	 */
	if (blank != VESA_NO_BLANKING) {
		fmr_crtc_write(FMR_CRTC_CURSOR_END, FMR_CURSOR_TOP - 1);
		fmrcon_clear(vc, 0, 0, FMR_CELLS);
	}

	return true;
}

static u8 fmrcon_build_attr(struct vc_data *vc, u8 color,
			    enum vc_intensity intensity, bool blink,
			    bool underline, bool reverse, bool italic)
{
	u8 foreground = color & 0x0f;
	u8 background = color >> 4;
	u8 attr;

	/*
	 * The plane stores one colour per cell on a black background and has
	 * no background attribute, so light-on-dark is all it can do.  A
	 * coloured background with black text is represented exactly by
	 * selecting that colour and reversing the cell.
	 */
	if (!(foreground & 0x07) && (background & 0x07)) {
		foreground = background;
		reverse = !reverse;
	}

	attr = fmr_palette(foreground);
	if (intensity == VCI_BOLD)
		attr |= 0x08;
	else if (intensity == VCI_HALF_BRIGHT)
		attr &= ~0x08;

	if (blink)
		attr |= FMR_ATTR_BLINK;
	if (reverse)
		attr |= FMR_ATTR_REVERSE;

	/* Underline and italic have no bit in the FMR cell format. */
	return attr;
}

static void fmrcon_invert_region(struct vc_data *vc, u16 *p, int count)
{
	while (count--) {
		scr_writew(scr_readw(p) ^ vc->vc_complement_mask, p);
		p++;
	}
}

static const struct consw fmr_con = {
	.owner			= THIS_MODULE,
	.con_startup		= fmrcon_startup,
	.con_init		= fmrcon_init,
	.con_deinit		= fmrcon_deinit,
	.con_clear		= fmrcon_clear,
	.con_putc		= fmrcon_putc,
	.con_putcs		= fmrcon_putcs,
	.con_cursor		= fmrcon_cursor,
	.con_scroll		= fmrcon_scroll,
	.con_switch		= fmrcon_switch,
	.con_blank		= fmrcon_blank,
	.con_build_attr		= fmrcon_build_attr,
	.con_invert_region	= fmrcon_invert_region,
};

static int __init fmr_console_init(void)
{
	/*
	 * This runs before the VT's own console_initcall(): arch/x86/ is part
	 * of core-y and drivers/tty/vt is part of drivers-y, which is linked
	 * after it.  Claiming conswitchp here is therefore enough for the VT's
	 * con_init() to bind this driver to every virtual console, and the
	 * console it registers replays the boot log, which is why this driver
	 * registers no printk console of its own.
	 */
	conswitchp = &fmr_con;

	return 0;
}
console_initcall(fmr_console_init);
