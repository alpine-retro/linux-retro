// SPDX-License-Identifier: GPL-2.0
/*
 * Measure single-glyph resolution cost through the provider walk:
 * cold reads (cache flushed, one read per glyph) versus warm reads
 * (glyphs already resolved and cached).  Time is taken in the kernel
 * around the glyph read itself.
 *
 * usage: glyph_lookup [debugfs-root]
 */
#include "bench.h"

#define NCOLD 96
#define NWARM 64
#define WARM_PASSES 4

int main(int argc, char **argv)
{
	const char *root = argc > 1 ? argv[1] : DEBUGFS_ROOT;
	struct bench_meta meta;
	struct bench_query_result q;
	unsigned long long total;
	unsigned int i, pass;
	unsigned int ok = 0;
	int ret;

	bench_meta_init(&meta);
	if (bench_query(root, 0x4e2d, 16, 16, 1, &q) < 0) {
		printf("SKIP: cjk_font_query not available\n");
		return KSFT_SKIP;
	}
	bench_header();

	/* Cold: one flush, then first touch of each glyph. */
	bench_flush(root);
	total = 0;
	ok = 0;
	for (i = 0; i < NCOLD; i++) {
		ret = bench_query(root, 0x4e00 + i, 16, 16, 1, &q);
		if (ret == 0 && q.ret == 0) {
			total += q.ns;
			ok++;
		}
	}
	bench_emit(&meta, "glyph_lookup", "cold", ok ?
		   (double)total / ok : 0.0, "ns/glyph");
	printf("# cold: %u/%u glyphs resolved\n", ok, NCOLD);

	/* Warm: prime the cache, then repeated passes. */
	total = 0;
	ok = 0;
	for (pass = 0; pass < WARM_PASSES; pass++) {
		for (i = 0; i < NWARM; i++) {
			ret = bench_query(root, 0x4e00 + i, 16, 16, 1, &q);
			if (ret == 0 && q.ret == 0 && pass) {
				total += q.ns;
				ok++;
			}
		}
	}
	bench_emit(&meta, "glyph_lookup", "warm", ok ?
		   (double)total / ok : 0.0, "ns/glyph");

	/* A single batched read of the hot glyph, for reference. */
	if (bench_query(root, 0x4e2d, 16, 16, 1000, &q) == 0 && q.ret == 0)
		bench_emit(&meta, "glyph_lookup", "batch-1000",
			   (double)q.ns / q.count, "ns/glyph");

	/* Misses must be cheap: failed lookups walk every provider. */
	total = 0;
	ok = 0;
	bench_flush(root);
	for (i = 0; i < 32; i++) {
		ret = bench_query(root, 0x10ff00 + i, 16, 16, 1, &q);
		if (ret == 0 && q.ret != 0) {
			total += q.ns;
			ok++;
		}
	}
	bench_emit(&meta, "glyph_lookup", "miss", ok ?
		   (double)total / ok : 0.0, "ns/glyph");

	return 0;
}
