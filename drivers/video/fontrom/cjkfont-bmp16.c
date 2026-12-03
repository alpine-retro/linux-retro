// SPDX-License-Identifier: GPL-2.0
/*
 * BMP16 CJK console font provider.
 *
 * Serves 8x16 narrow and 16x16 wide glyphs for the Unicode Basic
 * Multilingual Plane.  The 2 MiB bitmap used to be the built-in
 * CJK16x16 console font in lib/fonts; it lives here so that it can be
 * built as a module and only take up memory when it is loaded.
 *
 * Each codepoint is 32 bytes: the left 8-pixel half as 16 row bytes,
 * then the right half.  A narrow request takes the left half; a wide
 * request interleaves both halves into 2-byte rows.  The first 256
 * entries of the flat bitmap are CP437 font indices rather than
 * Unicode glyphs, so lookup() refuses everything below U+0100; blank
 * glyphs are refused as well, using a generated coverage bitmap.
 *
 * Font data: derived from the cjktty CJK console font, part of the
 * kernel source under GPL-2.0; not a vendor ROM dump.
 */

#include <linux/cjk_font.h>
#include <linux/module.h>
#include <linux/string.h>

#include "cjkfont-bmp16.h"

const u8 cjkfont_bmp16_glyphs[65536 * 32] = {
#include "cjkfont-bmp16-data.h"
};
EXPORT_SYMBOL_GPL(cjkfont_bmp16_glyphs);

#include "cjkfont-bmp16-coverage.h"

bool cjkfont_bmp16_covers(u32 unicode)
{
	if (unicode < 0x100 || unicode > 0xffff)
		return false;
	return cjkfont_bmp16_coverage[unicode >> 3] & BIT(unicode & 7);
}
EXPORT_SYMBOL_GPL(cjkfont_bmp16_covers);

static int bmp16_lookup(void *priv, u32 unicode, u32 *glyph_id)
{
	if (!cjkfont_bmp16_covers(unicode))
		return -ENOENT;
	*glyph_id = unicode;
	return 0;
}

static int bmp16_read_glyph(void *priv, u32 glyph_id,
			    const struct cjk_glyph_request *req,
			    struct cjk_glyph *glyph)
{
	const u8 *src = cjkfont_bmp16_glyphs + glyph_id * 32;
	unsigned int pitch = req->width / 8;
	unsigned int row;

	if (req->height != 16 || (req->width != 8 && req->width != 16))
		return -ENOSYS;
	if (pitch * 16 > glyph->size)
		return -ENOSYS;

	for (row = 0; row < 16; row++) {
		u8 *d = glyph->data + row * pitch;

		d[0] = src[row];
		if (pitch == 2)
			d[1] = src[16 + row];
	}

	glyph->width = req->width;
	glyph->height = 16;
	glyph->pitch = pitch;
	glyph->size = pitch * 16;
	return 0;
}

static const struct cjk_font_ops bmp16_ops = {
	.lookup = bmp16_lookup,
	.read_glyph = bmp16_read_glyph,
};

static struct cjk_font_provider bmp16_provider = {
	.name = "bmp16",
	.ops = &bmp16_ops,
	.owner = THIS_MODULE,
	.flags = CJK_FONT_NOSLEEP | CJK_FONT_UNICODE,
	.priority = 50,
};

static int __init cjkfont_bmp16_init(void)
{
	return cjk_font_register(&bmp16_provider);
}
module_init(cjkfont_bmp16_init);

static void __exit cjkfont_bmp16_exit(void)
{
	cjk_font_unregister(&bmp16_provider);
}
module_exit(cjkfont_bmp16_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("BMP16 CJK console font provider");
