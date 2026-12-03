/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_CJK_FONT_H
#define _LINUX_CJK_FONT_H

#include <linux/bits.h>
#include <linux/list.h>
#include <linux/types.h>

/*
 * Generic CJK glyph provider.
 *
 * Lets the console obtain 1bpp CJK bitmap glyphs from firmware ROMs
 * (FM-TOWNS KROM, PC-98 CG-ROM) or loadable font modules at runtime,
 * without distributing ROM data or keeping a multi-megabyte CJK font
 * resident in RAM.
 *
 * Division of labour: the VT stores the true Unicode text, a provider
 * decides which codepoints and sizes its font covers, and the renderer
 * decides how a missing glyph is displayed.  Providers are consulted
 * in descending priority order, so a platform ROM shadows a language
 * font, which shadows a generic Unicode font.
 */

#define CJK_FONT_MAX_GLYPH_BYTES 128	/* 32x32 1bpp */

/*
 * A glyph request.  width/height give the full bitmap wanted: an 8x16
 * console font asks for 8x16 for a narrow character and 16x16 for a
 * wide one.  A provider that cannot produce the requested size returns
 * -ENOSYS so that the next provider in the chain is tried.
 */
struct cjk_glyph_request {
	u32 unicode;
	u16 width;
	u16 height;
	u32 flags;
};

/*
 * A glyph bitmap.  On entry data/size describe the caller-provided
 * buffer; on success the provider fills width/height/pitch and sets
 * size to the number of bytes used.  Bits are 1bpp, MSB leftmost,
 * row-major, pitch bytes per row.  Providers never return pointers
 * into their own storage.
 *
 * The core verifies the contract after read_glyph() returns: width and
 * height must match the request, pitch must cover the width, size must
 * equal pitch * height and fit the buffer, and data must still point at
 * the caller's buffer.  A provider that breaks it gets -EIO and its
 * bitmap is neither returned nor cached.
 */
struct cjk_glyph {
	u16 width;
	u16 height;
	u16 pitch;
	u16 size;
	u8 *data;
};

/* Provider capability bits. */
#define CJK_FONT_DIRECT		BIT(0)	/* glyph memory is directly mapped */
#define CJK_FONT_WINDOWED	BIT(1)	/* access needs bank/window switching */
#define CJK_FONT_NOSLEEP	BIT(2)	/* usable from non-sleeping paths */
#define CJK_FONT_SLEEPABLE	BIT(3)	/* may sleep; not used by fbcon */
#define CJK_FONT_WRITABLE	BIT(4)	/* glyphs can be written (gaiji) */
#define CJK_FONT_UNICODE	BIT(5)	/* lookup() takes a Unicode codepoint */
#define CJK_FONT_LEGACY_MAP	BIT(6)	/* lookup() takes a legacy encoding */

struct cjk_font_provider;
struct module;

struct cjk_font_ops {
	int (*lookup)(void *priv, u32 unicode, u32 *glyph_id);
	int (*read_glyph)(void *priv, u32 glyph_id,
			  const struct cjk_glyph_request *req,
			  struct cjk_glyph *glyph);
};

struct cjk_font_provider {
	const char *name;
	const struct cjk_font_ops *ops;
	struct module *owner;
	void *priv;
	u32 flags;
	int priority;		/* higher is consulted first */
	struct list_head node;
};

/* Provider change events; the data argument is the affected provider. */
enum cjk_font_event {
	CJK_FONT_REGISTERED = 0,
	CJK_FONT_UNREGISTERED,
};

struct notifier_block;

#if IS_ENABLED(CONFIG_CJK_FONT_PROVIDER)

int cjk_font_register(struct cjk_font_provider *p);
void cjk_font_unregister(struct cjk_font_provider *p);

/*
 * Read a glyph through the provider chain.  -ENOENT from lookup() and
 * -ENOSYS from read_glyph() mean "not from me" and fall through to the
 * next provider; any other provider error aborts the walk, is logged
 * and is returned to the caller.  -EAGAIN is reserved for deferred
 * glyph sources and must not be used yet.
 */
int cjk_font_read_glyph(const struct cjk_glyph_request *req,
			struct cjk_glyph *glyph, u8 *buf, size_t buf_size);
int cjk_font_register_notifier(struct notifier_block *nb);
int cjk_font_unregister_notifier(struct notifier_block *nb);
void cjk_font_flush_cache(void);

#else

static inline int cjk_font_register(struct cjk_font_provider *p)
{
	return -ENODEV;
}

static inline void cjk_font_unregister(struct cjk_font_provider *p) { }

static inline int cjk_font_read_glyph(const struct cjk_glyph_request *req,
				     struct cjk_glyph *glyph, u8 *buf,
				     size_t buf_size)
{
	return -ENODEV;
}

static inline int cjk_font_register_notifier(struct notifier_block *nb)
{
	return 0;
}

static inline int cjk_font_unregister_notifier(struct notifier_block *nb)
{
	return 0;
}

static inline void cjk_font_flush_cache(void) { }

#endif

#if IS_ENABLED(CONFIG_CJK_JIS0208_MAP)
int cjk_jis0208_lookup(u32 unicode, u16 *jis);
#endif

#endif /* _LINUX_CJK_FONT_H */
