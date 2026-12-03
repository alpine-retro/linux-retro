// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-9800 character generator access.
 *
 * The GDC fetches character patterns from the character generator while
 * it draws the text plane.  In code access mode a CPU access to the
 * pattern port (0xA9) is only valid while vertical sync is active.  The
 * FF1 flip-flop at port 0x68 switches the character generator to bitmap
 * mode (0x0B), where the pattern port may be accessed at any time, and
 * back to code access (0x0A); the display starts fetching 395 us after
 * the vertical sync rising edge.  Glyph uploads therefore wait for that
 * edge, run in bitmap mode within a fixed time budget and switch back,
 * which is the sequence the last official PC-9800 console used for its
 * user font.
 *
 * The pattern port addresses one byte of the 32-byte 1bpp cell: the
 * code ports select the character, the line port 0xA5 selects the scan
 * line in bits 3-0 and the half (left: bit 5 set, right: bit 5 clear)
 * and each access moves one byte.  ROM reads run in bitmap mode
 * without the vertical sync wait: the sequence is a few dozen bus
 * cycles and the supplier (cjk-font) caches every glyph up to 32
 * bytes.
 */

#include <linux/io.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/pc98_cgrom.h>
#include <linux/printk.h>
#include <linux/spinlock.h>
#include <linux/types.h>

#define PC98_CG_CODE_HIGH	0x00a1	/* second JIS byte / point code */
#define PC98_CG_CODE_LOW	0x00a3	/* first JIS byte - 0x20 */
#define PC98_CG_LINE		0x00a5	/* scan line, bit 5: left half */
#define PC98_CG_PATTERN		0x00a9
#define PC98_CG_FF1		0x0068
#define PC98_CG_FF1_CODE	0x0a
#define PC98_CG_FF1_BITMAP	0x0b
#define PC98_CG_GDC_STATUS	0x0060
#define PC98_CG_GDC_VSYNC	0x20
#define PC98_CG_LINE_LEFT	0x20

#define PC98_CG_VSYNC_TIMEOUT_MS	40
#define PC98_CG_WINDOW_BUDGET_US	300

static DEFINE_RAW_SPINLOCK(pc98_cg_lock);

/*
 * Wait for the rising edge of vertical sync, best effort: if the
 * display is off the status bit never changes, in which case uploads
 * simply go ahead without the edge.  Returns with vertical sync active
 * or after the timeout.
 */
static bool pc98_cgrom_wait_vsync(void)
{
	ktime_t deadline = ktime_add_ms(ktime_get(), PC98_CG_VSYNC_TIMEOUT_MS);

	while (inb(PC98_CG_GDC_STATUS) & PC98_CG_GDC_VSYNC) {
		if (ktime_after(ktime_get(), deadline))
			return false;
	}
	while (!(inb(PC98_CG_GDC_STATUS) & PC98_CG_GDC_VSYNC)) {
		if (ktime_after(ktime_get(), deadline))
			return false;
	}
	return true;
}

static void pc98_cgrom_set_code(u8 high, u8 low)
{
	outb(high, PC98_CG_CODE_HIGH);
	outb(low, PC98_CG_CODE_LOW);
}

int pc98_cgrom_read_ank(u8 code, u8 *glyph)
{
	unsigned long flags;
	int row;

	raw_spin_lock_irqsave(&pc98_cg_lock, flags);
	outb(PC98_CG_FF1_BITMAP, PC98_CG_FF1);
	pc98_cgrom_set_code(0, code);
	for (row = 0; row < 16; row++) {
		outb(row, PC98_CG_LINE);
		glyph[row] = inb(PC98_CG_PATTERN);
	}
	outb(PC98_CG_FF1_CODE, PC98_CG_FF1);
	raw_spin_unlock_irqrestore(&pc98_cg_lock, flags);

	return 0;
}

int pc98_cgrom_read_kanji(u16 jis, u8 *glyph)
{
	unsigned long flags;
	int row;

	if (!jis || (jis >> 8) < 0x21 || (jis >> 8) > 0x7e ||
	    (jis & 0xff) < 0x21 || (jis & 0xff) > 0x7e)
		return -EINVAL;

	raw_spin_lock_irqsave(&pc98_cg_lock, flags);
	outb(PC98_CG_FF1_BITMAP, PC98_CG_FF1);
	pc98_cgrom_set_code(jis & 0xff, (jis >> 8) - 0x20);
	for (row = 0; row < 16; row++) {
		outb(PC98_CG_LINE_LEFT | row, PC98_CG_LINE);
		glyph[row * 2] = inb(PC98_CG_PATTERN);
	}
	for (row = 0; row < 16; row++) {
		outb(row, PC98_CG_LINE);
		glyph[row * 2 + 1] = inb(PC98_CG_PATTERN);
	}
	outb(PC98_CG_FF1_CODE, PC98_CG_FF1);
	raw_spin_unlock_irqrestore(&pc98_cg_lock, flags);

	return 0;
}

/* Called with pc98_cg_lock held and the pattern port in bitmap mode. */
static void pc98_cgrom_upload_one(const struct pc98_cgrom_glyph *g)
{
	int row;

	pc98_cgrom_set_code(g->jis & 0xff, (g->jis >> 8) - 0x20);
	for (row = 0; row < 16; row++) {
		outb(PC98_CG_LINE_LEFT | row, PC98_CG_LINE);
		outb(g->data[row * 2], PC98_CG_PATTERN);
	}
	for (row = 0; row < 16; row++) {
		outb(row, PC98_CG_LINE);
		outb(g->data[row * 2 + 1], PC98_CG_PATTERN);
	}
}

/*
 * Upload glyphs into CG-RAM in one vertical sync window, honouring the
 * display fetch deadline; returns the number of glyphs stored.  The
 * caller iterates until every glyph is done, so a slow bus just takes
 * more frames.
 */
unsigned int pc98_cgrom_upload(const struct pc98_cgrom_glyph *list,
			       unsigned int count)
{
	ktime_t deadline;
	unsigned int done = 0;
	unsigned long flags;

	if (!count)
		return 0;

	raw_spin_lock_irqsave(&pc98_cg_lock, flags);
	pc98_cgrom_wait_vsync();
	outb(PC98_CG_FF1_BITMAP, PC98_CG_FF1);
	deadline = ktime_add_us(ktime_get(), PC98_CG_WINDOW_BUDGET_US);
	while (done < count && ktime_before(ktime_get(), deadline))
		pc98_cgrom_upload_one(&list[done++]);
	outb(PC98_CG_FF1_CODE, PC98_CG_FF1);
	outb(0, PC98_CG_LINE);
	raw_spin_unlock_irqrestore(&pc98_cg_lock, flags);

	return done;
}

MODULE_DESCRIPTION("NEC PC-9800 character generator access");
MODULE_LICENSE("GPL");
