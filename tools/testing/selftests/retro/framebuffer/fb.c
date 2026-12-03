// SPDX-License-Identifier: GPL-2.0
/*
 * Query the frame buffer geometry through the fbdev ioctls.  Pass the
 * node as argv[1] if the driver does not register fb0 (the qemu-pc98
 * GDC console, for instance, has no frame buffer at all).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define KSFT_SKIP 4

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/fb0";
	struct fb_var_screeninfo var;
	struct fb_fix_screeninfo fix;
	int fd;

	fd = open(dev, O_RDWR);
	if (fd < 0) {
		printf("SKIP: cannot open %s: %s\n", dev, strerror(errno));
		return KSFT_SKIP;
	}

	memset(&var, 0, sizeof(var));
	memset(&fix, 0, sizeof(fix));
	if (ioctl(fd, FBIOGET_VSCREENINFO, &var) < 0 ||
	    ioctl(fd, FBIOGET_FSCREENINFO, &fix) < 0) {
		printf("FAIL: fbdev ioctls failed on %s: %s\n", dev,
		       strerror(errno));
		close(fd);
		return 1;
	}

	printf("fb: %s %ux%u %ubpp, line %u, smem %u bytes\n",
	       fix.id, var.xres, var.yres, var.bits_per_pixel,
	       fix.line_length, fix.smem_len);
	if (!var.xres || !var.yres || !fix.line_length) {
		printf("FAIL: degenerate geometry\n");
		close(fd);
		return 1;
	}
	printf("PASS: frame buffer geometry\n");
	close(fd);
	return 0;
}
