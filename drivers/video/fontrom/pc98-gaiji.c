// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-9800 dynamic gaiji cache.
 *
 * The GDC renders the double-width codes of JIS rows 0x76/0x77
 * straight from CG-RAM, so a 16x16 bitmap can be displayed in text
 * mode by loading it into a user character slot (外字) and writing the
 * slot's code into two consecutive text cells.  The cache assigns a
 * free slot to every Unicode character the CG-ROM does not cover,
 * takes the glyph from the CJK provider chain, uploads it in a
 * vertical sync window and repaints the console so the GDC picks the
 * new pattern up.  This is what renders Chinese, Korean and other
 * non-JIS text on an unmodified text console.
 *
 * Slot liveness is derived from the text plane itself rather than from
 * reference counts: a slot is in use while some cell of the visible
 * plane holds its code, so scrolling, clearing, inserts, deletes and
 * console switches need no bookkeeping.  Slots that are no longer on
 * the plane are reclaimed for new characters.
 *
 * The same CG-RAM also backs the legacy EUC user character area, so
 * slots are shared with applications that load their own gaiji; both
 * cannot own a slot at the same time.
 */

#include <linux/cjk_font.h>
#include <linux/console.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/notifier.h>
#include <linux/pc98_cgrom.h>
#include <linux/pc98_gaiji.h>
#include <linux/printk.h>
#include <linux/sched.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/vt_kern.h>
#include <linux/workqueue.h>

#define PC98_GAJI_PLANE_PHYS	0x000a0000
#define PC98_GAJI_PLANE_SIZE	0x00002000
#define PC98_GAJI_COLS		80
#define PC98_GAJI_ROWS		25
#define PC98_GAJI_CELLS		(PC98_GAJI_COLS * PC98_GAJI_ROWS)
#define PC98_GAJI_MAX_SLOTS	188
#define PC98_GAJI_MAX_LOOPS	32

enum pc98_gaiji_state {
	PC98_GAJI_FREE = 0,
	PC98_GAJI_PENDING,	/* glyph read, waiting for the upload */
	PC98_GAJI_VALID,	/* in CG-RAM, cells may reference it */
	PC98_GAJI_NOGLYPH,	/* no provider had this character */
};

struct pc98_gaiji_slot {
	u32 unicode;
	u32 gen;		/* provider generation for NOGLYPH */
	u8 state;
	u8 glyph[32];		/* 1bpp, rows interleaved left/right */
};

static struct pc98_gaiji_slot pc98_gaiji_slots[PC98_GAJI_MAX_SLOTS];
static unsigned int pc98_gaiji_nslots = PC98_GAJI_MAX_SLOTS;
module_param_named(slots, pc98_gaiji_nslots, uint, 0444);
MODULE_PARM_DESC(slots, "CG-RAM user character slots (63, 94 or 188)");

static u16 __iomem *pc98_gaiji_plane;
static DEFINE_SPINLOCK(pc98_gaiji_lock);
static u32 pc98_gaiji_gen;
static bool pc98_gaiji_want_repaint;
static struct work_struct pc98_gaiji_work;

static void pc98_gaiji_upload(struct work_struct *work);

/* Mark every slot whose code currently appears on the text plane. */
static void pc98_gaiji_scan_live(unsigned long *live)
{
	unsigned int i;

	memset(live, 0, BITS_TO_LONGS(PC98_GAJI_MAX_SLOTS) * sizeof(*live));
	for (i = 0; i < PC98_GAJI_CELLS; i++) {
		u16 word = readw(pc98_gaiji_plane + i) & 0x7f7f;
		u8 lo = word & 0xff;
		u8 hi = word >> 8;
		unsigned int slot;

		if (lo != 0x56 && lo != 0x57)
			continue;
		if (hi < 0x21 || hi > 0x7e)
			continue;
		slot = (lo == 0x57 ? 94 : 0) + hi - 0x21;
		if (slot < pc98_gaiji_nslots)
			__set_bit(slot, live);
	}
}

