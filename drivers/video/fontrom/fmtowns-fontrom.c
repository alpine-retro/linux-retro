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
 * The port sequence (0xFF94/0xFF95 latch, 0xFF96/0xFF97 rows) is
 * used when the ROM window cannot be mapped.  Register accesses
 * are not claimed here; the legacy krom(4) driver may share them.
 */

#include <linux/bits.h>
#include <linux/cjk_font.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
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

static int towns_read_glyph(void *priv, u32 glyph_id, struct cjk_glyph *g)
{
	if (glyph_id & TOWNS_GLYPH_ANK) {
		if (!towns_krom)
			return -ENOENT;
		g->width = 8;
		g->height = 16;
		g->pitch = 1;
		memcpy_fromio(g->data,
			      towns_krom + TOWNS_ANK_BASE +
				      (glyph_id & 0xff) * TOWNS_ANK_BYTES,
			      TOWNS_ANK_BYTES);
		return 0;
	}
	if (glyph_id & TOWNS_GLYPH_KANJI) {
		g->width = 16;
		g->height = 16;
		g->pitch = 2;
		if (towns_krom) {
			u32 code = towns_fontrom_code(glyph_id & 0xffff);

			memcpy_fromio(g->data, towns_krom + code * TOWNS_KANJI_BYTES,
				      TOWNS_KANJI_BYTES);
		} else {
			towns_port_read(glyph_id & 0xffff, g->data);
		}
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
	.flags = CJK_FONT_DIRECT | CJK_FONT_NOSLEEP | CJK_FONT_UNICODE,
};

/* Fail probing when the window reads back blank or floating bus data. */
static bool __init towns_krom_present(void)
{
	struct cjk_glyph g;
	u32 id;
	int i;
	bool any = false;
	int ret;

	if (towns_lookup(NULL, 0x3042, &id))
		return false;
	ret = towns_read_glyph(NULL, id, &g);
	if (ret)
		return false;
	for (i = 0; i < TOWNS_KANJI_BYTES; i++) {
		if (g.data[i] != 0x00 && g.data[i] != 0xff)
			any = true;
	}
	return any;
}

static int __init towns_fontrom_init(void)
{
	unsigned int base;
	u8 machine;

	machine = inb(0x30);
	if ((machine & 0xf8) != 0x00)
		return 0;

	base = (machine & 0x07) == 0x03 ? TOWNS_KROM_BASE2 : TOWNS_KROM_BASE;
	towns_krom = ioremap(base, TOWNS_KROM_SIZE);
	if (!towns_krom)
		pr_warn("fmtowns-krom: cannot map KROM at 0x%08x, using ports\n",
			base);

	if (!towns_krom_present()) {
		pr_warn("fmtowns-krom: no KROM font found, provider disabled\n");
		if (towns_krom)
			iounmap(towns_krom);
		towns_krom = NULL;
		return 0;
	}

	if (cjk_font_register(&towns_font_provider)) {
		iounmap(towns_krom);
		towns_krom = NULL;
		return 0;
	}
	pr_info("fmtowns-krom: font ROM at 0x%08x (%s)\n", base,
		towns_krom ? "mapped" : "ports");
	return 0;
}
arch_initcall(towns_fontrom_init);
