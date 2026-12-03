// SPDX-License-Identifier: GPL-2.0
/*
 * Generic CJK glyph provider core: default provider selection and a
 * direct-mapped glyph cache.
 */

#include <linux/cjk_font.h>
#include <linux/export.h>
#include <linux/printk.h>
#include <linux/spinlock.h>
#include <linux/string.h>

#define CJK_MAX_PROVIDERS 4

static struct cjk_font_provider *cjk_providers[CJK_MAX_PROVIDERS];
static struct cjk_font_provider *cjk_default;
static DEFINE_SPINLOCK(cjk_lock);

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
struct cjk_cache_entry {
	const struct cjk_font_provider *provider;
	u32 glyph_id;
	bool valid;
	struct cjk_glyph glyph;
};

static struct cjk_cache_entry cjk_cache[CONFIG_CJK_FONT_CACHE_GLYPHS];

static unsigned int cjk_cache_hash(const struct cjk_font_provider *p, u32 id)
{
	u32 h = ((unsigned long)p >> 4) ^ id;

	return h % CONFIG_CJK_FONT_CACHE_GLYPHS;
}

/* Called with cjk_lock held. */
static void cjk_cache_flush_locked(void)
{
	memset(cjk_cache, 0, sizeof(cjk_cache));
}
#else
static void cjk_cache_flush_locked(void) { }
#endif

void cjk_font_flush_cache(void)
{
	unsigned long flags;

	spin_lock_irqsave(&cjk_lock, flags);
	cjk_cache_flush_locked();
	spin_unlock_irqrestore(&cjk_lock, flags);
}
EXPORT_SYMBOL_GPL(cjk_font_flush_cache);

int cjk_font_register(struct cjk_font_provider *p)
{
	unsigned long flags;
	int i, err = 0;

	if (!p || !p->name || !p->ops || !p->ops->lookup ||
	    !p->ops->read_glyph)
		return -EINVAL;

	spin_lock_irqsave(&cjk_lock, flags);
	for (i = 0; i < CJK_MAX_PROVIDERS; i++) {
		if (cjk_providers[i] == p) {
			err = -EBUSY;
			goto out;
		}
	}
	for (i = 0; i < CJK_MAX_PROVIDERS; i++) {
		if (!cjk_providers[i]) {
			cjk_providers[i] = p;
			break;
		}
	}
	if (i == CJK_MAX_PROVIDERS) {
		err = -ENOSPC;
		goto out;
	}
	/* Only non-sleeping providers can be used for console drawing. */
	if (!cjk_default && (p->flags & CJK_FONT_NOSLEEP))
		cjk_default = p;
	cjk_cache_flush_locked();
out:
	spin_unlock_irqrestore(&cjk_lock, flags);
	if (err)
		return err;

	pr_info("cjk-font: registered provider %s\n", p->name);
	return 0;
}
EXPORT_SYMBOL_GPL(cjk_font_register);

void cjk_font_unregister(struct cjk_font_provider *p)
{
	unsigned long flags;
	int i;

	spin_lock_irqsave(&cjk_lock, flags);
	for (i = 0; i < CJK_MAX_PROVIDERS; i++) {
		if (cjk_providers[i] == p) {
			cjk_providers[i] = NULL;
			break;
		}
	}
	if (cjk_default == p) {
		cjk_default = NULL;
		for (i = 0; i < CJK_MAX_PROVIDERS; i++) {
			if (cjk_providers[i] &&
			    (cjk_providers[i]->flags & CJK_FONT_NOSLEEP)) {
				cjk_default = cjk_providers[i];
				break;
			}
		}
	}
	cjk_cache_flush_locked();
	spin_unlock_irqrestore(&cjk_lock, flags);
}
EXPORT_SYMBOL_GPL(cjk_font_unregister);

struct cjk_font_provider *cjk_font_get_default(void)
{
	unsigned long flags;
	struct cjk_font_provider *p;

	spin_lock_irqsave(&cjk_lock, flags);
	p = cjk_default;
	spin_unlock_irqrestore(&cjk_lock, flags);
	return p;
}
EXPORT_SYMBOL_GPL(cjk_font_get_default);

int cjk_font_read_glyph(u32 unicode, struct cjk_glyph *glyph)
{
	struct cjk_font_provider *p;
	u32 id;
	int ret;

	p = cjk_font_get_default();
	if (!p)
		return -ENODEV;

	ret = p->ops->lookup(p->priv, unicode, &id);
	if (ret)
		return ret;

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	{
		struct cjk_cache_entry *e;
		unsigned long flags;
		bool hit = false;

		e = &cjk_cache[cjk_cache_hash(p, id)];
		spin_lock_irqsave(&cjk_lock, flags);
		if (e->valid && e->provider == p && e->glyph_id == id) {
			*glyph = e->glyph;
			hit = true;
		}
		spin_unlock_irqrestore(&cjk_lock, flags);
		if (hit)
			return 0;
	}
#endif

	ret = p->ops->read_glyph(p->priv, id, glyph);
	if (ret)
		return ret;

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	{
		struct cjk_cache_entry *e;
		unsigned long flags;

		e = &cjk_cache[cjk_cache_hash(p, id)];
		spin_lock_irqsave(&cjk_lock, flags);
		e->provider = p;
		e->glyph_id = id;
		e->glyph = *glyph;
		e->valid = true;
		spin_unlock_irqrestore(&cjk_lock, flags);
	}
#endif
	return 0;
}
EXPORT_SYMBOL_GPL(cjk_font_read_glyph);
