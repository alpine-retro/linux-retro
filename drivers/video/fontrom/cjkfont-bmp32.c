// SPDX-License-Identifier: GPL-2.0
/*
 * BMP32 CJK console font provider.
 *
 * Serves 16x32 narrow and 32x32 wide glyphs for consoles using a
 * double-height font.  The tree carries no separate 32-pixel font
 * data, so bitmaps are scaled 2x from the BMP16 font, which this
 * module depends on.
 */

#include <linux/cjk_font.h>
#include <linux/module.h>

#include "cjkfont-bmp16.h"

/* Spread the 8 bits of a row byte over 16 pixels by doubling each. */
static u16 bmp32_expand_row(u8 v)
{
	u32 x = v;

	x = (x | (x << 4)) & 0x0f0f;
	x = (x | (x << 2)) & 0x3333;
	x = (x | (x << 1)) & 0x5555;
	x |= x << 1;
	return x;
}

static int bmp32_lookup(void *priv, u32 unicode, u32 *glyph_id)
{
	if (!cjkfont_bmp16_covers(unicode))
		return -ENOENT;
	*glyph_id = unicode;
	return 0;
}

static int bmp32_read_glyph(void *priv, u32 glyph_id,
			    const struct cjk_glyph_request *req,
			    struct cjk_glyph *glyph)
{
	const u8 *src = cjkfont_bmp16_glyphs + glyph_id * 32;
	unsigned int pitch = req->width / 8;
	unsigned int row;

	if (req->height != 32 || (req->width != 16 && req->width != 32))
		return -ENOSYS;
	if (pitch * 32 > glyph->size)
		return -ENOSYS;

	for (row = 0; row < 32; row++) {
		u8 *d = glyph->data + row * pitch;
		u16 bits = bmp32_expand_row(src[row / 2]);

		d[0] = bits >> 8;
		d[1] = bits;
		if (pitch == 4) {
			bits = bmp32_expand_row(src[16 + row / 2]);
			d[2] = bits >> 8;
			d[3] = bits;
		}
	}

	glyph->width = req->width;
	glyph->height = 32;
	glyph->pitch = pitch;
	glyph->size = pitch * 32;
	return 0;
}

static const struct cjk_font_ops bmp32_ops = {
	.lookup = bmp32_lookup,
	.read_glyph = bmp32_read_glyph,
};

static struct cjk_font_provider bmp32_provider = {
	.name = "bmp32",
	.ops = &bmp32_ops,
	.owner = THIS_MODULE,
	.flags = CJK_FONT_NOSLEEP | CJK_FONT_UNICODE,
	.priority = 40,
};

static int __init cjkfont_bmp32_init(void)
{
	return cjk_font_register(&bmp32_provider);
}
module_init(cjkfont_bmp32_init);

static void __exit cjkfont_bmp32_exit(void)
{
	cjk_font_unregister(&bmp32_provider);
}
module_exit(cjkfont_bmp32_exit);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("BMP32 CJK console font provider");
