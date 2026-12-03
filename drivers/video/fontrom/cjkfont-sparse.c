// SPDX-License-Identifier: GPL-2.0
/*
 * CJKF v1 sparse CJK glyph container decoder.
 *
 * Validates a font blob laid out as described in <linux/cjk_sparse.h>
 * and registers it as a glyph provider.  The decoder knows nothing
 * about scaling or where the glyphs came from: font modules wrap
 * their data in the container and hand it over, and the provider core
 * treats the result like any other provider.
 *
 * Only pages with glyphs are stored, as a directory of SPARSE_MIXED
 * entries sorted by page id.  A lookup binary-searches the page, then
 * tests the coverage bit; a read counts the covered codepoints and
 * wide glyphs below the requested one inside its page to find the
 * bitmap.  With the core's glyph cache in front, that short rank scan
 * runs once per glyph and screen.
 *
 * Containers with CJK_SPARSE_FLAG_LZ4_BLOCKS store the glyph area as
 * LZ4 blocks (build-time compressed, possibly raw for incompressible
 * blocks).  A read keeps one decoded block in a per-font buffer under
 * a spinlock, so the decoder stays usable from atomic console paths;
 * glyphs crossing a block boundary are assembled from both blocks.
 */

#include <linux/bitops.h>
#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/errno.h>
#include <linux/export.h>
#include <linux/log2.h>
#include <linux/lz4.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/stddef.h>
#include <linux/unaligned.h>

#define SPARSE_OFF(f)	offsetof(struct cjk_sparse_header, f)
#define PAGE_OFF(f)	offsetof(struct cjk_sparse_page, f)

static u16 sparse_u16(const void *p, size_t off)
{
	return get_unaligned_le16((const u8 *)p + off);
}

static u32 sparse_u32(const void *p, size_t off)
{
	return get_unaligned_le32((const u8 *)p + off);
}

/* Number of set bits below @bit in a 256-bit bitmap. */
static u32 sparse_rank(const u8 *map, u32 bit)
{
	u32 rank = 0;
	u32 i;

	for (i = 0; i < (bit >> 3); i++)
		rank += hweight8(map[i]);
	rank += hweight8(map[bit >> 3] & (BIT(bit & 7) - 1));
	return rank;
}

/* Decode one LZ4 block into the font's block cache. */
static int sparse_block_load(struct cjk_sparse_font *font, u32 index,
			     u32 blen)
{
	const u8 *p = font->blob;
	u32 ent = font->block_dir + index * CJK_SPARSE_BLOCK_ENTRY_SIZE;
	u32 bsize = font->info.block_size;
	u32 expect = min(bsize, font->info.stream_length - index * bsize);
	u32 boff = sparse_u32(p, ent);
	int n;

	n = LZ4_decompress_safe(p + boff, font->block_cache, blen, expect);
	if (n < 0 || n != expect)
		return -EIO;
	font->cache_index = index;
	return 0;
}

/*
 * Copy bytes out of the glyph stream.  With a compressed container
 * @off is an offset into the uncompressed stream, otherwise it is the
 * file offset stored in the page directory.
 */
static int sparse_stream_read(struct cjk_sparse_font *font, u32 off,
			      u32 len, u8 *dst)
{
	const u8 *p = font->blob;
	u32 bsize = font->info.block_size;
	unsigned long irqflags;
	int ret = 0;

	if (!bsize) {
		memcpy(dst, p + off, len);
		return 0;
	}

	spin_lock_irqsave(&font->lock, irqflags);
	while (len) {
		u32 index = off / bsize;
		u32 within = off - index * bsize;
		u32 n = min(bsize - within, len);
		u32 ent = font->block_dir + index * CJK_SPARSE_BLOCK_ENTRY_SIZE;

		if (p[ent + 6] & CJK_SPARSE_BLOCK_RAW) {
			memcpy(dst, p + sparse_u32(p, ent) + within, n);
		} else {
			if (font->cache_index != index) {
				ret = sparse_block_load(font, index,
							sparse_u16(p, ent + 4));
				if (ret)
					break;
			}
			memcpy(dst, font->block_cache + within, n);
		}
		dst += n;
		off += n;
		len -= n;
	}
	spin_unlock_irqrestore(&font->lock, irqflags);
	return ret;
}

