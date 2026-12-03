/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_CJK_SPARSE_H
#define _LINUX_CJK_SPARSE_H

#include <linux/cjk_font.h>
#include <linux/types.h>

/*
 * Sparse CJK glyph container, format v1.
 *
 * A sparse font blob is a single contiguous byte array (for example a
 * C array included from font data) holding only the glyphs a font
 * actually provides.  The decoder never touches the filesystem or
 * hardware; it validates a blob and registers it as an ordinary glyph
 * provider, so the core treats it like a ROM provider.
 *
 * Layout, all integers little-endian:
 *
 *   struct cjk_sparse_header       40 bytes
 *   __le16 page_dir[4352]          256-codepoint page slots
 *   bitmap slots                   64 bytes each: 32-byte coverage
 *                                  bitmap then 32-byte wide bitmap
 *   packed glyph data              32 x height x width/8 bytes each
 *
 * The page directory covers the whole Unicode range (0x000000 to
 * 0x10FFFF, 4352 pages of 256 codepoints).  An entry of 0xFFFF means
 * the page has no glyphs; otherwise it names a bitmap slot.  Bit n of
 * a coverage bitmap marks codepoint page_base + n as present; the
 * wide bitmap is a subset of it and marks codepoints the font draws
 * as wide characters.
 *
 * Glyphs are packed in ascending codepoint order with a fixed stride
 * of height * width/8 bytes: all rows of the leftmost 8-pixel column
 * first, then all rows of the next column (column planes, as in the
 * BMP16 provider).  A glyph request for width/2 takes the left half of
 * the cell and a request for the full width takes all of it.
 *
 * Generators (scripts/cjk) produce the blob; the decoder only
 * validates and serves it, and is deliberately free of compression,
 * scaling and machine-ROM knowledge.
 */

#define CJK_SPARSE_MAGIC		0x46534a43	/* "CJSF" */
#define CJK_SPARSE_VERSION		1
#define CJK_SPARSE_HEADER_SIZE		40
#define CJK_SPARSE_PAGES		0x1100	/* 0x110000 / 256 */
#define CJK_SPARSE_PAGE_BYTES		32	/* 256 coverage bits */
#define CJK_SPARSE_SLOT_BYTES		(2 * CJK_SPARSE_PAGE_BYTES)
#define CJK_SPARSE_NO_SLOT		0xffff

struct cjk_sparse_header {
	__le32 magic;
	__le16 version;
	__le16 header_size;
	__le16 width;		/* full cell width in pixels, multiple of 8 */
	__le16 height;		/* cell height in pixels */
	__le16 flags;		/* must be 0 in v1 */
	__le16 reserved;
	__le32 page_dir_off;
	__le32 bitmap_off;
	__le32 glyph_off;
	__le32 glyph_count;
	__le32 total_size;
	__le32 reserved2;
};

struct cjk_sparse_info {
	u16 width;
	u16 height;
	u32 glyph_count;
};

struct cjk_sparse_font {
	struct cjk_font_provider provider;
	const void *blob;
	size_t size;
	struct cjk_sparse_info info;
};

#if IS_ENABLED(CONFIG_CJK_FONT_SPARSE)

/*
 * Validate a blob and fill @info.  Returns 0 when the header, page
 * directory, bitmaps and glyph area are consistent and lie inside
 * @size, -EINVAL otherwise.
 */
int cjk_sparse_validate(const void *blob, size_t size,
			struct cjk_sparse_info *info);

/*
 * Validate @font->blob and register it as a glyph provider called
 * @name.  The caller owns @font and must set nothing else; @owner is
 * normally THIS_MODULE (NULL when the caller is built in) and @flags
 * are the usual CJK_FONT_* capability bits (CJK_FONT_UNICODE is always
 * set, since the container is Unicode-keyed).
 */
int cjk_sparse_register(struct cjk_sparse_font *font, const char *name,
			struct module *owner, int priority, u32 flags);
void cjk_sparse_unregister(struct cjk_sparse_font *font);

/* Whether the font declares @unicode as a wide character. */
bool cjk_sparse_wide(const struct cjk_sparse_font *font, u32 unicode);

#else

static inline int cjk_sparse_validate(const void *blob, size_t size,
				      struct cjk_sparse_info *info)
{
	return -EINVAL;
}

static inline int cjk_sparse_register(struct cjk_sparse_font *font,
				      const char *name, struct module *owner,
				      int priority, u32 flags)
{
	return -ENODEV;
}

static inline void cjk_sparse_unregister(struct cjk_sparse_font *font) { }

static inline bool cjk_sparse_wide(const struct cjk_sparse_font *font,
				   u32 unicode)
{
	return false;
}

#endif

#endif /* _LINUX_CJK_SPARSE_H */
