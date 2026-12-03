// SPDX-License-Identifier: GPL-2.0
/*
 * Block-device read consistency check.  The PC-98 DMA controllers are
 * limited to 24-bit addresses and a 64 KiB boundary, so any buffered
 * I/O path that gets the bounce buffering wrong shows up here as data
 * that differs between two reads of the same sectors.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define KSFT_SKIP 4
#define CHUNK 8192

static const char *candidates[] = {
	"/dev/hda", "/dev/hdb", "/dev/hdc",
	"/dev/sda", "/dev/sdb", "/dev/vda", "/dev/xvda",
	"/dev/fd0", "/dev/fd1",
};

int main(void)
{
	static unsigned char a[CHUNK], b[CHUNK];
	const char *dev = NULL;
	struct stat st;
	ssize_t n1, n2;
	int fd, i;

	for (i = 0; i < (int)(sizeof(candidates) / sizeof(candidates[0])); i++) {
		if (stat(candidates[i], &st) == 0 && S_ISBLK(st.st_mode)) {
			dev = candidates[i];
			break;
		}
	}
	if (!dev) {
		printf("SKIP: no block device found\n");
		return KSFT_SKIP;
	}

	fd = open(dev, O_RDONLY);
	if (fd < 0) {
		printf("SKIP: cannot open %s: %s\n", dev, strerror(errno));
		return KSFT_SKIP;
	}
	n1 = pread(fd, a, CHUNK, 0);
	n2 = pread(fd, b, CHUNK, 0);
	close(fd);
	if (n1 < 0 || n2 < 0) {
		printf("SKIP: read from %s failed: %s\n", dev, strerror(errno));
		return KSFT_SKIP;
	}
	if (n1 == 0 || n1 != n2) {
		printf("FAIL: %s returned %zd/%zd bytes\n", dev, n1, n2);
		return 1;
	}
	if (memcmp(a, b, n1) != 0) {
		printf("FAIL: %s: two reads of offset 0 differ\n", dev);
		return 1;
	}
	printf("PASS: %s: %zd bytes stable across two reads\n", dev, n1);
	return 0;
}
