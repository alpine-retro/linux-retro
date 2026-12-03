// SPDX-License-Identifier: GPL-2.0
/*
 * Verify the CJK glyph provider registry exposed through debugfs:
 * at least one provider is registered, the list comes out in
 * descending priority order and every provider advertises
 * CJK_FONT_NOSLEEP so that it is usable from the console drawing
 * paths.  The debugfs root can be overridden on the command line.
 */
#include "cjk_util.h"

int main(int argc, char **argv)
{
	const char *root = cjk_root(argc, argv);
	char path[256], buf[4096];
	char *line, *save;
	int nprov = 0, last_prio = 1 << 30;
	int bad_order = 0, bad_flags = 0;

	if (cjk_stats_path(root, path, sizeof(path)) < 0) {
		printf("SKIP: %s not available\n", path);
		return KSFT_SKIP;
	}
	if (read_file(path, buf, sizeof(buf)) < 0) {
		printf("FAIL: cannot read %s: %s\n", path, strerror(errno));
		return 1;
	}

	for (line = strtok_r(buf, "\n", &save); line;
	     line = strtok_r(NULL, "\n", &save)) {
		char name[64];
		int prio;
		unsigned int flags;

		if (sscanf(line, "%63s priority %d flags 0x%x",
			   name, &prio, &flags) != 3)
			continue;
		printf("provider: %s priority %d flags 0x%x\n",
		       name, prio, flags);
		if (prio > last_prio) {
			printf("FAIL: %s priority %d after %d, list not sorted\n",
			       name, prio, last_prio);
			bad_order++;
		}
		last_prio = prio;
		if (!(flags & 0x4)) {	/* CJK_FONT_NOSLEEP */
			printf("FAIL: %s is not usable from NOSLEEP context\n",
			       name);
			bad_flags++;
		}
		nprov++;
	}

	if (!nprov) {
		printf("FAIL: no CJK providers registered\n");
		return 1;
	}
	if (bad_order || bad_flags)
		return 1;

	printf("PASS: %d provider(s), priority ordered, all NOSLEEP\n", nprov);
	return 0;
}
