// SPDX-License-Identifier: GPL-2.0
/*
 * Generic CJK glyph provider core.
 *
 * Providers register in a priority-ordered list.  Readers walk the list
 * under RCU, pinning each module with try_module_get() while its glyph
 * is read, so a provider can be unregistered (and its module unloaded)
 * while a lookup is in progress without use-after-free.  Unregister
 * drops the provider from the list, bumps the cache generation and
 * waits for an RCU grace period before returning.
 *
 * A small direct-mapped cache holds only glyphs that fit in 32 bytes
 * (8x16 and 16x16), which keeps cache entries compact and leaves
 * larger bitmaps to the provider.
 */

#include <linux/cjk_font.h>
#include <linux/debugfs.h>
#include <linux/export.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/printk.h>
#include <linux/rcupdate.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#include <linux/string.h>

static LIST_HEAD(cjk_font_providers);
static DEFINE_MUTEX(cjk_font_registry_lock);
static BLOCKING_NOTIFIER_HEAD(cjk_font_chain);

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0

#define CJK_CACHE_MAX_BYTES 32

struct cjk_cache_entry {
	const struct cjk_font_provider *provider;
	u32 glyph_id;
	u32 generation;
	u16 width;
	u16 height;
	u16 pitch;
	u16 size;
	u8 data[CJK_CACHE_MAX_BYTES];
};

static struct cjk_cache_entry cjk_cache[CONFIG_CJK_FONT_CACHE_GLYPHS];
static DEFINE_SPINLOCK(cjk_cache_lock);
static u32 cjk_cache_generation;
static u64 cjk_cache_hits;
static u64 cjk_cache_misses;	/* all three protected by cjk_cache_lock */

static unsigned int cjk_cache_hash(const struct cjk_font_provider *p, u32 id,
				   u16 width, u16 height)
{
	u32 h = ((unsigned long)p >> 4) ^ id ^ ((u32)width << 16) ^ height;

	return h % CONFIG_CJK_FONT_CACHE_GLYPHS;
}

/* Called with cjk_cache_lock held. */
static void cjk_cache_flush_locked(void)
{
	memset(cjk_cache, 0, sizeof(cjk_cache));
	cjk_cache_generation++;
}

static void cjk_cache_flush(void)
{
	spin_lock(&cjk_cache_lock);
	cjk_cache_flush_locked();
	spin_unlock(&cjk_cache_lock);
}

/* On a hit, returns the cached glyph and the current generation. */
static bool cjk_cache_get(const struct cjk_font_provider *p, u32 id,
			  u16 width, u16 height, struct cjk_glyph *glyph,
			  u8 *buf, size_t buf_size, u32 *generation)
{
	struct cjk_cache_entry *e =
		&cjk_cache[cjk_cache_hash(p, id, width, height)];
	bool hit = false;

	spin_lock(&cjk_cache_lock);
	*generation = cjk_cache_generation;
	if (e->generation == cjk_cache_generation && e->provider == p &&
	    e->glyph_id == id && e->width == width && e->height == height &&
	    e->size <= buf_size) {
		memcpy(buf, e->data, e->size);
		glyph->width = e->width;
		glyph->height = e->height;
		glyph->pitch = e->pitch;
		glyph->size = e->size;
		cjk_cache_hits++;
		hit = true;
	} else {
		cjk_cache_misses++;
	}
	spin_unlock(&cjk_cache_lock);
	return hit;
}

/*
 * Insert unless the cache was flushed since the read began: a provider
 * unregistered or re-registered meanwhile must not resurface through a
 * stale entry queued before the flush.
 */
static void cjk_cache_put(const struct cjk_font_provider *p, u32 id,
			  u32 generation, const struct cjk_glyph *glyph,
			  const u8 *buf, u16 width, u16 height)
{
	struct cjk_cache_entry *e =
		&cjk_cache[cjk_cache_hash(p, id, width, height)];

	if (glyph->size > CJK_CACHE_MAX_BYTES)
		return;

	spin_lock(&cjk_cache_lock);
	if (cjk_cache_generation == generation) {
		e->provider = p;
		e->glyph_id = id;
		e->generation = generation;
		e->width = width;
		e->height = height;
		e->pitch = glyph->pitch;
		e->size = glyph->size;
		memcpy(e->data, buf, glyph->size);
	}
	spin_unlock(&cjk_cache_lock);
}

#else

static void cjk_cache_flush(void) { }

#endif /* CONFIG_CJK_FONT_CACHE_GLYPHS */

void cjk_font_flush_cache(void)
{
	cjk_cache_flush();
}
EXPORT_SYMBOL_GPL(cjk_font_flush_cache);

int cjk_font_register_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_register(&cjk_font_chain, nb);
}
EXPORT_SYMBOL_GPL(cjk_font_register_notifier);

int cjk_font_unregister_notifier(struct notifier_block *nb)
{
	return blocking_notifier_chain_unregister(&cjk_font_chain, nb);
}
EXPORT_SYMBOL_GPL(cjk_font_unregister_notifier);

int cjk_font_register(struct cjk_font_provider *p)
{
	struct cjk_font_provider *pos;
	int err = 0;

	if (!p || !p->name || !p->ops || !p->ops->lookup ||
	    !p->ops->read_glyph)
		return -EINVAL;

	mutex_lock(&cjk_font_registry_lock);
	list_for_each_entry(pos, &cjk_font_providers, node) {
		if (pos == p) {
			err = -EBUSY;
			goto out;
		}
	}

	INIT_LIST_HEAD(&p->node);
	list_for_each_entry(pos, &cjk_font_providers, node) {
		if (pos->priority < p->priority)
			break;
	}
	list_add_tail_rcu(&p->node, &pos->node);
	cjk_cache_flush();
out:
	mutex_unlock(&cjk_font_registry_lock);
	if (err)
		return err;

	pr_info("cjk-font: registered provider %s (priority %d)\n",
		p->name, p->priority);
	blocking_notifier_call_chain(&cjk_font_chain, CJK_FONT_REGISTERED, p);
	return 0;
}
EXPORT_SYMBOL_GPL(cjk_font_register);

