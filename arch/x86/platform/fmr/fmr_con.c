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
 * and registers 12/13 the start address, so scrolling can be done by moving
 * the start address instead of the cell data.
 *
 * This is a printk console, not a VT: it draws what printk hands it and
 * nothing else.  A consw driver on top of the same planes, with the ANK and
 * kanji fonts and a keyboard, is a separate piece of work.
 *
 * Register and layout numbers come from the cscp-linux fmr70 machine
 * (src/vm/fmr50/memory.cpp:update_bank and draw_text, src/vm/hd46505.cpp)
 * and have not been checked against FMR hardware documentation.
 */

#include <linux/console.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/spinlock.h>

#include <asm/fmr.h>

#define FMR_COLUMNS		80
#define FMR_ROWS		25
#define FMR_CELLS		(FMR_COLUMNS * FMR_ROWS)
#define FMR_TEXT_BYTES		(FMR_CELLS * 2)

/* HD46505 CRT controller registers, ports in <asm/fmr.h> */
#define FMR_CRTC_MAX_SCAN	9
#define FMR_CRTC_ROWS		6
#define FMR_CRTC_START_HI	12
#define FMR_CRTC_START_LO	13
#define FMR_CRTC_CURSOR_HI	14
#define FMR_CRTC_CURSOR_LO	15

/*
 * 30 scan lines per character row: the plane is rendered as 750 lines with
 * the 24 dot kanji glyphs sitting in lines 3..26 of each row.
 */
#define FMR_SCAN_LINES		29

#define FMR_ATTR_WHITE		0x07
#define FMR_ATTR_BLANK		0x00

static void __iomem *fmr_chars;
static void __iomem *fmr_attrs;
static unsigned int fmr_row, fmr_col;
static DEFINE_SPINLOCK(fmr_console_lock);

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

static void fmr_cell_write(unsigned int cell, u8 ch, u8 attr_low)
{
	writeb(ch, fmr_chars + cell * 2);
	writeb(0x00, fmr_chars + cell * 2 + 1);
	writeb(attr_low, fmr_attrs + cell * 2);
	writeb(FMR_ATTR_BLANK, fmr_attrs + cell * 2 + 1);
}

static void fmr_clear_row(unsigned int row)
{
	unsigned int x;

	for (x = 0; x < FMR_COLUMNS; x++)
		fmr_cell_write(row * FMR_COLUMNS + x, ' ', FMR_ATTR_WHITE);
}

/*
 * Move the planes up by one row.  A plain forward copy is correct here
 * because the destination is below the source, and it avoids pulling a
 * memmove() implementation into an early console.
 */
static void fmr_scroll(void)
{
	unsigned int cell;

	for (cell = 0; cell < (FMR_ROWS - 1) * FMR_COLUMNS; cell++) {
		writeb(readb(fmr_chars + (cell + FMR_COLUMNS) * 2),
		       fmr_chars + cell * 2);
		writeb(readb(fmr_chars + (cell + FMR_COLUMNS) * 2 + 1),
		       fmr_chars + cell * 2 + 1);
		writeb(readb(fmr_attrs + (cell + FMR_COLUMNS) * 2),
		       fmr_attrs + cell * 2);
		writeb(readb(fmr_attrs + (cell + FMR_COLUMNS) * 2 + 1),
		       fmr_attrs + cell * 2 + 1);
	}
	fmr_clear_row(FMR_ROWS - 1);
}

static void fmr_newline(void)
{
	fmr_col = 0;
	if (++fmr_row >= FMR_ROWS) {
		fmr_row = FMR_ROWS - 1;
		fmr_scroll();
	}
}

static void fmr_putc(u8 ch)
{
	switch (ch) {
	case '\n':
		fmr_newline();
		break;
	case '\r':
		fmr_col = 0;
		break;
	case '\t':
		do {
			fmr_cell_write(fmr_row * FMR_COLUMNS + fmr_col, ' ',
				       FMR_ATTR_WHITE);
			if (++fmr_col >= FMR_COLUMNS)
				fmr_newline();
		} while (fmr_col & 7);
		break;
	case '\b':
		if (fmr_col) {
			fmr_col--;
			fmr_cell_write(fmr_row * FMR_COLUMNS + fmr_col, ' ',
				       FMR_ATTR_WHITE);
		}
		break;
	default:
		fmr_cell_write(fmr_row * FMR_COLUMNS + fmr_col, ch,
			       FMR_ATTR_WHITE);
		if (++fmr_col >= FMR_COLUMNS)
			fmr_newline();
		break;
	}
}

static void fmr_console_write(struct console *con, const char *s,
			      unsigned int count)
{
	unsigned long flags;
	unsigned int i;

	spin_lock_irqsave(&fmr_console_lock, flags);
	for (i = 0; i < count; i++)
		fmr_putc(s[i]);
	fmr_crtc_cursor(fmr_row * FMR_COLUMNS + fmr_col);
	spin_unlock_irqrestore(&fmr_console_lock, flags);
}

static struct tty_driver *fmr_console_device(struct console *con, int *index)
{
	*index = 0;

	/* No tty behind this console yet. */
	return NULL;
}

static struct console fmr_console = {
	.name		= "ttyFMR",
	.write		= fmr_console_write,
	.device		= fmr_console_device,
	.flags		= CON_PRINTBUFFER,
	.index		= -1,
};

static int __init fmr_console_init(void)
{
	unsigned int i;

	fmr_chars = ioremap(FMR_TEXT_PLANE, FMR_TEXT_BYTES);
	fmr_attrs = ioremap(FMR_ATTR_PLANE, FMR_TEXT_BYTES);
	if (!fmr_chars || !fmr_attrs)
		return -ENOMEM;

	/*
	 * Show the text planes instead of the RAM window over them.  Bits 4-5
	 * of the same register hold the address mask; 0x10 keeps the 32-bit
	 * mask the boot loader selected and only drops the RAM window.
	 */
	outb(FMR_CTRL_ADDR32, FMR_PORT_CTRL);

	/* Display geometry and cursor; timing is left as the firmware set it. */
	fmr_crtc_write(FMR_CRTC_ROWS, FMR_ROWS);
	fmr_crtc_write(FMR_CRTC_MAX_SCAN, FMR_SCAN_LINES);
	fmr_crtc_write(FMR_CRTC_START_HI, 0);
	fmr_crtc_write(FMR_CRTC_START_LO, 0);

	for (i = 0; i < FMR_ROWS; i++)
		fmr_clear_row(i);

	fmr_row = 0;
	fmr_col = 0;
	fmr_crtc_cursor(0);

	register_console(&fmr_console);

	return 0;
}
console_initcall(fmr_console_init);