/*
 * Find the directory entry of @unicode's page.  Returns 0 and the
 * entry's offset on success, -ENOENT when the page is not stored.
 */
static int sparse_page(const struct cjk_sparse_font *font, u32 unicode,
		       u32 *entry)
{
	const u8 *p = font->blob;
	u32 dir = sparse_u32(p, SPARSE_OFF(dir_offset));
	u32 page = unicode >> 8;
	u32 lo = 0;
	u32 hi = sparse_u16(p, SPARSE_OFF(page_count));

	while (lo < hi) {
		u32 mid = lo + (hi - lo) / 2;
		u32 off = dir + mid * CJK_SPARSE_PAGE_ENTRY_SIZE;
		u32 id = sparse_u32(p, off);

		if (id == page) {
			*entry = off;
			return 0;
		}
		if (id < page)
			lo = mid + 1;
		else
			hi = mid;
	}
	return -ENOENT;
}

static int sparse_lookup(void *priv, u32 unicode, u32 *glyph_id)
{
	struct cjk_sparse_font *font = priv;
	const u8 *map;
	u32 entry;
	u32 idx;

	if (unicode > 0x10ffff)
		return -ENOENT;
	if (sparse_page(font, unicode, &entry))
		return -ENOENT;
	map = font->blob + entry + PAGE_OFF(coverage);
	idx = unicode & 0xff;
	if (!(map[idx >> 3] & BIT(idx & 7)))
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
	const u8 *cov, *wbm;
	u8 src[CJK_FONT_MAX_GLYPH_BYTES];
	u32 entry, pitch, src_off, rank;
	u32 idx, col, row;
	bool wide;
	int ret;

	if (req->height != info->cell_h)
		return -ENOSYS;
	if (sparse_page(font, glyph_id, &entry))
		return -ENOENT;
	idx = glyph_id & 0xff;
	cov = p + entry + PAGE_OFF(coverage);
	wbm = p + entry + PAGE_OFF(width);
	if (!(cov[idx >> 3] & BIT(idx & 7)))
		return -ENOENT;
	wide = wbm[idx >> 3] & BIT(idx & 7);

	if (req->width == info->cell_w) {
		pitch = info->cell_w / 8;
	} else if (wide && req->width == info->cell_w * 2) {
		pitch = info->cell_w / 4;
	} else {
		return -ENOSYS;
	}
	if (pitch * req->height > glyph->size)
		return -ENOSYS;

	rank = sparse_rank(cov, idx) + sparse_rank(wbm, idx);
	src_off = sparse_u32(p, entry + PAGE_OFF(data_offset)) +
		  rank * (info->cell_w / 8) * info->cell_h;
	ret = sparse_stream_read(font, src_off, pitch * req->height, src);
	if (ret)
		return ret;
	for (col = 0; col < pitch; col++)
		for (row = 0; row < req->height; row++)
			glyph->data[row * pitch + col] =
				src[col * info->cell_h + row];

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
	u32 dir_off, glyph_off, glyph_len, lic_off, lic_len;
	u32 pages, page, prev_page, glyphs = 0, prev_end, flags;
	u32 cell_w, cell_h, narrow;
	u32 entry, data, i, count, wid, j;
	u32 block_size = 0, nblocks = 0, block_dir = 0, stream_end = 0;
	u32 block_end;
	u16 width, height;
	bool lz4;

	BUILD_BUG_ON(sizeof(struct cjk_sparse_header) != CJK_SPARSE_HEADER_SIZE);
	BUILD_BUG_ON(sizeof(struct cjk_sparse_page) != CJK_SPARSE_PAGE_ENTRY_SIZE);

	if (!blob || !info || size < CJK_SPARSE_HEADER_SIZE)
		return -EINVAL;
	if (sparse_u32(p, SPARSE_OFF(magic)) != CJK_SPARSE_MAGIC ||
	    sparse_u16(p, SPARSE_OFF(version)) != CJK_SPARSE_VERSION)
		return -EINVAL;

	width = p[SPARSE_OFF(cell_w)];
	height = p[SPARSE_OFF(cell_h)];
	if (width < 8 || width > 128 || width % 8 || !height || height > 64)
		return -EINVAL;
	cell_w = width;
	cell_h = height;
	narrow = (cell_w / 8) * cell_h;

	flags = sparse_u16(p, SPARSE_OFF(flags));
	if (sparse_u16(p, SPARSE_OFF(narrow_bytes)) != narrow ||
	    sparse_u16(p, SPARSE_OFF(wide_bytes)) != 2 * narrow ||
	    2 * narrow > CJK_FONT_MAX_GLYPH_BYTES ||
	    flags & ~(CJK_SPARSE_FLAG_WIDE | CJK_SPARSE_FLAG_LZ4_BLOCKS))
		return -EINVAL;

	lz4 = flags & CJK_SPARSE_FLAG_LZ4_BLOCKS;
	if (lz4) {
		block_size = sparse_u32(p, SPARSE_OFF(reserved));
		if (block_size < CJK_SPARSE_MIN_BLOCK_SIZE ||
		    block_size > CJK_SPARSE_MAX_BLOCK_SIZE ||
		    !is_power_of_2(block_size))
			return -EINVAL;
		for (j = 4; j < 20; j++) {
			if (p[SPARSE_OFF(reserved) + j])
				return -EINVAL;
		}
	}

	pages = sparse_u16(p, SPARSE_OFF(page_count));
	dir_off = sparse_u32(p, SPARSE_OFF(dir_offset));
	glyph_off = sparse_u32(p, SPARSE_OFF(glyph_offset));
	glyph_len = sparse_u32(p, SPARSE_OFF(glyph_length));
	lic_off = sparse_u32(p, SPARSE_OFF(license_offset));
	lic_len = sparse_u32(p, SPARSE_OFF(license_length));

	if (dir_off < CJK_SPARSE_HEADER_SIZE ||
	    (u64)dir_off + (u64)pages * CJK_SPARSE_PAGE_ENTRY_SIZE > size ||
	    glyph_off < (u64)dir_off + (u64)pages * CJK_SPARSE_PAGE_ENTRY_SIZE ||
	    (u64)glyph_off + glyph_len > size ||
	    lic_off < CJK_SPARSE_HEADER_SIZE ||
	    (u64)lic_off + lic_len > size)
		return -EINVAL;

	prev_end = lz4 ? 0 : glyph_off;
	prev_page = 0;
	for (i = 0; i < pages; i++) {
		const u8 *cov, *wbm;

		entry = dir_off + i * CJK_SPARSE_PAGE_ENTRY_SIZE;
		page = sparse_u32(p, entry + PAGE_OFF(page_id));
		if (page > 0x10ff || (i && page <= prev_page))
			return -EINVAL;
		prev_page = page;
		if (p[entry + PAGE_OFF(page_type)] !=
		    CJK_SPARSE_PAGE_TYPE_SPARSE_MIXED)
			return -EINVAL;

		cov = p + entry + PAGE_OFF(coverage);
		wbm = p + entry + PAGE_OFF(width);
		count = 0;
		wid = 0;
		for (j = 0; j < CJK_SPARSE_PAGE_BYTES; j++) {
			if (wbm[j] & ~cov[j])
				return -EINVAL;
			count += hweight8(cov[j]);
			wid += hweight8(wbm[j]);
		}

		data = sparse_u32(p, entry + PAGE_OFF(data_offset));
		if (lz4) {
			/* Compressed pages tile the stream from zero. */
			if (data != prev_end)
				return -EINVAL;
		} else if (data < prev_end ||
			   (u64)data + (u64)(count + wid) * narrow >
			   (u64)glyph_off + glyph_len) {
			return -EINVAL;
		}
		prev_end = data + (count + wid) * narrow;
		glyphs += count;
	}
	stream_end = lz4 ? prev_end : glyph_len;

	if (lz4) {
		block_dir = dir_off + pages * CJK_SPARSE_PAGE_ENTRY_SIZE;
		nblocks = DIV_ROUND_UP(stream_end, block_size);
		if ((u64)block_dir + (u64)nblocks * CJK_SPARSE_BLOCK_ENTRY_SIZE >
		    glyph_off)
			return -EINVAL;
		block_end = glyph_off;
		for (i = 0; i < nblocks; i++) {
			u32 ent = block_dir + i * CJK_SPARSE_BLOCK_ENTRY_SIZE;
			u32 boff = sparse_u32(p, ent);
			u32 blen = sparse_u16(p, ent + 4);
			u32 expect = min(block_size,
					 stream_end - i * block_size);

			if (p[ent + 6] & ~CJK_SPARSE_BLOCK_RAW || !blen)
				return -EINVAL;
			if (boff < block_end ||
			    (u64)boff + blen > (u64)glyph_off + glyph_len)
				return -EINVAL;
			if (p[ent + 6] & CJK_SPARSE_BLOCK_RAW) {
				if (blen != expect)
					return -EINVAL;
			} else if (blen >= expect) {
				return -EINVAL;
			}
			block_end = boff + blen;
		}
	}

	info->cell_w = cell_w;
	info->cell_h = cell_h;
	info->glyph_count = glyphs;
	info->stream_length = stream_end;
	info->block_size = block_size;
	return 0;
}
EXPORT_SYMBOL_GPL(cjk_sparse_validate);

