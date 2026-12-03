// SPDX-License-Identifier: GPL-2.0
/*
 * KUnit tests for the sparse CJK glyph container decoder: container
 * validation, coverage lookup, narrow and wide glyph reads and
 * registration through the provider core.
 */

#include <kunit/test.h>
#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/export.h>
#include <linux/minmax.h>
#include <linux/stddef.h>
#include <linux/string.h>

#define TEST_STRIDE		32
#define TEST_GLYPHS		3

#define DIR_OFF			CJK_SPARSE_HEADER_SIZE
#define BITMAP_OFF		(DIR_OFF + CJK_SPARSE_PAGES * 2)
#define GLYPH_OFF		(BITMAP_OFF + TEST_GLYPHS * CJK_SPARSE_SLOT_BYTES)
#define BLOB_SIZE		(GLYPH_OFF + TEST_GLYPHS * TEST_STRIDE)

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

static void mark_bit(u8 *map, unsigned int bit)
{
	map[bit >> 3] |= BIT(bit & 7);
}

static u8 *test_blob(struct kunit *test)
{
	u8 *b = kunit_kzalloc(test, BLOB_SIZE, GFP_KERNEL);
	unsigned int row;

	KUNIT_ASSERT_NOT_NULL(test, b);

	wr32(b, offsetof(struct cjk_sparse_header, magic), CJK_SPARSE_MAGIC);
	wr16(b, offsetof(struct cjk_sparse_header, version),
	     CJK_SPARSE_VERSION);
	wr16(b, offsetof(struct cjk_sparse_header, header_size),
	     CJK_SPARSE_HEADER_SIZE);
	wr16(b, offsetof(struct cjk_sparse_header, width), 16);
	wr16(b, offsetof(struct cjk_sparse_header, height), 16);
	wr32(b, offsetof(struct cjk_sparse_header, page_dir_off), DIR_OFF);
	wr32(b, offsetof(struct cjk_sparse_header, bitmap_off), BITMAP_OFF);
	wr32(b, offsetof(struct cjk_sparse_header, glyph_off), GLYPH_OFF);
	wr32(b, offsetof(struct cjk_sparse_header, glyph_count), TEST_GLYPHS);
	wr32(b, offsetof(struct cjk_sparse_header, total_size), BLOB_SIZE);

	/* Pages 0x30, 0x4e, 0x65 in codepoint order, one slot each. */
	memset(b + DIR_OFF, 0xff, CJK_SPARSE_PAGES * 2);
	wr16(b, DIR_OFF + 0x30 * 2, 0);
	wr16(b, DIR_OFF + 0x4e * 2, 1);
	wr16(b, DIR_OFF + 0x65 * 2, 2);

	/* Coverage: U+30A2 in slot 0, U+4E00 in slot 1, U+65E5 in slot 2. */
	mark_bit(b + BITMAP_OFF + 0 * CJK_SPARSE_SLOT_BYTES, 0xa2);
	mark_bit(b + BITMAP_OFF + 1 * CJK_SPARSE_SLOT_BYTES, 0x00);
	mark_bit(b + BITMAP_OFF + 2 * CJK_SPARSE_SLOT_BYTES, 0xe5);

	/* Wide bitmap: U+4E00 and U+65E5 are wide, U+30A2 is not. */
	mark_bit(b + BITMAP_OFF + 1 * CJK_SPARSE_SLOT_BYTES +
		CJK_SPARSE_PAGE_BYTES, 0x00);
	mark_bit(b + BITMAP_OFF + 2 * CJK_SPARSE_SLOT_BYTES +
		CJK_SPARSE_PAGE_BYTES, 0xe5);

	/* Glyph 0, U+30A2 (narrow): left column 0x10..0x1f, right blank. */
	for (row = 0; row < 16; row++)
		b[GLYPH_OFF + 0 * TEST_STRIDE + row] = 0x10 + row;

	/* Glyph 1, U+4E00 (wide): left 0x80|row, right 0x40|row. */
	for (row = 0; row < 16; row++) {
		b[GLYPH_OFF + 1 * TEST_STRIDE + row] = 0x80 | row;
		b[GLYPH_OFF + 1 * TEST_STRIDE + 16 + row] = 0x40 | row;
	}

	/* Glyph 2, U+65E5 (wide): left 0xa0+(row&15), right 0x0b+row. */
	for (row = 0; row < 16; row++) {
		b[GLYPH_OFF + 2 * TEST_STRIDE + row] = 0xa0 + (row & 15);
		b[GLYPH_OFF + 2 * TEST_STRIDE + 16 + row] = 0x0b + row;
	}

	return b;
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
	u8 *b = test_blob(test);

	KUNIT_ASSERT_EQ(test, 0,
			cjk_sparse_validate(b, BLOB_SIZE, &info));
	KUNIT_EXPECT_EQ(test, 16, info.width);
	KUNIT_EXPECT_EQ(test, 16, info.height);
	KUNIT_EXPECT_EQ(test, TEST_GLYPHS, info.glyph_count);

	/* Bad magic, version and header size. */
	b[0] ^= 0xff;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[0] ^= 0xff;
	b[offsetof(struct cjk_sparse_header, version)] = 2;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[offsetof(struct cjk_sparse_header, version)] = CJK_SPARSE_VERSION;
	b[offsetof(struct cjk_sparse_header, header_size)] = 32;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	b[offsetof(struct cjk_sparse_header, header_size)] =
		CJK_SPARSE_HEADER_SIZE;

	/* Truncated blob and a glyph count that disagrees with coverage. */
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, 1000, &info));
	wr32(b, offsetof(struct cjk_sparse_header, glyph_count),
	     TEST_GLYPHS + 1);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
	wr32(b, offsetof(struct cjk_sparse_header, glyph_count), TEST_GLYPHS);

	/* A wide bit outside the coverage bitmap is a hard error. */
	mark_bit(b + BITMAP_OFF + 1 * CJK_SPARSE_SLOT_BYTES +
		CJK_SPARSE_PAGE_BYTES, 0x01);
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_validate(b, BLOB_SIZE, &info));
}

