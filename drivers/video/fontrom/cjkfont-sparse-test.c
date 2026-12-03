// SPDX-License-Identifier: GPL-2.0
/*
 * KUnit tests for the CJKF v1 sparse glyph container decoder:
 * container validation, coverage lookup, narrow and wide glyph reads
 * and registration through the provider core.
 *
 * The blob below was produced by cjktty_fontgen.py's write_sparse()
 * with four synthetic glyphs (U+30A2 narrow, U+4E00 wide, U+65E0
 * narrow and U+65E5 wide in ascending page order), so the tests also
 * pin the decoder to the serializer's real output:
 *
 *   64-byte header, 33-byte license text, three 76-byte page entries
 *   at offset 97, glyph data at offset 325 (16 + 32 + 48 bytes).
 */

#include <kunit/test.h>
#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/export.h>
#include <linux/minmax.h>
#include <linux/stddef.h>
#include <linux/string.h>

#define LIC_LEN			33
#define DIR_OFF			(CJK_SPARSE_HEADER_SIZE + LIC_LEN)
#define GLYPH_OFF		(DIR_OFF + 3 * CJK_SPARSE_PAGE_ENTRY_SIZE)
#define BLOB_SIZE		(GLYPH_OFF + 96)

#define ENTRY(n)		(DIR_OFF + (n) * CJK_SPARSE_PAGE_ENTRY_SIZE)
#define ENTRY_OFF(n, f)		(ENTRY(n) + offsetof(struct cjk_sparse_page, f))

static const u8 golden_blob[BLOB_SIZE] = {
	0x43, 0x4a, 0x4b, 0x46, 0x01, 0x00, 0x08, 0x10, 0x10, 0x00, 0x20, 0x00,
	0x01, 0x00, 0x03, 0x00, 0x61, 0x00, 0x00, 0x00, 0x45, 0x01, 0x00, 0x00,
	0x60, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x21, 0x00, 0x00, 0x00,
	0x0d, 0x00, 0x10, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x53, 0x50, 0x44, 0x58, 0x2d, 0x4c, 0x69, 0x63,
	0x65, 0x6e, 0x73, 0x65, 0x2d, 0x49, 0x64, 0x65, 0x6e, 0x74, 0x69, 0x66,
	0x69, 0x65, 0x72, 0x3a, 0x20, 0x47, 0x50, 0x4c, 0x2d, 0x32, 0x2e, 0x30,
	0x0a, 0x30, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00, 0x45, 0x01, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x4e, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00,
	0x00, 0x55, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x65, 0x00, 0x00,
	0x00, 0x06, 0x00, 0x00, 0x00, 0x75, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00,
	0x00, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a,
	0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86,
	0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x40, 0x41, 0x42,
	0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e,
	0x4f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a,
	0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6,
	0xa7, 0xa8, 0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf, 0x0b, 0x0c, 0x0d,
	0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
	0x1a,
};

static u8 *blob_copy(struct kunit *test)
{
	u8 *b = kunit_kzalloc(test, BLOB_SIZE, GFP_KERNEL);

	KUNIT_ASSERT_NOT_NULL(test, b);
	memcpy(b, golden_blob, BLOB_SIZE);
	return b;
}

static void wr16(u8 *b, size_t off, u16 v)
{
	b[off] = v;
	b[off + 1] = v >> 8;
}

static void wr32(u8 *b, size_t off, u32 v)
{
	b[off] = v;
	b[off + 1] = v >> 8;
	b[off + 2] = v >> 16;
	b[off + 3] = v >> 24;
}

static int read_glyph(u32 uc, u16 width, u16 height, u8 *data, u16 *pitch)
{
	struct cjk_glyph_request req = {
		.unicode = uc,
		.width = width,
		.height = height,
	};
	u8 buf[CJK_FONT_MAX_GLYPH_BYTES];
	struct cjk_glyph g;
	int ret;

	memset(buf, 0, sizeof(buf));
	ret = cjk_font_read_glyph(&req, &g, buf, sizeof(buf));
	if (!ret) {
		memcpy(data, buf, min_t(size_t, g.size, sizeof(buf)));
		*pitch = g.pitch;
	}
	return ret;
}

