/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Helpers shared by the retro CJK benchmark programs.
 *
 * Every program prints CSV rows: bench,case,value,unit,commit,config,cpu,font
 * The commit id can be supplied through the BENCH_COMMIT environment
 * variable (the runner script sets it); otherwise it is read from
 * /proc/version and usually ends up as "unknown".
 */
#ifndef BENCH_H
#define BENCH_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#define KSFT_SKIP 4

#ifndef DEBUGFS_ROOT
#define DEBUGFS_ROOT "/sys/kernel/debug"
#endif

struct bench_meta {
	char commit[64];
	char config[32];
	char cpu[80];
	char font[64];
};

static inline void bench_sanitize(char *s)
{
	for (; *s; s++)
		if (*s == ',' || *s == '\n' || *s == '\r')
			*s = ';';
}

static inline int bench_read(const char *path, char *buf, size_t len)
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

static inline int bench_write(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY);
	ssize_t n;

	if (fd < 0)
		return -1;
	n = write(fd, s, strlen(s));
	close(fd);
	return n == (ssize_t)strlen(s) ? 0 : -1;
}

static inline int bench_debugfs(const char *root, const char *file,
				char *path, size_t len)
{
	snprintf(path, len, "%s/%s", root, file);
	if (access(path, F_OK) == 0)
		return 0;
	mount("debugfs", root, "debugfs", 0, NULL);
	return access(path, F_OK);
}

static inline void bench_meta_init(struct bench_meta *m)
{
	char buf[4096];
	const char *env;

	memset(m, 0, sizeof(*m));

	env = getenv("BENCH_COMMIT");
	snprintf(m->commit, sizeof(m->commit), "%s",
		 env && *env ? env : "unknown");

	snprintf(m->config, sizeof(m->config), "%s",
		 access("/proc/config.gz", F_OK) == 0 ? "ikconfig" :
		 "bootconfig");

	snprintf(m->cpu, sizeof(m->cpu), "unknown");
	if (bench_read("/proc/cpuinfo", buf, sizeof(buf)) == 0) {
		char *p = strstr(buf, "model name");

		if (!p)
			p = strstr(buf, "cpu model");
		if (!p)
			p = buf;
		p = strchr(p, ':');
		if (p) {
			char *e;

			p++;
			while (*p == ' ' || *p == '\t')
				p++;
			e = strchr(p, '\n');
			if (e)
				*e = '\0';
			snprintf(m->cpu, sizeof(m->cpu), "%s", p);
		}
	}
	bench_sanitize(m->cpu);

	snprintf(m->font, sizeof(m->font), "none");
	{
		char path[256], *line, *save;
		int n = 0;

		if (bench_debugfs(DEBUGFS_ROOT, "cjk_font", path,
				  sizeof(path)) == 0 &&
		    bench_read(path, buf, sizeof(buf)) == 0) {
			m->font[0] = '\0';
			for (line = strtok_r(buf, "\n", &save); line;
			     line = strtok_r(NULL, "\n", &save)) {
				char name[48];

				if (sscanf(line, "%47s priority", name) != 1)
					continue;
				if (n++)
					strncat(m->font, "+",
						sizeof(m->font) -
						strlen(m->font) - 1);
				strncat(m->font, name, sizeof(m->font) -
					strlen(m->font) - 1);
			}
			if (!m->font[0])
				snprintf(m->font, sizeof(m->font), "none");
		}
	}
}

static inline void bench_header(void)
{
	printf("bench,case,value,unit,commit,config,cpu,font\n");
}

static inline void bench_emit(const struct bench_meta *m, const char *bench,
			      const char *testcase, double value,
			      const char *unit)
{
	printf("%s,%s,%.3f,%s,%s,%s,%s,%s\n", bench, testcase, value, unit,
	       m->commit, m->config, m->cpu, m->font);
	fflush(stdout);
}

/*
 * The debugfs query hook: write "<uc> <w> <h> <count>", read back the
 * last result.  Timing is done inside the kernel around the whole
 * count, so it excludes syscall overhead.
 */
struct bench_query_result {
	int ret;
	unsigned int count;
	unsigned int size;
	unsigned long long ns;
	char provider[64];
};

static inline int bench_query(const char *root, unsigned int uc,
			      unsigned int w, unsigned int h, unsigned int count,
			      struct bench_query_result *r)
{
	char path[256], cmd[64], buf[256];

	if (bench_debugfs(root, "cjk_font_query", path, sizeof(path)) < 0)
		return -1;
	snprintf(cmd, sizeof(cmd), "0x%x %u %u %u", uc, w, h, count);
	if (bench_write(path, cmd) < 0)
		return -1;
	if (bench_read(path, buf, sizeof(buf)) < 0)
		return -1;
	if (sscanf(buf, "uc=%*x %*ux%*u n=%u ret=%d size=%u provider=%63s "
		   "sum=%*x ns=%llu", &r->count, &r->ret, &r->size,
		   r->provider, &r->ns) != 5)
		return -1;
	return 0;
}

static inline int bench_flush(const char *root)
{
	char path[256];

	if (bench_debugfs(root, "cjk_font_query", path, sizeof(path)) < 0)
		return -1;
	return bench_write(path, "flush");
}

static inline int bench_knobs(const char *root, int first, int hash, int ways)
{
	char path[256], cmd[64];

	if (bench_debugfs(root, "cjk_font_knobs", path, sizeof(path)) < 0)
		return -1;
	snprintf(cmd, sizeof(cmd), "first=%d hash=%d ways=%d", first, hash,
		 ways);
	return bench_write(path, cmd);
}

static inline unsigned long long bench_stat(const char *root, const char *key)
{
	char path[256], buf[4096];
	const char *p;

	if (bench_debugfs(root, "cjk_font", path, sizeof(path)) < 0)
		return 0;
	if (bench_read(path, buf, sizeof(buf)) < 0)
		return 0;
	p = strstr(buf, key);
	return p ? strtoull(p + strlen(key), NULL, 10) : 0;
}

static inline unsigned long long bench_now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long long)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

#endif /* BENCH_H */
