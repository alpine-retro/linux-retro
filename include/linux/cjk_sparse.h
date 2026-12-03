/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_CJK_SPARSE_H
#define _LINUX_CJK_SPARSE_H

#include <linux/cjk_font.h>
#include <linux/spinlock.h>
#include <linux/types.h>

/*
 * CJKF v1 sparse CJK glyph container.
 *
 * A sparse font blob is a single contiguous byte array (for example a
 * C array included from generated font data) holding only the glyphs
 * a font actually provides.  The authoritative format description
 * lives in the cjktty_fontgen tooling's SPARSE_FORMAT.md; this header
 * is the kernel's reader for it.  The decoder never touches the
 * filesystem or hardware; it validates a blob and registers it as an
 * ordinary glyph provider, so the core treats it like a ROM provider.
 *
 * Layout, all integers little-endian:
 *
 *   struct cjk_sparse_header       64 bytes
 *   license text                   UTF-8, referenced by the header
 *   sparse page directory          one 76-byte entry per present page
 *   glyph data blob                concatenated 1bpp cell bitmaps
 *
 * Only Unicode pages that contain glyphs are stored.  Each directory
 * entry covers 256 consecutive codepoints (cp >> 8), names the page's
 * first glyph inside the data blob and carries a coverage bitmap plus
 * a wide-character bitmap that is a subset of the coverage bitmap.
 * Version 1 only uses the SPARSE_MIXED page type, where both bitmaps
 * are present and entries have a fixed size.
 *
 * Glyph cell data follows the cjktty/bitblit convention: for a narrow
 * cell, all rows of the leftmost 8-pixel column first, then all rows
 * of the next column, and so on up to cell_w/8 column planes; a wide
 * glyph stores its left cell completely, then its right cell.  A
 * request for the narrow width takes the left cell, a request for
 * twice the narrow width takes both cells row by row.
 *
 * Glyphs inside a page are packed in ascending codepoint order with
 * lengths narrow_bytes (narrow) and wide_bytes = 2 * narrow_bytes
 * (wide), so a glyph's position is its page data offset plus
 * narrow_bytes times the number of covered codepoints and wide glyphs
 * below it.
 *
 * The glyph area may optionally be LZ4 compressed in fixed-size
 * blocks (flag CJK_SPARSE_FLAG_LZ4_BLOCKS, set by the cjkfpack.py
 * build-time tool).  Then:
 *
 *   - reserved[0..3] holds the block size as a u32, a power of two
 *     between 512 and 8192; reserved[4..19] must be zero;
 *   - the page data offsets are offsets into the uncompressed glyph
 *     stream (starting at 0) instead of file offsets, and the pages
 *     must tile that stream without gaps;
 *   - a block directory of 7-byte entries immediately follows the
 *     page directory, one entry per block covering the stream in
 *     order: u32 file offset, u16 stored length, u8 flags (bit 0
 *     means the block is stored raw, i.e. it decodes to its own
 *     bytes); a compressed block must be shorter than its
 *     uncompressed size, a raw block exactly equal to it;
 *   - the block directory ends at or before glyph_offset, and the
 *     stored blocks live inside the [glyph_offset, glyph_offset +
 *     glyph_length) area.
 *
 * The reader decodes at most one block at a time into a per-font
 * buffer and serves glyphs crossing a block boundary by walking both.
 */

#define CJK_SPARSE_MAGIC		0x464b4a43	/* "CJKF" */
#define CJK_SPARSE_VERSION		1
#define CJK_SPARSE_HEADER_SIZE		64
#define CJK_SPARSE_PAGE_BYTES		32	/* 256 coverage bits */
#define CJK_SPARSE_PAGE_ENTRY_SIZE	76
#define CJK_SPARSE_PAGE_TYPE_SPARSE_MIXED 6
#define CJK_SPARSE_FLAG_WIDE		0x0001
#define CJK_SPARSE_FLAG_LZ4_BLOCKS	0x0002
#define CJK_SPARSE_BLOCK_ENTRY_SIZE	7
#define CJK_SPARSE_BLOCK_RAW		0x01
#define CJK_SPARSE_MIN_BLOCK_SIZE	512
#define CJK_SPARSE_MAX_BLOCK_SIZE	8192

struct cjk_sparse_header {
	__le32 magic;			/* "CJKF" */
	__le16 version;
	u8 cell_w;			/* narrow cell width in pixels */
	u8 cell_h;			/* cell height in pixels */
	__le16 narrow_bytes;		/* cell_w/8 * cell_h */
	__le16 wide_bytes;		/* 2 * narrow_bytes */
	__le16 flags;			/* CJK_SPARSE_FLAG_* */
	__le16 page_count;
	__le32 dir_offset;
	__le32 glyph_offset;		/* file offset of the glyph blob */
	__le32 glyph_length;
	__le32 license_offset;
	__le32 license_length;
	__le16 baseline;		/* pixels from cell top */
	__le16 em_size;
	__le32 unicode_version;		/* e.g. 0x0f00 for 15.0 */
	u8 reserved[20];
};

struct cjk_sparse_page {
	__le32 page_id;			/* cp >> 8 */
	u8 page_type;			/* CJK_SPARSE_PAGE_TYPE_* */
	u8 reserved[3];
	__le32 data_offset;		/* file offset of the first glyph */
	u8 coverage[CJK_SPARSE_PAGE_BYTES];
	u8 width[CJK_SPARSE_PAGE_BYTES];
};

struct cjk_sparse_info {
	u16 cell_w;
	u16 cell_h;
	u32 glyph_count;
	u32 stream_length;	/* uncompressed glyph area bytes */
	u32 block_size;		/* 0 when the area is stored uncompressed */
};

struct cjk_sparse_font {
	struct cjk_font_provider provider;
	const void *blob;
	size_t size;
	struct cjk_sparse_info info;
	/* LZ4 containers: one decoded block at a time. */
	u8 *block_cache;
	spinlock_t lock;
	u32 block_dir;		/* file offset of the block directory */
	u32 block_count;
	u32 cache_index;	/* block currently held in block_cache */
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
