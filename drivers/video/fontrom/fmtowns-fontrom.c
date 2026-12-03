// SPDX-License-Identifier: GPL-2.0
/*
 * FM-TOWNS KROM (font ROM) glyph provider.
 *
 * Reads 8x16 ANK and 16x16 JIS X 0208 glyphs from the machine's own
 * 256 KiB font ROM, mapped at 0xC2100000 (FM-TOWNS) or 0x00F00000
 * (FM-TOWNS2, 386SX).  Glyph data layout follows the KROM access
 * documented for the hardware and implemented by TOWNSEMU:
 *
 *  - ANK glyphs: 16 bytes at 0x3D800 + code * 16, one byte per row,
 *    MSB leftmost.
 *  - Kanji glyphs: 32 bytes per glyph, rows interleaved as
 *    (left byte, right byte), the same order the 0xFF96/0xFF97
 *    ports return.  The glyph index is computed from the JIS row
 *    and cell by the KROM address translation (FontROMCode).
 *
 * The ROM window is probed first; if it cannot be mapped or does not
 * read back a valid glyph, the 0xFF94/0xFF95 latch and 0xFF96/0xFF97
 * row port sequence is used instead.  Register accesses are not
 * claimed here; the legacy krom(4) driver may share them.
 */

#include <linux/bits.h>
#include <linux/cjk_font.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/printk.h>
#include <linux/spinlock.h>
#include <linux/types.h>

#define TOWNS_KROM_SIZE		0x40000
#define TOWNS_KROM_BASE		0xc2100000	/* FM-TOWNS */
#define TOWNS_KROM_BASE2	0x00f00000	/* FM-TOWNS2 (386SX) */
#define TOWNS_ANK_BASE		0x3d800
#define TOWNS_ANK_BYTES		16
#define TOWNS_KANJI_BYTES	32

#define TOWNS_GLYPH_ANK		BIT(31)
#define TOWNS_GLYPH_KANJI	BIT(30)

#define TOWNS_PROBE_JIS		0x2422	/* あ, always present in the KROM */

static void __iomem *towns_krom;

/*
 * KROM address translation for JIS X 0208.  Rows up to 0x27 are
 * stored in 32x8 glyph blocks with the first two blocks swapped;
 * the rest use 32x16 blocks after a 0x400-byte header.  The final
 * index is masked to the ROM's 8192 glyphs, matching the hardware
 * latch width (and TOWNSEMU).
 */
static u32 towns_fontrom_code(u16 jis)
{
	u32 hi = jis >> 8, lo = jis & 0xff;
	u32 blk, x, y;

	if (hi < 0x28) {
		blk = (lo - 0x20) >> 5;
		x = lo & 0x1f;
		y = hi & 7;
		if (blk == 1)
			blk = 2;
		else if (blk == 2)
			blk = 1;
		return blk * 32 * 8 + y * 32 + x;
	}

	blk = ((hi - 0x30) >> 4) * 3 + ((lo - 0x20) >> 5);
	x = lo & 0x1f;
	y = hi & 0x0f;
	return (0x400 + blk * 32 * 16 + y * 32 + x) & 0x1fff;
}

static int towns_ank_code(u32 uc)
{
	if (uc == 0x00a5)	/* YEN SIGN */
		return 0x5c;
	if (uc == 0x203e)	/* OVERLINE */
		return 0x7e;
	if (uc >= 0x20 && uc <= 0x7e)
		return uc;
	if (uc >= 0xff61 && uc <= 0xff9f)	/* halfwidth katakana */
		return 0xa1 + (uc - 0xff61);
	return -1;
}

static int towns_lookup(void *priv, u32 uc, u32 *glyph_id)
{
	u16 jis;
	int code;

	code = towns_ank_code(uc);
	if (code >= 0) {
		*glyph_id = TOWNS_GLYPH_ANK | code;
		return 0;
	}
	if (!cjk_jis0208_lookup(uc, &jis)) {
		*glyph_id = TOWNS_GLYPH_KANJI | jis;
		return 0;
	}
	return -ENOENT;
}

/* Serialized against other users of the shared 0xFF94-0xFF97 latch. */
static DEFINE_RAW_SPINLOCK(towns_port_lock);

