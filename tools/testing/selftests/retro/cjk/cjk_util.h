/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Small helpers shared by the CJK console self tests.
 */
#ifndef CJK_UTIL_H
#define CJK_UTIL_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <unistd.h>

#define KSFT_SKIP 4

static inline const char *cjk_root(int argc, char **argv)
{
	return argc > 1 ? argv[1] : "/sys/kernel/debug";
}

/*
 * Return 0 and fill @path when <root>/cjk_font is readable, mounting
 * debugfs on @root first if necessary.
 */
static inline int cjk_stats_path(const char *root, char *path, size_t len)
{
	snprintf(path, len, "%s/cjk_font", root);
	if (access(path, R_OK) == 0)
		return 0;
	mount("debugfs", root, "debugfs", 0, NULL);
	return access(path, R_OK);
}

static inline int cjk_query_path(const char *root, char *path, size_t len)
{
	snprintf(path, len, "%s/cjk_font_query", root);
	if (access(path, R_OK | W_OK) == 0)
		return 0;
	mount("debugfs", root, "debugfs", 0, NULL);
	return access(path, R_OK | W_OK);
}

static inline int read_file(const char *path, char *buf, size_t len)
{
	int fd = open(path, O_RDONLY);
	ssize_t n;

	if (fd < 0)
		return -1;
	n = read(fd, buf, len - 1);
	close(fd);
	if (n < 0)
		return -1;
	buf[n] = '\0';
	return 0;
}

static inline int write_file(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY);
	ssize_t n;

	if (fd < 0)
		return -1;
	n = write(fd, s, strlen(s));
	close(fd);
	return n == (ssize_t)strlen(s) ? 0 : -1;
}

#endif /* CJK_UTIL_H */