static void cjk_sparse_validate_test(struct kunit *test)
{
	struct cjk_sparse_info info;
	u8 *b = blob_copy(test);

	KUNIT_ASSERT_EQ(test, 0, cjk_sparse_validate(b, BLOB_SIZE, &info));
	KUNIT_EXPECT_EQ(test, 8, info.cell_w);
	KUNIT_EXPECT_EQ(test, 16, info.cell_h);
	KUNIT_EXPECT_EQ(test, 4, info.glyph_count);

	/* Bad magic, version and cell geometry. */
	b[0] ^= 0xff;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[0] ^= 0xff;
	b[offsetof(struct cjk_sparse_header, version)] = 2;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[offsetof(struct cjk_sparse_header, version)] = CJK_SPARSE_VERSION;
	b[offsetof(struct cjk_sparse_header, cell_w)] = 7;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[offsetof(struct cjk_sparse_header, cell_w)] = 8;
	wr16(b, offsetof(struct cjk_sparse_header, narrow_bytes), 15);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr16(b, offsetof(struct cjk_sparse_header, narrow_bytes), 16);
	wr16(b, offsetof(struct cjk_sparse_header, wide_bytes), 33);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr16(b, offsetof(struct cjk_sparse_header, wide_bytes), 32);
	wr16(b, offsetof(struct cjk_sparse_header, flags), CJK_SPARSE_FLAG_WIDE | 2);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr16(b, offsetof(struct cjk_sparse_header, flags), CJK_SPARSE_FLAG_WIDE);

	/* Truncated blob, directory overrun and out-of-bounds license. */
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, 200, &info));
	wr16(b, offsetof(struct cjk_sparse_header, page_count), 4);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr16(b, offsetof(struct cjk_sparse_header, page_count), 3);
	wr32(b, offsetof(struct cjk_sparse_header, license_length), 0x1000);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr32(b, offsetof(struct cjk_sparse_header, license_length), LIC_LEN);

	/* Glyph blob length must cover the last page's block. */
	wr32(b, offsetof(struct cjk_sparse_header, glyph_length), 97);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr32(b, offsetof(struct cjk_sparse_header, glyph_length), 96);

	/* Entries must be sorted by page id and use the v1 page type. */
	wr32(b, ENTRY_OFF(1, page_id), 0x66);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr32(b, ENTRY_OFF(1, page_id), 0x4e);
	b[ENTRY_OFF(1, page_type)] = 5;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[ENTRY_OFF(1, page_type)] = CJK_SPARSE_PAGE_TYPE_SPARSE_MIXED;

	/* A wide bit outside the coverage bitmap is a hard error. */
	b[ENTRY_OFF(1, width)] |= 0x02;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[ENTRY_OFF(1, width)] &= ~0x02;

	/* A page block must stay inside the glyph blob. */
	wr32(b, ENTRY_OFF(2, data_offset), GLYPH_OFF + 96);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr32(b, ENTRY_OFF(2, data_offset), GLYPH_OFF + 48);
}