static void cjk_sparse_read_test(struct kunit *test)
{
	static struct cjk_sparse_font font;
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];
	u16 pitch = 0;

	memset(&font, 0, sizeof(font));
	font.blob = test_blob(test);
	font.size = BLOB_SIZE;
	KUNIT_ASSERT_EQ(test, 0, cjk_sparse_register(&font, "sparse-test",
						     THIS_MODULE, 900,
						     CJK_FONT_NOSLEEP));

	KUNIT_EXPECT_TRUE(test, cjk_sparse_wide(&font, 0x4e00));
	KUNIT_EXPECT_TRUE(test, cjk_sparse_wide(&font, 0x65e5));
	KUNIT_EXPECT_FALSE(test, cjk_sparse_wide(&font, 0x30a2));
	KUNIT_EXPECT_FALSE(test, cjk_sparse_wide(&font, 0x4e01));

	/* Wide U+4E00: both columns, wide rows come from both planes. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x4e00, 16, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 2, pitch);
	KUNIT_EXPECT_EQ(test, 0x80, data[0]);
	KUNIT_EXPECT_EQ(test, 0x40, data[1]);
	KUNIT_EXPECT_EQ(test, 0x85, data[5 * 2]);
	KUNIT_EXPECT_EQ(test, 0x45, data[5 * 2 + 1]);

	/* Narrow U+30A2: left column only, taken from the left half. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x30a2, 8, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 1, pitch);
	KUNIT_EXPECT_EQ(test, 0x10, data[0]);
	KUNIT_EXPECT_EQ(test, 0x1f, data[15]);

	/* Wide U+65E5 sits behind two covered codepoints. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x65e5, 16, 16, data, &pitch));
	KUNIT_EXPECT_EQ(test, 0xa3, data[3 * 2]);
	KUNIT_EXPECT_EQ(test, 0x0e, data[3 * 2 + 1]);

	/* Uncovered codepoint and unsupported height fall through. */
	KUNIT_EXPECT_EQ(test, -ENOENT, read_glyph(0x4e01, 16, 16, data,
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
	u8 *b = test_blob(test);

	/* Registration validates the container first. */
	memset(&font, 0, sizeof(font));
	font.blob = b;
	font.size = BLOB_SIZE;
	b[0] ^= 0xff;
	KUNIT_EXPECT_EQ(test, -EINVAL, cjk_sparse_register(&font,
							   "sparse-bad",
							   THIS_MODULE, 900, 0));
	b[0] ^= 0xff;

	KUNIT_ASSERT_EQ(test, 0,
			cjk_sparse_validate(b, BLOB_SIZE, &info));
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

MODULE_DESCRIPTION("KUnit tests for the sparse CJK font decoder");
MODULE_LICENSE("GPL");
