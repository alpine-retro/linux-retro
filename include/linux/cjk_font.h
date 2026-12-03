/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_CJK_FONT_H
#define _LINUX_CJK_FONT_H

#include <linux/bits.h>
#include <linux/types.h>

/*
 * Generic CJK glyph provider.
 *
 * Lets the console obtain 8x16/16x16 1bpp glyphs from firmware ROMs
 * (FM-TOWNS KROM, PC-98 CG-ROM) at runtime, without distributing ROM
 * data or keeping a multi-megabyte CJK font resident in RAM.
 *
 * A provider translates a Unicode codepoint into a provider-private
 * glyph id and reads the glyph bitmap.  The core provides the default
 * provider selection and a small direct-mapped glyph cache.
 */

#define CJK_FONT_MAX_GLYPH_BYTES 32

struct cjk_glyph {
	u8 width;	/* 8 or 16 */
	u8 height;	/* 16 */
	u8 pitch;	/* bytes per row: 1 or 2 */
	u8 data[CJK_FONT_MAX_GLYPH_BYTES];	/* 1bpp, MSB first, row-major */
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

struct cjk_font_ops {
	int (*lookup)(void *priv, u32 unicode, u32 *glyph_id);
	int (*read_glyph)(void *priv, u32 glyph_id, struct cjk_glyph *glyph);
};

struct cjk_font_provider {
	const char *name;
	const struct cjk_font_ops *ops;
	void *priv;
	u32 flags;
};

#if IS_ENABLED(CONFIG_CJK_FONT_PROVIDER)

int cjk_font_register(struct cjk_font_provider *p);
void cjk_font_unregister(struct cjk_font_provider *p);
struct cjk_font_provider *cjk_font_get_default(void);
int cjk_font_read_glyph(u32 unicode, struct cjk_glyph *glyph);
void cjk_font_flush_cache(void);

#else

static inline int cjk_font_register(struct cjk_font_provider *p)
{
	return -ENODEV;
}

static inline void cjk_font_unregister(struct cjk_font_provider *p) { }

static inline struct cjk_font_provider *cjk_font_get_default(void)
{
	return NULL;
}

static inline int cjk_font_read_glyph(u32 unicode, struct cjk_glyph *glyph)
{
	return -ENODEV;
}

static inline void cjk_font_flush_cache(void) { }

#endif

#if IS_ENABLED(CONFIG_CJK_JIS0208_MAP)
int cjk_jis0208_lookup(u32 unicode, u16 *jis);
#endif

#endif /* _LINUX_CJK_FONT_H */
