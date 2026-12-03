// SPDX-License-Identifier: GPL-2.0
/*
 * Sparse CJK glyph container decoder.
 *
 * Validates a font blob laid out as described in <linux/cjk_sparse.h>
 * and registers it as a glyph provider.  The decoder knows nothing
 * about compression, scaling or where the glyphs came from: font
 * modules wrap their data in the container and hand it over, and the
 * provider core treats the result like any other provider.
 *
 * Glyphs are packed in ascending codepoint order, so a lookup only
 * has to find the coverage bit and a read counts the covered
 * codepoints before it to locate the bitmap.  With the core's glyph
 * cache in front, that rank scan runs once per glyph and screen.
 */

#include <linux/bitops.h>
#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/module.h>
#include <linux/stddef.h>
#include <linux/unaligned.h>

#define SPARSE_OFF(f)	offsetof(struct cjk_sparse_header, f)

static u16 sparse_u16(const void *p, size_t off)
{
	return get_unaligned_le16((const u8 *)p + off);
}

static u32 sparse_u32(const void *p, size_t off)
{
	return get_unaligned_le32((const u8 *)p + off);
}

/*
 * Find the bitmap slot of @unicode.  Returns 0 and the slot on
 * success, -ENOENT when the page or the coverage bit is absent.
 */
static int sparse_slot(const struct cjk_sparse_font *font, u32 unicode,
		       u32 *slot)
{
	const u8 *p = font->blob;
	u32 dir = sparse_u32(p, SPARSE_OFF(page_dir_off));
	u32 bitmap = sparse_u32(p, SPARSE_OFF(bitmap_off));

	*slot = sparse_u16(p, dir + (unicode >> 8) * 2);
	if (*slot == CJK_SPARSE_NO_SLOT)
		return -ENOENT;
	if (!(p[bitmap + *slot * CJK_SPARSE_SLOT_BYTES +
		((unicode & 0xff) >> 3)] & BIT(unicode & 7)))
		return -ENOENT;
	return 0;
}

/* Number of covered codepoints below @unicode, i.e. its glyph index. */
static u32 sparse_rank(const struct cjk_sparse_font *font, u32 unicode)
{
	const u8 *p = font->blob;
	u32 dir = sparse_u32(p, SPARSE_OFF(page_dir_off));
	u32 bitmap = sparse_u32(p, SPARSE_OFF(bitmap_off));
	u32 rank = 0;
	u32 page, i;
	u32 slot;
	u32 bit;

	for (page = 0; page < (unicode >> 8); page++) {
		slot = sparse_u16(p, dir + page * 2);
		if (slot == CJK_SPARSE_NO_SLOT)
			continue;
		for (i = 0; i < CJK_SPARSE_PAGE_BYTES; i++)
			rank += hweight8(p[bitmap + slot * CJK_SPARSE_SLOT_BYTES + i]);
	}

	slot = sparse_u16(p, dir + (unicode >> 8) * 2);
	if (slot == CJK_SPARSE_NO_SLOT)
		return rank;
	bit = unicode & 0xff;
	for (i = 0; i < (bit >> 3); i++)
		rank += hweight8(p[bitmap + slot * CJK_SPARSE_SLOT_BYTES + i]);
	rank += hweight8(p[bitmap + slot * CJK_SPARSE_SLOT_BYTES + (bit >> 3)] &
			 (BIT(bit & 7) - 1));
	return rank;
}

static int sparse_lookup(void *priv, u32 unicode, u32 *glyph_id)
{
	struct cjk_sparse_font *font = priv;
	u32 slot;

	if (unicode > 0x10ffff)
		return -ENOENT;
	if (sparse_slot(font, unicode, &slot))
		return -ENOENT;
	*glyph_id = unicode;
	return 0;
}

static int sparse_read_glyph(void *priv, u32 glyph_id,
			     const struct cjk_glyph_request *req,
			     struct cjk_glyph *glyph)
{
	struct cjk_sparse_font *font = priv;
	const struct cjk_sparse_info *info = &font->info;
	const u8 *p = font->blob;
	u32 cell_pitch = info->width / 8;
	u32 stride = cell_pitch * info->height;
	const u8 *src;
	u32 pitch, col, row;

	if (req->height != info->height)
		return -ENOSYS;
	if (req->width == info->width)
		pitch = cell_pitch;
	else if (cell_pitch >= 2 && req->width * 2 == info->width)
		pitch = cell_pitch / 2;
	else
		return -ENOSYS;
	if (pitch * req->height > glyph->size)
		return -ENOSYS;

	src = p + sparse_u32(p, SPARSE_OFF(glyph_off)) +
	      sparse_rank(font, glyph_id) * stride;
	for (col = 0; col < pitch; col++)
		for (row = 0; row < req->height; row++)
			glyph->data[row * pitch + col] =
				src[col * info->height + row];

	glyph->width = req->width;
	glyph->height = req->height;
	glyph->pitch = pitch;
	glyph->size = pitch * req->height;
	return 0;
}

static const struct cjk_font_ops sparse_ops = {
	.lookup = sparse_lookup,
	.read_glyph = sparse_read_glyph,
};