bool cjk_sparse_wide(const struct cjk_sparse_font *font, u32 unicode)
{
	const u8 *p = font->blob;
	const u8 *map;
	u32 entry;
	u32 idx;

	if (unicode > 0x10ffff || sparse_page(font, unicode, &entry))
		return false;
	map = p + entry + PAGE_OFF(coverage);
	idx = unicode & 0xff;
	if (!(map[idx >> 3] & BIT(idx & 7)))
		return false;
	return p[entry + PAGE_OFF(width) + (idx >> 3)] & BIT(idx & 7);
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

	if (font->info.block_size) {
		spin_lock_init(&font->lock);
		font->block_cache = kmalloc(font->info.block_size, GFP_KERNEL);
		if (!font->block_cache)
			return -ENOMEM;
		font->block_dir = sparse_u32(font->blob,
					     SPARSE_OFF(dir_offset)) +
				  sparse_u16(font->blob,
					     SPARSE_OFF(page_count)) *
				  CJK_SPARSE_PAGE_ENTRY_SIZE;
		font->block_count = DIV_ROUND_UP(font->info.stream_length,
						 font->info.block_size);
		font->cache_index = (u32)-1;
	}

	font->provider.name = name;
	font->provider.ops = &sparse_ops;
	font->provider.owner = owner;
	font->provider.priv = font;
	font->provider.flags = flags | CJK_FONT_UNICODE;
	font->provider.priority = priority;
	err = cjk_font_register(&font->provider);
	if (err) {
		kfree(font->block_cache);
		font->block_cache = NULL;
	}
	return err;
}
EXPORT_SYMBOL_GPL(cjk_sparse_register);

void cjk_sparse_unregister(struct cjk_sparse_font *font)
{
	if (!font)
		return;
	cjk_font_unregister(&font->provider);
	kfree(font->block_cache);
	font->block_cache = NULL;
}
EXPORT_SYMBOL_GPL(cjk_sparse_unregister);

MODULE_DESCRIPTION("CJKF sparse CJK glyph container decoder");
MODULE_LICENSE("GPL");