u16 pc98_gaiji_resolve(u32 unicode)
{
	unsigned long live[BITS_TO_LONGS(PC98_GAJI_MAX_SLOTS)];
	struct cjk_glyph_request req = {
		.unicode = unicode,
		.width = 16,
		.height = 16,
	};
	struct cjk_glyph glyph;
	struct pc98_gaiji_slot *slot = NULL;
	unsigned long flags;
	unsigned int i;
	bool schedule = false;
	u16 code = 0;
	int ret;

	if (!pc98_gaiji_plane)
		return 0;

	spin_lock_irqsave(&pc98_gaiji_lock, flags);

	for (i = 0; i < pc98_gaiji_nslots; i++) {
		struct pc98_gaiji_slot *s = &pc98_gaiji_slots[i];

		if (s->state == PC98_GAJI_FREE || s->unicode != unicode)
			continue;
		if (s->state == PC98_GAJI_NOGLYPH && s->gen == pc98_gaiji_gen)
			goto out;
		if (s->state == PC98_GAJI_NOGLYPH) {
			/* The provider set changed: retry into this slot. */
			slot = s;
			goto read_glyph;
		}
		code = pc98_cgrom_gaiji_code(i);
		goto out;
	}

	for (i = 0; i < pc98_gaiji_nslots && !slot; i++)
		if (pc98_gaiji_slots[i].state == PC98_GAJI_FREE)
			slot = &pc98_gaiji_slots[i];
	/* Negative entries are never referenced by the plane. */
	for (i = 0; i < pc98_gaiji_nslots && !slot; i++)
		if (pc98_gaiji_slots[i].state == PC98_GAJI_NOGLYPH)
			slot = &pc98_gaiji_slots[i];
	if (!slot) {
		pc98_gaiji_scan_live(live);
		for (i = 0; i < pc98_gaiji_nslots && !slot; i++) {
			if (pc98_gaiji_slots[i].state != PC98_GAJI_VALID)
				continue;
			if (!test_bit(i, live))
				slot = &pc98_gaiji_slots[i];
		}
	}
	if (!slot)
		goto out;

	slot->unicode = unicode;
read_glyph:
	glyph.data = slot->glyph;
	glyph.size = sizeof(slot->glyph);
	ret = cjk_font_read_glyph(&req, &glyph, slot->glyph,
				  sizeof(slot->glyph));
	if (!ret) {
		slot->state = PC98_GAJI_PENDING;
		slot->gen = pc98_gaiji_gen;
		code = pc98_cgrom_gaiji_code(slot - pc98_gaiji_slots);
		schedule = true;
	} else if (ret == -ENOENT || ret == -ENOSYS) {
		slot->state = PC98_GAJI_NOGLYPH;
		slot->gen = pc98_gaiji_gen;
		code = 0;
	} else {
		slot->state = PC98_GAJI_FREE;
		code = 0;
	}
out:
	spin_unlock_irqrestore(&pc98_gaiji_lock, flags);
	if (schedule)
		schedule_work(&pc98_gaiji_work);

	return code;
}

static void pc98_gaiji_upload(struct work_struct *work)
{
	static struct pc98_cgrom_glyph batch[PC98_GAJI_MAX_SLOTS];
	unsigned long flags;
	unsigned int loop, i, n, done;
	bool repaint = false;

	console_lock();

	for (loop = 0; loop < PC98_GAJI_MAX_LOOPS; loop++) {
		unsigned int left;

		spin_lock_irqsave(&pc98_gaiji_lock, flags);
		n = 0;
		for (i = 0; i < pc98_gaiji_nslots; i++) {
			struct pc98_gaiji_slot *s = &pc98_gaiji_slots[i];

			if (s->state != PC98_GAJI_PENDING)
				continue;
			batch[n].jis = pc98_cgrom_gaiji_jis(i);
			batch[n].data = s->glyph;
			n++;
		}
		spin_unlock_irqrestore(&pc98_gaiji_lock, flags);
		if (!n)
			break;

		done = pc98_cgrom_upload(batch, n);
		if (!done)
			break;

		spin_lock_irqsave(&pc98_gaiji_lock, flags);
		for (i = 0, left = done;
		     left && i < pc98_gaiji_nslots; i++) {
			if (pc98_gaiji_slots[i].state != PC98_GAJI_PENDING)
				continue;
			pc98_gaiji_slots[i].state = PC98_GAJI_VALID;
			left--;
		}
		spin_unlock_irqrestore(&pc98_gaiji_lock, flags);
		repaint = true;
	}

	spin_lock_irqsave(&pc98_gaiji_lock, flags);
	repaint |= pc98_gaiji_want_repaint;
	pc98_gaiji_want_repaint = false;
	spin_unlock_irqrestore(&pc98_gaiji_lock, flags);

	/*
	 * Repainting may resolve further characters and requeue this
	 * work item; that is fine, the queue is single-shot.
	 */
	if (repaint)
		redraw_screen(vc_cons[fg_console].d, 0);

	console_unlock();
}

static int pc98_gaiji_font_event(struct notifier_block *nb,
				 unsigned long event, void *data)
{
	unsigned long flags;

	spin_lock_irqsave(&pc98_gaiji_lock, flags);
	pc98_gaiji_gen++;
	pc98_gaiji_want_repaint = true;
	spin_unlock_irqrestore(&pc98_gaiji_lock, flags);
	schedule_work(&pc98_gaiji_work);

	return NOTIFY_OK;
}

static struct notifier_block pc98_gaiji_font_nb = {
	.notifier_call = pc98_gaiji_font_event,
};

static int __init pc98_gaiji_init(void)
{
	if (pc98_gaiji_nslots < 63)
		pc98_gaiji_nslots = 63;
	else if (pc98_gaiji_nslots > PC98_GAJI_MAX_SLOTS)
		pc98_gaiji_nslots = PC98_GAJI_MAX_SLOTS;

	pc98_gaiji_plane = ioremap(PC98_GAJI_PLANE_PHYS, PC98_GAJI_PLANE_SIZE);
	if (!pc98_gaiji_plane) {
		pr_warn("pc98-gaiji: cannot map the text plane, cache disabled\n");
		return 0;
	}

	INIT_WORK(&pc98_gaiji_work, pc98_gaiji_upload);
	if (cjk_font_register_notifier(&pc98_gaiji_font_nb))
		pr_warn("pc98-gaiji: cannot register the font notifier\n");

	pr_info("pc98-gaiji: dynamic gaiji cache with %u CG-RAM slots\n",
		pc98_gaiji_nslots);
	return 0;
}
late_initcall(pc98_gaiji_init);

MODULE_DESCRIPTION("NEC PC-9800 dynamic gaiji cache");
MODULE_LICENSE("GPL");