int cjk_sparse_validate(const void *blob, size_t size,
			struct cjk_sparse_info *info)
{
	const u8 *p = blob;
	u32 page_dir_off, bitmap_off, glyph_off, glyph_count, total;
	u32 stride, glyphs = 0;
	u16 width, height;
	u32 page, i;
	u32 slot;

	BUILD_BUG_ON(sizeof(struct cjk_sparse_header) != CJK_SPARSE_HEADER_SIZE);
	BUILD_BUG_ON(CJK_SPARSE_SLOT_BYTES != 64);

	if (!blob || !info || size < CJK_SPARSE_HEADER_SIZE)
		return -EINVAL;
	if (sparse_u32(p, SPARSE_OFF(magic)) != CJK_SPARSE_MAGIC ||
	    sparse_u16(p, SPARSE_OFF(version)) != CJK_SPARSE_VERSION ||
	    sparse_u16(p, SPARSE_OFF(header_size)) != CJK_SPARSE_HEADER_SIZE ||
	    sparse_u16(p, SPARSE_OFF(flags)))
		return -EINVAL;

	width = sparse_u16(p, SPARSE_OFF(width));
	height = sparse_u16(p, SPARSE_OFF(height));
	if (width < 8 || width > 128 || width % 8 || !height || height > 64)
		return -EINVAL;
	stride = (u32)(width / 8) * height;
	if (stride > CJK_FONT_MAX_GLYPH_BYTES)
		return -EINVAL;

	page_dir_off = sparse_u32(p, SPARSE_OFF(page_dir_off));
	bitmap_off = sparse_u32(p, SPARSE_OFF(bitmap_off));
	glyph_off = sparse_u32(p, SPARSE_OFF(glyph_off));
	glyph_count = sparse_u32(p, SPARSE_OFF(glyph_count));
	total = sparse_u32(p, SPARSE_OFF(total_size));

	if (total > size || page_dir_off < CJK_SPARSE_HEADER_SIZE ||
	    page_dir_off % 2 || bitmap_off % 2 || glyph_off % 4 ||
	    (u64)page_dir_off + CJK_SPARSE_PAGES * 2 > total ||
	    bitmap_off > glyph_off || glyph_off > total)
		return -EINVAL;

	for (page = 0; page < CJK_SPARSE_PAGES; page++) {
		slot = sparse_u16(p, page_dir_off + page * 2);
		if (slot == CJK_SPARSE_NO_SLOT)
			continue;
		if ((u64)bitmap_off + (u64)(slot + 1) * CJK_SPARSE_SLOT_BYTES >
		    glyph_off)
			return -EINVAL;
		for (i = 0; i < CJK_SPARSE_PAGE_BYTES; i++) {
			u8 coverage = p[bitmap_off +
				       slot * CJK_SPARSE_SLOT_BYTES + i];
			u8 wide = p[bitmap_off + slot * CJK_SPARSE_SLOT_BYTES +
				    CJK_SPARSE_PAGE_BYTES + i];

			if (wide & ~coverage)
				return -EINVAL;
			glyphs += hweight8(coverage);
		}
	}

	if (glyphs != glyph_count)
		return -EINVAL;
	if ((u64)glyph_off + (u64)glyph_count * stride > total)
		return -EINVAL;

	info->width = width;
	info->height = height;
	info->glyph_count = glyph_count;
	return 0;
}
EXPORT_SYMBOL_GPL(cjk_sparse_validate);

bool cjk_sparse_wide(const struct cjk_sparse_font *font, u32 unicode)
{
	const u8 *p = font->blob;
	u32 bitmap = sparse_u32(p, SPARSE_OFF(bitmap_off));
	u32 slot;

	if (unicode > 0x10ffff || sparse_slot(font, unicode, &slot))
		return false;
	return p[bitmap + slot * CJK_SPARSE_SLOT_BYTES +
		 CJK_SPARSE_PAGE_BYTES + ((unicode & 0xff) >> 3)] &
	       BIT(unicode & 7);
}
EXPORT_SYMBOL_GPL(cjk_sparse_wide);

int cjk_sparse_register(struct cjk_sparse_font *font, const char *name,
			struct module *owner, int priority, u32 flags)
{
	int err;

	if (!font || !name)
		return -EINVAL;
	err = cjk_sparse_validate(font->blob, font->size, &font->info);
	if (err)
		return err;

	font->provider.name = name;
	font->provider.ops = &sparse_ops;
	font->provider.owner = owner;
	font->provider.priv = font;
	font->provider.flags = flags | CJK_FONT_UNICODE;
	font->provider.priority = priority;
	return cjk_font_register(&font->provider);
}
EXPORT_SYMBOL_GPL(cjk_sparse_register);

void cjk_sparse_unregister(struct cjk_sparse_font *font)
{
	if (!font)
		return;
	cjk_font_unregister(&font->provider);
}
EXPORT_SYMBOL_GPL(cjk_sparse_unregister);

MODULE_DESCRIPTION("Sparse CJK glyph container decoder");
MODULE_LICENSE("GPL");
