// SPDX-License-Identifier: GPL-2.0
/*
 * KUnit tests for the CJK glyph provider core: priority-ordered
 * fallback, size negotiation, error semantics, cache invalidation on
 * unregister and the lookup/unregister race.
 */

#include <kunit/test.h>
#include <linux/cjk_font.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/minmax.h>
#include <linux/slab.h>
#include <linux/string.h>

struct test_provider {
	struct cjk_font_provider p;
	u16 width;
	u16 height;
	u8 fill;
	u32 last_lookup;
	int lookup_calls;
	int lookup_err;
	int glyph_err;
	bool bad_size;
};

static int tp_lookup(void *priv, u32 uc, u32 *id)
{
	struct test_provider *t = priv;

	t->last_lookup = uc;
	t->lookup_calls++;
	if (t->lookup_err)
		return t->lookup_err;
	if (uc <= 0xffff) {
		*id = uc;
		return 0;
	}
	return -ENOENT;
}

static int tp_read_glyph(void *priv, u32 id,
			 const struct cjk_glyph_request *req,
			 struct cjk_glyph *g)
{
	struct test_provider *t = priv;
	size_t need;

	if (req->width != t->width || req->height != t->height)
		return -ENOSYS;
	if (t->glyph_err)
		return t->glyph_err;
	need = DIV_ROUND_UP(req->width, 8) * (size_t)req->height;
	if (g->size < need)
		return -ENOSPC;

	memset(g->data, (u8)(t->fill + id), need);
	g->width = req->width;
	g->height = req->height;
	g->pitch = DIV_ROUND_UP(req->width, 8);
	g->size = t->bad_size ? need - 1 : need;
	return 0;
}

static const struct cjk_font_ops tp_ops = {
	.lookup = tp_lookup,
	.read_glyph = tp_read_glyph,
};

static struct test_provider *tp_alloc(const char *name, int priority,
				      u16 width, u16 height, u8 fill)
{
	struct test_provider *t = kzalloc(sizeof(*t), GFP_KERNEL);

	if (!t)
		return NULL;
	t->p.name = name;
	t->p.ops = &tp_ops;
	t->p.priv = t;
	t->p.flags = CJK_FONT_NOSLEEP | CJK_FONT_UNICODE;
	t->p.priority = priority;
	t->width = width;
	t->height = height;
	t->fill = fill;
	return t;
}

static int read_glyph(u32 uc, u16 width, u16 height, u8 *data)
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
	if (!ret)
		memcpy(data, buf, min_t(size_t, g.size, sizeof(buf)));
	return ret;
}

static void cjk_font_priority_test(struct kunit *test)
{
	struct test_provider *a, *b;
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];

	a = tp_alloc("test-16", 1000, 16, 16, 0x10);
	b = tp_alloc("test-32", 1100, 32, 32, 0x20);
	KUNIT_ASSERT_NOT_NULL(test, a);
	KUNIT_ASSERT_NOT_NULL(test, b);
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&a->p));
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&b->p));

	/* Higher priority first: 64 bytes of 'B' from the 32x32 provider,
	 * so the lower-priority provider is not consulted at all. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x42, 32, 32, data));
	KUNIT_EXPECT_EQ(test, 0x20 + 0x42, data[0]);
	KUNIT_EXPECT_EQ(test, 0, a->lookup_calls);
	KUNIT_EXPECT_EQ(test, 1, b->lookup_calls);

	/* 16x16 is rejected by the 32x32 provider and falls through. */
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x43, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0x10 + 0x43, data[0]);
	KUNIT_EXPECT_EQ(test, 1, a->lookup_calls);

	/* No provider covers this codepoint; the full scalar reached
	 * lookup, never a truncated or replaced one. */
	KUNIT_EXPECT_EQ(test, -ENOENT, read_glyph(0x2000b, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0x2000b, b->last_lookup);
	KUNIT_EXPECT_EQ(test, 0x2000b, a->last_lookup);

	cjk_font_unregister(&b->p);
	cjk_font_unregister(&a->p);
	kfree(b);
	kfree(a);
}

