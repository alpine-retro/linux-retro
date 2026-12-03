// SPDX-License-Identifier: GPL-2.0
/*
 * NEC PC-9800 CG-ROM glyph provider.
 *
 * Serves 8x16 ANK and 16x16 JIS X 0208 glyphs from the machine's
 * character generator ROM through the CG window.  fbcon uses it as an
 * ordinary glyph provider; the dynamic gaiji cache uses the same
 * low-level driver to seed CG-RAM writes.
 *
 * The user character area (JIS rows 0x76/0x77) lives in CG-RAM, not in
 * the ROM, so it is reported as absent and those codepoints fall
 * through to the gaiji path or a loadable font module.  The ROM
 * contents stay on the machine and are not distributed with the
 * kernel.
 */

#include <linux/bits.h>
#include <linux/cjk_font.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/pc98_cgrom.h>
#include <linux/printk.h>
#include <linux/types.h>

#define PC98_GLYPH_ANK		BIT(31)
#define PC98_GLYPH_JIS		BIT(30)

/* Probe with あ (JIS 0x2422), present in every PC-98 CG-ROM. */
#define PC98_PROBE_JIS		0x2422

static int pc98_ank_code(u32 uc)
{
	if (uc == 0x00a5)
		return 0x5c;
	if (uc == 0x203e)
		return 0x7e;
	if (uc >= 0x20 && uc <= 0x7e)
		return uc;
	if (uc >= 0xff61 && uc <= 0xff9f)	/* halfwidth katakana */
		return 0xa1 + (uc - 0xff61);
	return -1;
}

static int pc98_lookup(void *priv, u32 uc, u32 *glyph_id)
{
	u16 jis;
	int code;

	code = pc98_ank_code(uc);
	if (code >= 0) {
		*glyph_id = PC98_GLYPH_ANK | code;
		return 0;
	}
	if (cjk_jis0208_lookup(uc, &jis))
		return -ENOENT;
	if (pc98_cgrom_is_gaiji_jis(jis))
		return -ENOENT;
	*glyph_id = PC98_GLYPH_JIS | jis;
	return 0;
}

static int pc98_read_glyph(void *priv, u32 glyph_id,
			   const struct cjk_glyph_request *req,
			   struct cjk_glyph *g)
{
	int ret;

	if (glyph_id & PC98_GLYPH_ANK) {
		if (req->width != 8 || req->height != 16)
			return -ENOSYS;
		if (g->size < 16)
			return -ENOSPC;
		ret = pc98_cgrom_read_ank(glyph_id & 0xff, g->data);
		if (ret)
			return ret;
		g->width = 8;
		g->height = 16;
		g->pitch = 1;
		g->size = 16;
		return 0;
	}
	if (glyph_id & PC98_GLYPH_JIS) {
		if (req->width != 16 || req->height != 16)
			return -ENOSYS;
		if (g->size < 32)
			return -ENOSPC;
		ret = pc98_cgrom_read_kanji(glyph_id & 0xffff, g->data);
		if (ret)
			return ret;
		g->width = 16;
		g->height = 16;
		g->pitch = 2;
		g->size = 32;
		return 0;
	}
	return -ENOENT;
}

static const struct cjk_font_ops pc98_cgrom_ops = {
	.lookup = pc98_lookup,
	.read_glyph = pc98_read_glyph,
};

static struct cjk_font_provider pc98_cgrom_provider = {
	.name = "pc98-cgrom",
	.ops = &pc98_cgrom_ops,
	.owner = THIS_MODULE,
	.flags = CJK_FONT_NOSLEEP | CJK_FONT_UNICODE | CJK_FONT_WINDOWED,
	.priority = 100,
};

static int __init pc98_cgrom_provider_init(void)
{
	u8 probe[32];
	int i;

	if (pc98_cgrom_read_kanji(PC98_PROBE_JIS, probe))
		return 0;
	for (i = 0; i < 32; i++) {
		if (probe[i] != 0x00 && probe[i] != 0xff)
			break;
	}
	if (i == 32) {
		pr_warn("pc98-cgrom: CG-ROM probe failed, provider disabled\n");
		return 0;
	}

	if (cjk_font_register(&pc98_cgrom_provider))
		pr_warn("pc98-cgrom: cannot register the glyph provider\n");
	return 0;
}
arch_initcall(pc98_cgrom_provider_init);

MODULE_DESCRIPTION("NEC PC-9800 CG-ROM glyph provider");
MODULE_LICENSE("GPL");
