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
 * A small cache holds only glyphs that fit in 32 bytes (8x16 and
 * 16x16), which keeps entries compact and leaves larger bitmaps to the
 * provider.  Two orderings are supported: by default the cache is keyed
 * by the Unicode codepoint and consulted before any provider is
 * touched, so a redrawn screen resolves each glyph once and then pays
 * only a hash and a copy; the historical ordering (provider lookup
 * first, cache keyed by the provider's glyph id) remains selectable for
 * measurement through the debugfs knobs.
 */

#include <linux/cjk_font.h>
#include <linux/debugfs.h>
#include <linux/export.h>
#include <linux/fs.h>
#include <linux/kstrtox.h>
#include <linux/ktime.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/printk.h>
#include <linux/rcupdate.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/uaccess.h>

static LIST_HEAD(cjk_font_providers);
static DEFINE_MUTEX(cjk_font_registry_lock);
static BLOCKING_NOTIFIER_HEAD(cjk_font_chain);

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0

#define CJK_CACHE_MAX_BYTES 32
#define CJK_CACHE_MAX_WAYS 2

struct cjk_cache_entry {
	const struct cjk_font_provider *provider;
	u32 glyph_id;
	u32 unicode;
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

/*
 * Design knobs, all covered by the lock above.  cache_first selects the
 * lookup order: with it, a hit resolves the request without walking the
 * provider chain; without it, the chain is walked and its glyph id is
 * the cache key, exactly the historical behaviour.  ways builds one way
 * per set out of the same entry budget (two-way halves the number of
 * sets).  folded_hash mixes the key multiplicatively before reducing
 * it; it behaves like a random hash, while the plain xor/modulo hash
 * keeps runs of nearby codepoints collision-free, so plain is the
 * default (QEMU PC-98 measurements: 40% vs 19% hit rate on a 320-glyph
 * console workload with 256 entries).
 */
static bool cjk_cache_first = true;
static unsigned int cjk_cache_ways = 1;
static unsigned int cjk_cache_folded_hash = 0;
static u8 cjk_cache_next[CONFIG_CJK_FONT_CACHE_GLYPHS];

static unsigned int cjk_cache_sets(void)
{
	unsigned int ways = cjk_cache_ways;

	if (ways > CJK_CACHE_MAX_WAYS ||
	    ways > CONFIG_CJK_FONT_CACHE_GLYPHS)
		ways = CJK_CACHE_MAX_WAYS;
	if (ways < 1 || ways > CONFIG_CJK_FONT_CACHE_GLYPHS)
		ways = 1;
	return CONFIG_CJK_FONT_CACHE_GLYPHS / ways;
}

static unsigned int cjk_cache_ways_used(void)
{
	return CONFIG_CJK_FONT_CACHE_GLYPHS / cjk_cache_sets();
}

static unsigned int cjk_cache_hash(u32 key, u16 width, u16 height)
{
	u32 h = key ^ ((u32)width << 16) ^ height;

	if (cjk_cache_folded_hash) {
		h *= 0x9e3779b1u;
		h ^= h >> 16;
	}
	return h % cjk_cache_sets();
}

/* Called with cjk_cache_lock held. */
static void cjk_cache_flush_locked(void)
{
	memset(cjk_cache, 0, sizeof(cjk_cache));
	memset(cjk_cache_next, 0, sizeof(cjk_cache_next));
	cjk_cache_generation++;
}

static void cjk_cache_flush(void)
{
	spin_lock(&cjk_cache_lock);
	cjk_cache_flush_locked();
	spin_unlock(&cjk_cache_lock);
}

static void cjk_cache_copy_out(const struct cjk_cache_entry *e,
			       struct cjk_glyph *glyph, u8 *buf)
{
	memcpy(buf, e->data, e->size);
	glyph->width = e->width;
	glyph->height = e->height;
	glyph->pitch = e->pitch;
	glyph->size = e->size;
}

/*
 * Unicode-keyed lookup: a hit needs no provider at all.  On a miss the
 * current generation is returned so that the subsequent insert cannot
 * resurrect an entry from before a concurrent flush.
 */
static bool cjk_cache_get_unicode(u32 uc, u16 width, u16 height,
				  struct cjk_glyph *glyph, u8 *buf,
				  size_t buf_size, u32 *generation,
				  const struct cjk_font_provider **provider)
{
	unsigned int set;
	bool hit = false;

	spin_lock(&cjk_cache_lock);
	*generation = cjk_cache_generation;
	set = cjk_cache_hash(uc, width, height) * cjk_cache_ways_used();
	for (unsigned int i = 0; i < cjk_cache_ways_used(); i++) {
		struct cjk_cache_entry *e = &cjk_cache[set + i];

		if (e->generation == cjk_cache_generation && e->unicode == uc &&
		    e->width == width && e->height == height &&
		    e->size <= buf_size) {
			cjk_cache_copy_out(e, glyph, buf);
			if (provider)
				*provider = e->provider;
			cjk_cache_hits++;
			hit = true;
			break;
		}
	}
	if (!hit)
		cjk_cache_misses++;
	spin_unlock(&cjk_cache_lock);
	return hit;
}

/* Glyph-id-keyed lookup, the historical ordering. */
static bool cjk_cache_get_id(const struct cjk_font_provider *p, u32 id,
			     u16 width, u16 height, struct cjk_glyph *glyph,
			     u8 *buf, size_t buf_size, u32 *generation)
{
	unsigned int set;
	bool hit = false;

	spin_lock(&cjk_cache_lock);
	*generation = cjk_cache_generation;
	set = cjk_cache_hash(id, width, height) * cjk_cache_ways_used();
	for (unsigned int i = 0; i < cjk_cache_ways_used(); i++) {
		struct cjk_cache_entry *e = &cjk_cache[set + i];

		if (e->generation == cjk_cache_generation && e->provider == p &&
		    e->glyph_id == id && e->width == width &&
		    e->height == height && e->size <= buf_size) {
			cjk_cache_copy_out(e, glyph, buf);
			cjk_cache_hits++;
			hit = true;
			break;
		}
	}
	if (!hit)
		cjk_cache_misses++;
	spin_unlock(&cjk_cache_lock);
	return hit;
}

/*
 * Insert unless the cache was flushed since the read began: a provider
 * unregistered or re-registered meanwhile must not resurface through a
 * stale entry queued before the flush.
 */
static void cjk_cache_put(const struct cjk_font_provider *p, u32 id,
			  u32 unicode, u32 generation,
			  const struct cjk_glyph *glyph, const u8 *buf,
			  u16 width, u16 height)
{
	struct cjk_cache_entry *e;
	unsigned int set;

	if (glyph->size > CJK_CACHE_MAX_BYTES || !unicode)
		return;

	spin_lock(&cjk_cache_lock);
	if (cjk_cache_generation == generation) {
		unsigned int ways = cjk_cache_ways_used();

		set = cjk_cache_hash(cjk_cache_first ? unicode : id, width,
				     height) * ways;
		e = NULL;
		for (unsigned int i = 0; i < ways; i++) {
			if (cjk_cache[set + i].generation !=
			    cjk_cache_generation) {
				e = &cjk_cache[set + i];
				break;
			}
		}
		if (!e) {
			e = &cjk_cache[set + cjk_cache_next[set] % ways];
			cjk_cache_next[set]++;
		}
		e->provider = p;
		e->glyph_id = id;
		e->unicode = unicode;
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
				 size_t buf_size, bool use_id_cache,
				 u32 generation)
{
	u32 id;
	size_t need;
	int ret;

	ret = p->ops->lookup(p->priv, req->unicode, &id);
	if (ret)
		return ret;

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	if (use_id_cache &&
	    cjk_cache_get_id(p, id, req->width, req->height, glyph, buf,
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
	cjk_cache_put(p, id, req->unicode, generation, glyph, buf,
		      req->width, req->height);
#else
	(void)generation;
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
 * yet.  served, when given, receives the provider that answered.
 */
static int cjk_font_read_glyph_full(const struct cjk_glyph_request *req,
				    struct cjk_glyph *glyph, u8 *buf,
				    size_t buf_size,
				    const struct cjk_font_provider **served)
{
	struct cjk_font_provider *p;
	bool use_id_cache = true;
	int ret = -ENOENT;
#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	u32 generation = 0;
#endif

	if (!req || !glyph || !buf || !req->width || !req->height)
		return -EINVAL;
	if ((size_t)DIV_ROUND_UP(req->width, 8) * req->height > buf_size)
		return -EINVAL;

	glyph->data = buf;
	glyph->size = buf_size;

#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	/*
	 * Resolved-glyph cache first: a hit needs neither the provider walk
	 * nor the encoding lookup, only the hash and the copy.  The
	 * generation captured here (hit or miss) stamps the insert.
	 */
	if (cjk_cache_first) {
		if (req->unicode &&
		    cjk_cache_get_unicode(req->unicode, req->width,
					  req->height, glyph, buf, buf_size,
					  &generation, served))
			return 0;
		use_id_cache = false;
	}
#else
	(void)use_id_cache;
#endif

	rcu_read_lock();
	list_for_each_entry_rcu(p, &cjk_font_providers, node) {
		if (!(p->flags & CJK_FONT_NOSLEEP))
			continue;
		if (!try_module_get(p->owner))
			continue;
#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
		ret = cjk_font_try_provider(p, req, glyph, buf, buf_size,
					    use_id_cache, generation);
#else
		ret = cjk_font_try_provider(p, req, glyph, buf, buf_size,
					    use_id_cache, 0);
#endif
		module_put(p->owner);
		if (!ret) {
			if (served)
				*served = p;
			break;
		}
		if (ret != -ENOENT && ret != -ENOSYS) {
			pr_warn_ratelimited("cjk-font: provider %s failed (%d)\n",
					    p->name, ret);
			break;
		}
	}
	rcu_read_unlock();

	return ret;
}

int cjk_font_read_glyph(const struct cjk_glyph_request *req,
			struct cjk_glyph *glyph, u8 *buf, size_t buf_size)
{
	return cjk_font_read_glyph_full(req, glyph, buf, buf_size, NULL);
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
		seq_printf(m, "cache ways:    %u\n", cjk_cache_ways_used());
		seq_printf(m, "cache order:   %s\n",
			   cjk_cache_first ? "unicode-first" : "lookup-first");
		seq_printf(m, "cache hash:    %s\n",
			   cjk_cache_folded_hash ? "folded" : "plain");
		seq_printf(m, "cache hits:    %llu\n", hits);
		seq_printf(m, "cache misses:  %llu\n", misses);
	}
#else
	seq_puts(m, "cache entries: 0 (disabled)\n");
#endif
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(cjk_font_stats);

/*
 * Runtime experiment knobs for the cache design comparison.  Write
 * "first=0|1 hash=0|1 ways=1|2" (any subset, space separated); every
 * change flushes the cache so that runs start from the same state.
 */
static ssize_t cjk_font_knobs_write(struct file *f, const char __user *ubuf,
				    size_t len, loff_t *ppos)
{
	char cmd[64];
	char *tok, *next;
	bool first = false, folded = false;
	unsigned int ways = 1;
	bool changed_first = false, changed_hash = false, changed_ways = false;

	if (len == 0 || len >= sizeof(cmd))
		return -EINVAL;
	if (copy_from_user(cmd, ubuf, len))
		return -EFAULT;
	cmd[len] = '\0';

	tok = strstrip(cmd);
	while (tok && *tok) {
		next = strchr(tok, ' ');
		if (next)
			*next++ = '\0';

		if (!strncmp(tok, "first=", 6)) {
			if (kstrtobool(tok + 6, &first) < 0)
				return -EINVAL;
			changed_first = true;
		} else if (!strncmp(tok, "hash=", 5)) {
			unsigned int v;

			if (kstrtouint(tok + 5, 0, &v) < 0 || v > 1)
				return -EINVAL;
			folded = v;
			changed_hash = true;
		} else if (!strncmp(tok, "ways=", 5)) {
			if (kstrtouint(tok + 5, 0, &ways) < 0 || !ways ||
			    ways > CJK_CACHE_MAX_WAYS)
				return -EINVAL;
			changed_ways = true;
		} else {
			return -EINVAL;
		}
		tok = next;
	}

	spin_lock(&cjk_cache_lock);
	if (changed_first)
		cjk_cache_first = first;
	if (changed_hash)
		cjk_cache_folded_hash = folded;
	if (changed_ways)
		cjk_cache_ways = ways;
	cjk_cache_flush_locked();
	spin_unlock(&cjk_cache_lock);
	return len;
}

static ssize_t cjk_font_knobs_read(struct file *f, char __user *ubuf,
				   size_t len, loff_t *ppos)
{
	char buf[96];
	int n;

	if (*ppos)
		return 0;
	spin_lock(&cjk_cache_lock);
	n = scnprintf(buf, sizeof(buf), "first=%u hash=%u ways=%u\n",
		      cjk_cache_first, cjk_cache_folded_hash,
		      cjk_cache_ways_used());
	spin_unlock(&cjk_cache_lock);
	return simple_read_from_buffer(ubuf, len, ppos, buf, n);
}

static const struct file_operations cjk_font_knobs_fops = {
	.read = cjk_font_knobs_read,
	.write = cjk_font_knobs_write,
	.llseek = default_llseek,
};

/*
 * Query hook: resolve one codepoint (optionally repeated) through the
 * provider chain and report the outcome, the serving provider, the
 * elapsed time and a checksum of the bitmap.  The selftests and the
 * microbenchmarks use it to exercise and compare the lookup paths
 * directly; the console itself never reads this file.
 *
 *   echo "0x4e2d 16 16 1000" > cjk_font_query   # 1000 reads
 *   cat cjk_font_query
 *   echo flush > cjk_font_query                 # drop cached glyphs
 */
struct cjk_font_probe {
	u32 unicode;
	u32 width;
	u32 height;
	u32 count;
	s64 ns;
	int ret;
	u32 size;
	u32 sum;
	char provider[24];
	bool valid;
};

static struct cjk_font_probe cjk_font_last;
static DEFINE_MUTEX(cjk_font_query_lock);

static u32 cjk_font_sum(const u8 *p, unsigned int n)
{
	u32 s = 0x811c9dc5;

	while (n--) {
		s ^= *p++;
		s *= 16777619;
	}
	return s;
}

static ssize_t cjk_font_query_write(struct file *f, const char __user *ubuf,
				    size_t len, loff_t *ppos)
{
	char cmd[80];
	char *tok, *next;
	struct cjk_glyph_request req;
	const struct cjk_font_provider *served = NULL;
	struct cjk_glyph g;
	u32 v[4] = { 0, 0, 0, 1 };
	unsigned int nv = 0;
	ktime_t t0, t1;
	u8 buf[CJK_FONT_MAX_GLYPH_BYTES];
	u32 count, i;
	int ret = 0;

	if (len == 0 || len >= sizeof(cmd))
		return -EINVAL;
	if (copy_from_user(cmd, ubuf, len))
		return -EFAULT;
	cmd[len] = '\0';

	if (cmd[0] == 'f' || cmd[0] == 'F') {
		cjk_cache_flush();
		return len;
	}

	tok = strstrip(cmd);
	while (tok && *tok && nv < 4) {
		next = strchr(tok, ' ');
		if (next)
			*next++ = '\0';
		if (kstrtouint(tok, 0, &v[nv]) < 0)
			return -EINVAL;
		nv++;
		tok = next;
	}
	if (tok && *tok)
		return -EINVAL;
	if (nv < 3)
		return -EINVAL;
	req.unicode = v[0];
	req.width = v[1];
	req.height = v[2];
	req.flags = 0;
	count = nv >= 4 ? v[3] : 1;
	if (!count || count > 1000000 || !req.width || !req.height ||
	    (size_t)DIV_ROUND_UP(req.width, 8) * req.height > sizeof(buf))
		return -EINVAL;

	mutex_lock(&cjk_font_query_lock);
	memset(&g, 0, sizeof(g));
	memset(buf, 0, sizeof(buf));
	t0 = ktime_get();
	for (i = 0; i < count; i++) {
		g.data = buf;
		g.size = sizeof(buf);
		ret = cjk_font_read_glyph_full(&req, &g, buf, sizeof(buf),
					       &served);
		if (ret)
			break;
	}
	t1 = ktime_get();

	cjk_font_last.unicode = req.unicode;
	cjk_font_last.width = req.width;
	cjk_font_last.height = req.height;
	cjk_font_last.count = i;
	cjk_font_last.ns = ktime_to_ns(ktime_sub(t1, t0));
	cjk_font_last.ret = ret;
	cjk_font_last.size = ret ? 0 : g.size;
	cjk_font_last.sum = ret ? 0 : cjk_font_sum(buf, g.size);
	strscpy(cjk_font_last.provider,
		ret || !served ? "" : served->name,
		sizeof(cjk_font_last.provider));
	cjk_font_last.valid = true;
	mutex_unlock(&cjk_font_query_lock);
	return len;
}

static ssize_t cjk_font_query_read(struct file *f, char __user *ubuf,
				   size_t len, loff_t *ppos)
{
	char buf[160];
	int n;

	if (*ppos)
		return 0;
	mutex_lock(&cjk_font_query_lock);
	if (!cjk_font_last.valid) {
		mutex_unlock(&cjk_font_query_lock);
		return 0;
	}
	n = scnprintf(buf, sizeof(buf),
		      "uc=%#x %ux%u n=%u ret=%d size=%u provider=%s sum=%08x ns=%lld\n",
		      cjk_font_last.unicode, cjk_font_last.width,
		      cjk_font_last.height, cjk_font_last.count,
		      cjk_font_last.ret, cjk_font_last.size,
		      cjk_font_last.provider, cjk_font_last.sum,
		      cjk_font_last.ns);
	mutex_unlock(&cjk_font_query_lock);
	return simple_read_from_buffer(ubuf, len, ppos, buf, n);
}

static const struct file_operations cjk_font_query_fops = {
	.read = cjk_font_query_read,
	.write = cjk_font_query_write,
	.llseek = default_llseek,
};

static int __init cjk_font_debugfs_init(void)
{
	debugfs_create_file("cjk_font", 0444, NULL, NULL,
			    &cjk_font_stats_fops);
#if CONFIG_CJK_FONT_CACHE_GLYPHS > 0
	debugfs_create_file("cjk_font_knobs", 0600, NULL, NULL,
			    &cjk_font_knobs_fops);
#endif
	debugfs_create_file("cjk_font_query", 0600, NULL, NULL,
			    &cjk_font_query_fops);
	return 0;
}
late_initcall(cjk_font_debugfs_init);
#endif /* CONFIG_DEBUG_FS */

MODULE_DESCRIPTION("Generic CJK glyph provider core");
MODULE_LICENSE("GPL");
