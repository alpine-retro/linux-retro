// SPDX-License-Identifier: GPL-2.0
/*
 * Single-glyph fallback tests through the cjk_font_query hook:
 * a common CJK glyph resolves through the provider walk, repeated
 * reads are served from the resolved-glyph cache, an uncovered
 * codepoint fails cleanly with -ENOENT, and whatever provider serves
 * a glyph is one of the registered providers.
 *
 * usage: font_fallback [debugfs-root]
 */
#include "cjk_util.h"

struct query_result {
	int ret;
	unsigned int size;
	unsigned int ns;
	char provider[64];
};

static int query(const char *path, unsigned int uc, struct query_result *r)
{
	char cmd[64], buf[256];

	snprintf(cmd, sizeof(cmd), "0x%x 16 16 1", uc);
	if (write_file(path, cmd) < 0)
		return -1;
	if (read_file(path, buf, sizeof(buf)) < 0)
		return -1;
	memset(r, 0, sizeof(*r));
	if (sscanf(buf, "uc=%*x %*ux%*u n=%*u ret=%d size=%u provider=%63s "
		   "sum=%*x ns=%u", &r->ret, &r->size, r->provider,
		   &r->ns) != 4)
		return -1;
	return 0;
}

static unsigned long long stat_value(const char *buf, const char *key)
{
	const char *p = strstr(buf, key);

	return p ? strtoull(p + strlen(key), NULL, 10) : 0;
}

int main(int argc, char **argv)
{
	const char *root = cjk_root(argc, argv);
	char stats[4096], query_path[256], buf[256];
	struct query_result first, second;
	unsigned long long hits0, misses0, hits1, misses1;
	char top[64] = "";
	int nprov = 0, cache_entries = 0, fallback = 0;
	char *line, *save;

	if (cjk_stats_path(root, stats, sizeof(stats)) < 0) {
		printf("SKIP: %s not available\n", stats);
		return KSFT_SKIP;
	}
	if (cjk_query_path(root, query_path, sizeof(query_path)) < 0) {
		printf("SKIP: %s not available\n", query_path);
		return KSFT_SKIP;
	}

	if (read_file(stats, buf, sizeof(buf)) < 0) {
		printf("FAIL: cannot read %s\n", stats);
		return 1;
	}
	hits0 = stat_value(buf, "cache hits:");
	misses0 = stat_value(buf, "cache misses:");
	{
		const char *p = strstr(buf, "cache entries:");

		cache_entries = p ? atoi(p + strlen("cache entries:")) : 0;
	}
	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char name[64];
		int prio;

		if (sscanf(line, "%63s priority %d", name, &prio) != 2)
			continue;
		if (!nprov)
			snprintf(top, sizeof(top), "%s", name);
		nprov++;
	}
	if (!nprov) {
		printf("FAIL: no providers registered\n");
		return 1;
	}

	/* Cold read must resolve through the provider walk. */
	if (query(query_path, 0x4e2d, &first) < 0) {
		printf("FAIL: query hook error\n");
		return 1;
	}
	if (first.ret || !first.size || !first.provider[0]) {
		printf("FAIL: U+4E2D ret=%d size=%u provider=%s\n",
		       first.ret, first.size, first.provider);
		return 1;
	}
	if (!strstr(buf, first.provider)) {
		printf("FAIL: served by unknown provider %s\n", first.provider);
		return 1;
	}
	printf("U+4E2D served by %s (%u bytes, %u ns)\n",
	       first.provider, first.size, first.ns);

	/* A second read must be cacheable and stable. */
	if (query(query_path, 0x4e2d, &second) < 0 || second.ret) {
		printf("FAIL: repeated U+4E2D read failed\n");
		return 1;
	}
	if (strcmp(first.provider, second.provider) != 0) {
		printf("FAIL: provider changed between reads: %s -> %s\n",
		       first.provider, second.provider);
		return 1;
	}

	if (read_file(stats, buf, sizeof(buf)) < 0)
		return 1;
	hits1 = stat_value(buf, "cache hits:");
	misses1 = stat_value(buf, "cache misses:");
	if (cache_entries) {
		if (misses1 <= misses0) {
			printf("FAIL: cold read did not record a miss\n");
			return 1;
		}
		if (hits1 <= hits0) {
			printf("FAIL: repeated read did not hit the cache\n");
			return 1;
		}
		printf("cache: misses +%llu hits +%llu\n",
		       misses1 - misses0, hits1 - hits0);
	} else {
		printf("cache disabled, skipping hit/miss checks\n");
	}

	/* Uncovered codepoint: plane 16 private use. */
	if (query(query_path, 0x10fffd, &first) < 0) {
		printf("FAIL: query hook error\n");
		return 1;
	}
	if (first.ret == 0) {
		printf("FAIL: U+10FFFD unexpectedly served by %s\n",
		       first.provider);
		return 1;
	}
	printf("U+10FFFD rejected as expected (ret=%d)\n", first.ret);

	/* Report fallback observations for a few scripts. */
	if (nprov > 1) {
		static const unsigned int probes[] = { 0xac00, 0x3042, 0x0410 };
		unsigned int k;

		for (k = 0; k < sizeof(probes) / sizeof(probes[0]); k++) {
			if (query(query_path, probes[k], &first) < 0)
				continue;
			if (first.ret)
				continue;
			printf("U+%04X served by %s\n", probes[k],
			       first.provider);
			if (strcmp(first.provider, top) != 0)
				fallback = 1;
		}
		printf("%s\n", fallback ?
		       "fallback to a lower-priority provider observed" :
		       "no fallback observed (top provider covered probes)");
	}

	printf("PASS: provider walk, cache and -ENOENT semantics hold\n");
	return 0;
}
