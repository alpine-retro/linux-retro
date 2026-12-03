// SPDX-License-Identifier: GPL-2.0
/*
 * Measure CJK console scroll cost with the two fbcon scroll paths:
 * framebuffer CopyArea (default) and by-position glyph redraw, via
 * the cjk_scroll_copyarea module parameter.  The console is filled
 * with wide characters and then scrolled one line per filler line
 * with the cursor parked on the bottom row; the time covers the whole
 * write() because the scroll runs synchronously inside it.
 *
 * usage: console_scroll [tty [sysfs]]
 */
#include "bench.h"
#include <sys/ioctl.h>

#define KD_SETKANJICODE 0x4BFF

static void filler(char *line, size_t len, int n)
{
	snprintf(line, len,
		 "行%d 日本語テスト 漢字スクロール テスト%d\r\n", n, n);
}

static void fill_screen(int fd)
{
	char line[128], clear[] = "\033[2J\033[H";
	int i;

	write(fd, clear, sizeof(clear) - 1);
	for (i = 0; i < 30; i++) {
		filler(line, sizeof(line), i);
		if (write(fd, line, strlen(line)) < 0)
			break;
	}
}

/* Each filler line ends in a newline, so this scrolls once per line. */
static void scroll_lines(int fd, unsigned int n, int base)
{
	char line[128];
	unsigned int i;

	for (i = 0; i < n; i++) {
		filler(line, sizeof(line), base + i);
		if (write(fd, line, strlen(line)) < 0)
			return;
	}
}

static void renderer_name(char *out, size_t len)
{
	char path[128], buf[256];
	int i;

	snprintf(out, len, "vt");
	for (i = 0; i < 8; i++) {
		snprintf(path, sizeof(path), "/sys/class/vtconsole/vtcon%d/name",
			 i);
		if (bench_read(path, buf, sizeof(buf)) < 0)
			break;
		snprintf(path, sizeof(path), "/sys/class/vtconsole/vtcon%d/bind",
			 i);
		if (bench_read(path, buf, sizeof(buf)) < 0 || buf[0] != 'Y')
			continue;
		snprintf(path, sizeof(path), "/sys/class/vtconsole/vtcon%d/name",
			 i);
		if (bench_read(path, buf, sizeof(buf)) < 0)
			break;
		if (strstr(buf, "frame buffer"))
			snprintf(out, len, "fbcon");
		else if (strstr(buf, "PC-98") || strstr(buf, "pc98"))
			snprintf(out, len, "pc98con");
		else
			snprintf(out, len, "vtcon%d", i);
		break;
	}
}

/*
 * fbcon.o is linked into the composite "fb" object, so the builtin
 * parameter lives under /sys/module/fb; accept the module-style path
 * too for builds that link fbcon separately.
 */
static int find_param(const char *sysfs, char *out, size_t len)
{
	static const char *suffixes[] = {
		"/module/fb/parameters/cjk_scroll_copyarea",
		"/module/fbcon/parameters/cjk_scroll_copyarea",
	};
	unsigned int i;

	for (i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
		snprintf(out, len, "%s%s", sysfs, suffixes[i]);
		if (access(out, R_OK | W_OK) == 0)
			return 0;
	}
	return -1;
}

int main(int argc, char **argv)
{
	const char *tty = argc > 1 ? argv[1] : "/dev/tty1";
	const char *sysfs = argc > 2 ? argv[2] : "/sys";
	char param[256], val[16], orig[16] = "";
	char rend[32];
	struct bench_meta meta;
	unsigned long long t0, t1;
	int fd, have_param;

	have_param = find_param(sysfs, param, sizeof(param)) == 0;

	fd = open(tty, O_RDWR | O_NOCTTY);
	if (fd < 0) {
		printf("SKIP: %s not available: %s\n", tty, strerror(errno));
		return KSFT_SKIP;
	}
	{
		char mode = 0;

		if (ioctl(fd, KD_SETKANJICODE, &mode) < 0 &&
		    errno != EINVAL)
			perror("KD_SETKANJICODE");
	}

	renderer_name(rend, sizeof(rend));
	bench_meta_init(&meta);
	bench_header();

	if (have_param && bench_read(param, orig, sizeof(orig)) < 0)
		orig[0] = '\0';

	fill_screen(fd);
	usleep(100000);

	if (have_param) {
		char cname[64];
		int mode;

		for (mode = 0; mode <= 1; mode++) {
			snprintf(val, sizeof(val), "%d\n", mode);
			if (bench_write(param, val) < 0)
				continue;
			usleep(50000);
			scroll_lines(fd, 10, 1000);	/* warm-up */
			t0 = bench_now_ns();
			scroll_lines(fd, 200, 2000);
			t1 = bench_now_ns();
			snprintf(cname, sizeof(cname), "%s %s", rend,
				 mode ? "copyarea" : "redraw");
			bench_emit(&meta, "console_scroll", cname,
				   (double)(t1 - t0) / 200.0, "ns/scroll");
		}
		if (orig[0])
			bench_write(param, orig);
	} else {
		scroll_lines(fd, 10, 1000);		/* warm-up */
		t0 = bench_now_ns();
		scroll_lines(fd, 200, 2000);
		t1 = bench_now_ns();
		bench_emit(&meta, "console_scroll", rend,
			   (double)(t1 - t0) / 200.0, "ns/scroll");
		printf("# cjk_scroll_copyarea parameter not available\n");
	}

	{
		static const char clear[] = "\033[2J\033[H";

		write(fd, clear, sizeof(clear) - 1);
	}
	close(fd);
	return 0;
}