static void cjk_sparse_read_test(struct kunit *test)
{
	static struct cjk_sparse_font font;
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];
	u16 pitch = 0;

	memset(&font, 0, sizeof(font));
	font.blob = golden_blob;
	font.size = BLOB_SIZE;
	KUNIT_ASSERT_EQ(test, 0, cjk_sparse_register(&font, "sparse-test",
						     THIS_MODULE, 900,
						     CJK_FONT_NOSLEEP));

	KUNIT_EXPECT_TRUE(test, cjk_sparse_wide(&font, 0x4e00));
	KUNIT_EXPECT_TRUE(test, cjk_sparse_wide(&font, 0x65e5));
	KUNIT_EXPECT_FALSE(test, cjk_sparse_wide(&font, 0x30a2));
	KUNIT_EXPECT_FALSE(test, cjk_sparse_wide(&font, 0x65e0));
	KUNIT_EXPECT_FALSE(test, cjk_sparse_wide(&font, 0x4e01));

	/* Wide U+4E00: both cells, interleaved from the column planes. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x4e00, 16, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 2, pitch);
	KUNIT_EXPECT_EQ(test, 0x80, data[0]);
	KUNIT_EXPECT_EQ(test, 0x40, data[1]);
	KUNIT_EXPECT_EQ(test, 0x85, data[5 * 2]);
	KUNIT_EXPECT_EQ(test, 0x45, data[5 * 2 + 1]);

	/* Narrow U+30A2: left cell only. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x30a2, 8, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 1, pitch);
	KUNIT_EXPECT_EQ(test, 0x10, data[0]);
	KUNIT_EXPECT_EQ(test, 0x1f, data[15]);

	/* A narrow request for a wide glyph takes its left cell. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x4e00, 8, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 1, pitch);
	KUNIT_EXPECT_EQ(test, 0x80, data[0]);
	KUNIT_EXPECT_EQ(test, 0x8f, data[15]);

	/* A wide request for a narrow glyph falls through. */
	KUNIT_EXPECT_EQ(test, -ENOSYS, read_glyph(0x30a2, 16, 16, data,
						  &pitch));

	/*
	 * U+65E5 sits behind the narrow U+65E0 in the same page, so
	 * the page-local rank of covered codepoints is 1.
	 */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x65e0, 8, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 0x30, data[0]);
	KUNIT_EXPECT_EQ(test, 0x3f, data[15]);
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x65e5, 16, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 0xa3, data[3 * 2]);
	KUNIT_EXPECT_EQ(test, 0x0e, data[3 * 2 + 1]);

	/* Uncovered codepoint and unsupported height fall through. */
	KUNIT_EXPECT_EQ(test, -ENOENT, read_glyph(0x4e01, 16, 16, data,
						  &pitch));
	KUNIT_EXPECT_EQ(test, -ENOENT, read_glyph(0x10000, 16, 16, data,
						  &pitch));
	KUNIT_EXPECT_EQ(test, -ENOSYS, read_glyph(0x4e00, 16, 32, data,
						  &pitch));

	cjk_sparse_unregister(&font);
	KUNIT_EXPECT_EQ(test, -ENOENT, read_glyph(0x4e00, 16, 16, data,
						  &pitch));
}

static void cjk_sparse_register_test(struct kunit *test)
{
	static struct cjk_sparse_font font;
	struct cjk_sparse_info info;
	u8 *b = blob_copy(test);

	/* Registration validates the container first. */
	memset(&font, 0, sizeof(font));
	font.blob = b;
	font.size = BLOB_SIZE;
	b[0] ^= 0xff;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_register(&font,
							   "sparse-bad",
							   THIS_MODULE, 900, 0));
	b[0] ^= 0xff;

	KUNIT_ASSERT_EQ(test, 0, cjk_sparse_validate(b, BLOB_SIZE, &info));
	KUNIT_ASSERT_EQ(test, 0, cjk_sparse_register(&font, "sparse-ok",
						     THIS_MODULE, 900,
						     CJK_FONT_NOSLEEP));
	KUNIT_EXPECT_EQ(test, CJK_FONT_NOSLEEP | CJK_FONT_UNICODE,
			font.provider.flags);
	KUNIT_EXPECT_EQ(test, -EBUSY, cjk_font_register(&font.provider));
	cjk_sparse_unregister(&font);
}

static struct kunit_case cjk_sparse_test_cases[] = {
	KUNIT_CASE(cjk_sparse_validate_test),
	KUNIT_CASE(cjk_sparse_read_test),
	KUNIT_CASE(cjk_sparse_register_test),
	{}
};

static struct kunit_suite cjk_sparse_test_suite = {
	.name = "cjk-font-sparse",
	.test_cases = cjk_sparse_test_cases,
};
kunit_test_suite(cjk_sparse_test_suite);

MODULE_DESCRIPTION("KUnit tests for the CJKF sparse font decoder");
MODULE_LICENSE("GPL");