static void cjk_font_cache_generation_test(struct kunit *test)
{
	struct test_provider *a;
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];

	a = tp_alloc("cache-a", 1000, 16, 16, 0x30);
	KUNIT_ASSERT_NOT_NULL(test, a);
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&a->p));

	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x44, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0x30 + 0x44, data[0]);

	/* Re-registering at the same priority may reuse the address;
	 * the cache flush on unregister must keep the old glyph out. */
	cjk_font_unregister(&a->p);
	kfree(a);
	a = tp_alloc("cache-b", 1000, 16, 16, 0x50);
	KUNIT_ASSERT_NOT_NULL(test, a);
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&a->p));

	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x44, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0x50 + 0x44, data[0]);

	cjk_font_unregister(&a->p);
	kfree(a);
}

struct race_ctx {
	atomic_t reads;
};

static int race_thread(void *arg)
{
	struct race_ctx *ctx = arg;
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];

	while (!kthread_should_stop()) {
		read_glyph(0x45, 16, 16, data);
		atomic_inc(&ctx->reads);
		cond_resched();
	}
	return 0;
}

static void cjk_font_unregister_race_test(struct kunit *test)
{
	struct test_provider *a;
	struct race_ctx ctx;
	struct task_struct *thread;

	memset(&ctx, 0, sizeof(ctx));
	a = tp_alloc("race", 1000, 16, 16, 0x60);
	KUNIT_ASSERT_NOT_NULL(test, a);
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&a->p));

	thread = kthread_run(race_thread, &ctx, "cjk-font-race");
	KUNIT_ASSERT_NOT_ERR_OR_NULL(test, thread);

	/* Let the reader spin, then unregister and free.  The core must
	 * have waited for in-flight reads before unregister returns. */
	msleep(20);
	cjk_font_unregister(&a->p);
	kfree(a);
	kthread_stop(thread);

	KUNIT_EXPECT_GT(test, atomic_read(&ctx.reads), 0);
}

static void cjk_font_error_semantics_test(struct kunit *test)
{
	struct test_provider *a, *b;
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];

	a = tp_alloc("err-a", 1100, 16, 16, 0x70);
	b = tp_alloc("fallback-b", 1000, 16, 16, 0x80);
	KUNIT_ASSERT_NOT_NULL(test, a);
	KUNIT_ASSERT_NOT_NULL(test, b);
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&a->p));
	KUNIT_ASSERT_EQ(test, 0, cjk_font_register(&b->p));

	/* A hard provider error must not be masked by the fallback. */
	a->lookup_err = -EIO;
	KUNIT_EXPECT_EQ(test, -EIO, read_glyph(0x46, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0, b->lookup_calls);

	/* Once the provider answers again, its glyph wins. */
	a->lookup_err = 0;
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x46, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0x70 + 0x46, data[0]);
	KUNIT_EXPECT_EQ(test, 0, b->lookup_calls);

	/* A size contract violation is a hard error and is not cached. */
	a->bad_size = true;
	KUNIT_EXPECT_EQ(test, -EIO, read_glyph(0x47, 16, 16, data));
	a->bad_size = false;
	KUNIT_ASSERT_EQ(test, 0, read_glyph(0x47, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0x70 + 0x47, data[0]);

	/* read_glyph() errors other than -ENOSYS abort the walk too. */
	a->glyph_err = -EIO;
	KUNIT_EXPECT_EQ(test, -EIO, read_glyph(0x48, 16, 16, data));
	KUNIT_EXPECT_EQ(test, 0, b->lookup_calls);
	a->glyph_err = 0;

	cjk_font_unregister(&b->p);
	cjk_font_unregister(&a->p);
	kfree(b);
	kfree(a);
}

static struct kunit_case cjk_font_test_cases[] = {
	KUNIT_CASE(cjk_font_priority_test),
	KUNIT_CASE(cjk_font_cache_generation_test),
	KUNIT_CASE(cjk_font_unregister_race_test),
	KUNIT_CASE(cjk_font_error_semantics_test),
	{}
};

static struct kunit_suite cjk_font_test_suite = {
	.name = "cjk-font",
	.test_cases = cjk_font_test_cases,
};
kunit_test_suite(cjk_font_test_suite);

MODULE_DESCRIPTION("KUnit tests for the CJK glyph provider core");
MODULE_LICENSE("GPL");