static void towns_port_read(u16 jis, u8 *data)
{
	unsigned long flags;
	int i;

	raw_spin_lock_irqsave(&towns_port_lock, flags);
	outb(jis >> 8, 0xff94);
	outb(jis & 0xff, 0xff95);	/* also resets the row counter */
	for (i = 0; i < 16; i++) {
		data[2 * i] = inb(0xff96);
		data[2 * i + 1] = inb(0xff97);
	}
	raw_spin_unlock_irqrestore(&towns_port_lock, flags);
}

static int towns_read_glyph(void *priv, u32 glyph_id,
			    const struct cjk_glyph_request *req,
			    struct cjk_glyph *g)
{
	if (glyph_id & TOWNS_GLYPH_ANK) {
		if (req->width != 8 || req->height != 16)
			return -ENOSYS;
		if (g->size < TOWNS_ANK_BYTES)
			return -ENOSPC;
		if (!towns_krom)	/* ANK is window-only */
			return -ENOENT;
		memcpy_fromio(g->data,
			      towns_krom + TOWNS_ANK_BASE +
				      (glyph_id & 0xff) * TOWNS_ANK_BYTES,
			      TOWNS_ANK_BYTES);
		g->width = 8;
		g->height = 16;
		g->pitch = 1;
		g->size = TOWNS_ANK_BYTES;
		return 0;
	}
	if (glyph_id & TOWNS_GLYPH_KANJI) {
		if (req->width != 16 || req->height != 16)
			return -ENOSYS;
		if (g->size < TOWNS_KANJI_BYTES)
			return -ENOSPC;
		if (towns_krom) {
			u32 code = towns_fontrom_code(glyph_id & 0xffff);

			memcpy_fromio(g->data,
				      towns_krom + code * TOWNS_KANJI_BYTES,
				      TOWNS_KANJI_BYTES);
		} else {
			towns_port_read(glyph_id & 0xffff, g->data);
		}
		g->width = 16;
		g->height = 16;
		g->pitch = 2;
		g->size = TOWNS_KANJI_BYTES;
		return 0;
	}
	return -ENOENT;
}

static const struct cjk_font_ops towns_font_ops = {
	.lookup = towns_lookup,
	.read_glyph = towns_read_glyph,
};

static struct cjk_font_provider towns_font_provider = {
	.name = "fmtowns-krom",
	.ops = &towns_font_ops,
	.owner = THIS_MODULE,
	.flags = CJK_FONT_NOSLEEP | CJK_FONT_UNICODE,
	.priority = 100,
};

/* Fail probing when the window reads back blank or floating bus data. */
static bool __init towns_glyph_valid(const u8 *data, int len)
{
	int i;

	for (i = 0; i < len; i++) {
		if (data[i] != 0x00 && data[i] != 0xff)
			return true;
	}
	return false;
}

static int __init towns_fontrom_init(void)
{
	unsigned int base, code;
	u8 machine, probe[TOWNS_KANJI_BYTES];

	machine = inb(0x30);
	if ((machine & 0xf8) != 0x00)
		return 0;

	base = (machine & 0x07) == 0x03 ? TOWNS_KROM_BASE2 : TOWNS_KROM_BASE;
	code = towns_fontrom_code(TOWNS_PROBE_JIS);

	towns_krom = ioremap(base, TOWNS_KROM_SIZE);
	if (towns_krom) {
		memcpy_fromio(probe, towns_krom + code * TOWNS_KANJI_BYTES,
			      TOWNS_KANJI_BYTES);
		if (towns_glyph_valid(probe, TOWNS_KANJI_BYTES)) {
			towns_font_provider.flags |= CJK_FONT_DIRECT;
		} else {
			iounmap(towns_krom);
			towns_krom = NULL;
		}
	}

	if (towns_krom) {
		pr_info("fmtowns-krom: font ROM at 0x%08x (mapped)\n", base);
	} else {
		towns_port_read(TOWNS_PROBE_JIS, probe);
		if (!towns_glyph_valid(probe, TOWNS_KANJI_BYTES)) {
			pr_warn("fmtowns-krom: no KROM font found, provider disabled\n");
			return 0;
		}
		pr_info("fmtowns-krom: font ROM at 0x%08x (ports)\n", base);
	}

	if (cjk_font_register(&towns_font_provider)) {
		if (towns_krom) {
			iounmap(towns_krom);
			towns_krom = NULL;
		}
	}
	return 0;
}
arch_initcall(towns_fontrom_init);
