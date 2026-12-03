// SPDX-License-Identifier: GPL-2.0
/*
 * Measure raw framebuffer access bandwidth on the console display:
 * full-frame memcpy, 16-row block copies as used by fbcon_bmove,
 * and a full-frame memset as used by clears.  This is the ceiling
 * that the pixel CopyArea CJK scroll path can reach.
 *
 * usage: framebuffer_copy [dev/fb0]
 */
#include "bench.h"
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#define NITER 200

static double bandwidth(unsigned long long bytes, unsigned long long ns)
{
	return ns ? (double)bytes * 1000.0 / (double)ns : 0.0;	/* MB/s */
}

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/fb0";
	struct fb_fix_screeninfo fix;
	struct fb_var_screeninfo var;
	struct bench_meta meta;
	unsigned long long t0, t1, ns;
	unsigned char *fb, *scratch;
	size_t frame;
	int fd, i, iters;

	fd = open(dev, O_RDWR);
	if (fd < 0) {
		printf("SKIP: %s not available: %s\n", dev, strerror(errno));
		return KSFT_SKIP;
	}
	if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0 ||
	    ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0) {
		printf("SKIP: %s is not a framebuffer\n", dev);
		close(fd);
		return KSFT_SKIP;
	}
	frame = (size_t)fix.line_length * var.yres;
	fb = mmap(NULL, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED,
		  fd, 0);
	if (fb == MAP_FAILED) {
		printf("SKIP: cannot mmap %s: %s\n", dev, strerror(errno));
		close(fd);
		return KSFT_SKIP;
	}
	scratch = malloc(frame);
	if (!scratch) {
		printf("SKIP: out of memory\n");
		munmap(fb, fix.smem_len);
		close(fd);
		return KSFT_SKIP;
	}
	memset(scratch, 0xa5, frame);

	bench_meta_init(&meta);
	bench_header();
	printf("# mode %ux%u %ubpp line %u\n", var.xres, var.yres,
	       var.bits_per_pixel, fix.line_length);

	/* Full-frame memcpy, one per iteration. */
	iters = NITER;
	t0 = bench_now_ns();
	for (i = 0; i < iters; i++)
		memcpy(fb, scratch, frame);
	t1 = bench_now_ns();
	bench_emit(&meta, "fb_copy", "memcpy-frame",
		   bandwidth((unsigned long long)frame * iters, t1 - t0),
		   "MB/s");

	/* 16-row blocks, like fbcon_bmove for a scroll step. */
	{
		size_t block = (size_t)fix.line_length * 16;

		iters = NITER * 10;
		t0 = bench_now_ns();
		for (i = 0; i < iters; i++) {
			unsigned char *dst = fb + ((i * 16) % (var.yres - 16)) *
					    fix.line_length;

			memcpy(dst, scratch, block);
		}
		t1 = bench_now_ns();
		bench_emit(&meta, "fb_copy", "memcpy-16rows",
			   bandwidth((unsigned long long)block * iters,
				     t1 - t0), "MB/s");
	}

	/* Full-frame memset, the clear half of a scroll. */
	iters = NITER;
	t0 = bench_now_ns();
	for (i = 0; i < iters; i++)
		memset(fb, 0, frame);
	t1 = bench_now_ns();
	ns = t1 - t0;
	bench_emit(&meta, "fb_copy", "memset-frame",
		   bandwidth((unsigned long long)frame * iters, ns), "MB/s");

	munmap(fb, fix.smem_len);
	free(scratch);
	close(fd);
	return 0;
}