void cjk_font_unregister(struct cjk_font_provider *p)
{
	if (!p)
		return;

	mutex_lock(&cjk_font_registry_lock);
	list_del_rcu(&p->node);
	cjk_cache_flush();
	mutex_unlock(&cjk_font_registry_lock);

	/* Let in-flight readers finish before the provider may go away. */
	synchronize_rcu();

	pr_info("cjk-font: unregistered provider %s\n", p->name);
	blocking_notifier_call_chain(&cjk_font_chain, CJK_FONT_UNREGISTERED, p);
}
EXPORT_SYMBOL_GPL(cjk_font_unregister);

static int cjk_font_try_provider(struct cjk_font_provider *p,
				 const struct cjk_glyph_request *req,
				 struct cjk_glyph *glyph, u8 *buf,
				 size_t buf_size)
{
	u32 id;
#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	u32 generation = 0;
#endif
	size_t need;
	int ret;

	ret = p->ops->lookup(p->priv, req->unicode, &id);
	if (ret)
		return ret;

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	if (cjk_cache_get(p, id, req->width, req->height, glyph, buf,
			  buf_size, &generation))
		return 0;
#endif

	glyph->data = buf;
	glyph->size = buf_size;

	ret = p->ops->read_glyph(p->priv, id, req, glyph);
	if (ret)
		return ret;

	/*
	 * Enforce the buffer contract before anyone consumes or caches the
	 * bitmap: the provider must fill the caller's buffer, report the
	 * exact size of the pitch x height rectangle and stay within it.
	 */
	need = (size_t)glyph->height * glyph->pitch;
	if (!glyph->width || !glyph->height || !glyph->pitch ||
	    glyph->width != req->width || glyph->height != req->height ||
	    glyph->pitch < DIV_ROUND_UP(glyph->width, 8) ||
	    glyph->size != need || glyph->size > buf_size ||
	    glyph->data != buf)
		return -EIO;

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	cjk_cache_put(p, id, generation, glyph, buf, req->width, req->height);
#endif
	return 0;
}

/*
 * Read a glyph through the provider chain.  Providers are visited in
 * descending priority.  -ENOENT (no such glyph) and -ENOSYS (wrong size)
 * merely mean "not here" and move on to the next provider; any success
 * stops the walk, and every other error aborts it: a real provider
 * failure must not be masked by a lower-priority font.  -EAGAIN is
 * reserved for future deferred glyph sources and no provider returns it
 * yet.
 */
int cjk_font_read_glyph(const struct cjk_glyph_request *req,
			struct cjk_glyph *glyph, u8 *buf, size_t buf_size)
{
	struct cjk_font_provider *p;
	int ret = -ENOENT;

	if (!req || !glyph || !buf || !req->width || !req->height)
		return -EINVAL;
	if ((size_t)DIV_ROUND_UP(req->width, 8) * req->height > buf_size)
		return -EINVAL;

	glyph->data = buf;
	glyph->size = buf_size;

	rcu_read_lock();
	list_for_each_entry_rcu(p, &cjk_font_providers, node) {
		if (!(p->flags & CJK_FONT_NOSLEEP))
			continue;
		if (!try_module_get(p->owner))
			continue;
		ret = cjk_font_try_provider(p, req, glyph, buf, buf_size);
		module_put(p->owner);
		if (!ret)
			break;
		if (ret != -ENOENT && ret != -ENOSYS) {
			pr_warn_ratelimited("cjk-font: provider %s failed (%d)\n",
					    p->name, ret);
			break;
		}
	}
	rcu_read_unlock();

	return ret;
}
EXPORT_SYMBOL_GPL(cjk_font_read_glyph);

#if IS_ENABLED(CONFIG_DEBUG_FS)
static int cjk_font_stats_show(struct seq_file *m, void *v)
{
	struct cjk_font_provider *p;

	seq_printf(m, "providers:\n");
	mutex_lock(&cjk_font_registry_lock);
	list_for_each_entry(p, &cjk_font_providers, node)
		seq_printf(m, "  %-20s priority %d flags 0x%x\n",
			   p->name, p->priority, p->flags);
	mutex_unlock(&cjk_font_registry_lock);

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	{
		u64 hits, misses;

		spin_lock(&cjk_cache_lock);
		hits = cjk_cache_hits;
		misses = cjk_cache_misses;
		spin_unlock(&cjk_cache_lock);
		seq_printf(m, "cache entries: %d\n",
			   CONFIG_CJK_FONT_CACHE_GLYPHS);
		seq_printf(m, "cache hits:    %llu\n", hits);
		seq_printf(m, "cache misses:  %llu\n", misses);
	}
#else
	seq_puts(m, "cache entries: 0 (disabled)\n");
#endif
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(cjk_font_stats);

static int __init cjk_font_debugfs_init(void)
{
	debugfs_create_file("cjk_font", 0444, NULL, NULL,
			    &cjk_font_stats_fops);
	return 0;
}
late_initcall(cjk_font_debugfs_init);
#endif /* CONFIG_DEBUG_FS */

MODULE_DESCRIPTION("Generic CJK glyph provider core");
MODULE_LICENSE("GPL");
