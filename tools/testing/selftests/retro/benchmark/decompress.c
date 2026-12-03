// SPDX-License-Identifier: GPL-2.0
/*
 * Measure compressed-glyph decode cost through the cjk_font_query
 * hook.  A cold sequential sweep reads neighbouring glyphs of a
 * sparse font (sharing LZ4 blocks); a cold strided sweep jumps
 * between blocks.  The difference is the per-block decompression
 * overhead that the block size trades against image size, and the
 * warm sweep shows the cache covering the same working set.
 *
 * usage: decompress [debugfs-root]
 */
#include "bench.h"

#define NSWEEP 128
#define STRIDE 16

static int sweep(const char *root, unsigned int base, unsigned int stride,
		 int cold, double *ns_per_glyph, char *provider,
		 size_t plen)
{
	struct bench_query_result q;
	unsigned long long total = 0;
	unsigned int i, ok = 0;
	int ret;

	if (cold)
		bench_flush(root);
	for (i = 0; i < NSWEEP; i++) {
		ret = bench_query(root, base + i * stride, 16, 16, 1, &q);
		if (ret < 0)
			return -1;
		if (q.ret != 0)
			continue;
		total += q.ns;
		ok++;
		if (provider && !provider[0])
			snprintf(provider, plen, "%s", q.provider);
	}
	*ns_per_glyph = ok ? (double)total / ok : 0.0;
	return ok ? (int)ok : 0;
}

int main(int argc, char **argv)
{
	const char *root = argc > 1 ? argv[1] : DEBUGFS_ROOT;
	struct bench_meta meta;
	struct bench_query_result q;
	double seq, str, warm;
	char provider[64] = "";
	int ok;

	if (bench_query(root, 0xac00, 16, 16, 1, &q) < 0) {
		printf("SKIP: cjk_font_query not available\n");
		return KSFT_SKIP;
	}
	if (q.ret != 0) {
		printf("SKIP: no provider covers U+AC00 on this system\n");
		return KSFT_SKIP;
	}
	snprintf(provider, sizeof(provider), "%s", q.provider);

	bench_meta_init(&meta);
	bench_header();
	printf("# provider %s\n", provider);

	ok = sweep(root, 0xac00, 1, 1, &seq, NULL, 0);
	if (ok <= 0) {
		printf("SKIP: sequential sweep resolved nothing\n");
		return KSFT_SKIP;
	}
	ok = sweep(root, 0xac00, STRIDE, 1, &str, NULL, 0);
	if (ok <= 0) {
		printf("SKIP: strided sweep resolved nothing\n");
		return KSFT_SKIP;
	}
	sweep(root, 0xac00, STRIDE, 0, &warm, NULL, 0);

	bench_emit(&meta, "glyph_decode", "sequential-cold", seq, "ns/glyph");
	bench_emit(&meta, "glyph_decode", "strided-cold", str, "ns/glyph");
	bench_emit(&meta, "glyph_decode", "strided-warm", warm, "ns/glyph");
	if (seq > 0.0)
		bench_emit(&meta, "glyph_decode", "block-overhead",
			   str - seq, "ns/glyph");
	return 0;
}
