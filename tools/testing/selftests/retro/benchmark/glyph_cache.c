// SPDX-License-Identifier: GPL-2.0
/*
 * Compare cache geometries under a working set slightly larger than
 * the cache: unicode-first (C) versus provider-lookup-first (A),
 * folded versus plain hashing, and direct-mapped versus two-way
 * sets.  Each configuration flushes the cache, fills it with one
 * pass and the hit/miss counters are read across the remaining
 * passes.
 *
 * usage: glyph_cache [debugfs-root]
 */
#include "bench.h"

#define NSET 320	/* > 256-entry cache, forces replacement */
#define NPASS 3

static unsigned int set[NSET];

static int measure_config(const char *root, int first, int hash, int ways,
			  double *hit_pct, double *ns_per_glyph)
{
	struct bench_query_result q;
	unsigned long long h0, m0, h1, m1, ns = 0;
	unsigned int pass, i;
	unsigned int nok = 0;
	int ret;

	if (bench_knobs(root, first, hash, ways) < 0)
		return -1;

	h0 = bench_stat(root, "cache hits:");
	m0 = bench_stat(root, "cache misses:");
	for (pass = 0; pass < NPASS; pass++) {
		for (i = 0; i < NSET; i++) {
			ret = bench_query(root, set[i], 16, 16, 1, &q);
			if (ret < 0)
				return -1;
			if (q.ret == 0 && pass) {
				ns += q.ns;
				nok++;
			}
		}
	}
	h1 = bench_stat(root, "cache hits:");
	m1 = bench_stat(root, "cache misses:");

	*hit_pct = (h1 + m1) > (h0 + m0) ?
		(double)(h1 - h0) * 100.0 / (double)((h1 - h0) + (m1 - m0)) : 0;
	*ns_per_glyph = nok ? (double)ns / nok : 0;
	return 0;
}

static int cache_disabled(const char *root)
{
	char path[256], buf[4096];

	if (bench_debugfs(root, "cjk_font", path, sizeof(path)) < 0)
		return 1;
	if (bench_read(path, buf, sizeof(buf)) < 0)
		return 1;
	return strstr(buf, "(disabled)") != NULL;
}

int main(int argc, char **argv)
{
	const char *root = argc > 1 ? argv[1] : DEBUGFS_ROOT;
	struct bench_meta meta;
	struct bench_query_result q;
	double hit, ns;
	unsigned int i;
	int first, hash, ways;

	if (bench_query(root, 0x4e00, 16, 16, 1, &q) < 0) {
		printf("SKIP: cjk_font_query not available\n");
		return KSFT_SKIP;
	}
	if (cache_disabled(root)) {
		printf("SKIP: glyph cache disabled in this build\n");
		return KSFT_SKIP;
	}

	for (i = 0; i < NSET; i++)
		set[i] = 0x4e00 + i;

	bench_meta_init(&meta);
	bench_header();

	for (first = 1; first >= 0; first--) {
		for (hash = 1; hash >= 0; hash--) {
			for (ways = 1; ways <= 2; ways++) {
				char name[64];

				if (measure_config(root, first, hash, ways,
						   &hit, &ns) < 0) {
					printf("SKIP: knobs not writable\n");
					return KSFT_SKIP;
				}
				snprintf(name, sizeof(name),
					 "first=%d-hash=%d-ways=%d",
					 first, hash, ways);
				bench_emit(&meta, "glyph_cache_hit", name,
					   hit, "pct");
				bench_emit(&meta, "glyph_cache_ns", name,
					   ns, "ns/glyph");
			}
		}
	}

	/* Leave the shipping defaults behind. */
	bench_knobs(root, 1, 1, 1);
	bench_flush(root);
	return 0;
}
