// SPDX-License-Identifier: GPL-2.0
/*
 * Verify the console width policy for characters without a font
 * mapping: a wide character occupies two cells as a 0xff/0xfe
 * marker pair and does not break the layout of the following text,
 * while ASCII stays one cell per character.  Read back through
 * /dev/vcsaN.
 *
 * usage: width_policy [tty] [vcsa]
 */
#include "cjk_util.h"
#include <sys/ioctl.h>

#define KD_SETKANJICODE 0x4BFF

int main(int argc, char **argv)
{
	const char *tty = argc > 1 ? argv[1] : "/dev/tty1";
	const char *vcsa = argc > 2 ? argv[2] : "/dev/vcsa1";
	static const char text[] = "A\xe4\xb8\xad" "B";
	static const char clear[] = "\033[2J\033[H";
	unsigned char buf[8192];
	ssize_t n;
	int tfd, afd;

	tfd = open(tty, O_RDWR | O_NOCTTY);
	if (tfd < 0) {
		printf("SKIP: %s not available: %s\n", tty, strerror(errno));
		return KSFT_SKIP;
	}
	afd = open(vcsa, O_RDONLY);
	if (afd < 0) {
		printf("SKIP: %s not available: %s\n", vcsa, strerror(errno));
		close(tfd);
		return KSFT_SKIP;
	}

	{
		char mode = 0;

		if (ioctl(tfd, KD_SETKANJICODE, &mode) < 0 &&
		    errno != EINVAL)
			perror("KD_SETKANJICODE");
	}

	if (write(tfd, clear, sizeof(clear) - 1) < 0 ||
	    write(tfd, text, sizeof(text) - 1) < 0) {
		printf("FAIL: cannot write to %s: %s\n", tty, strerror(errno));
		close(afd);
		close(tfd);
		return 1;
	}
	usleep(200000);

	/* 4-byte header (rows, cols, x, y), then char/attr pairs. */
	n = read(afd, buf, sizeof(buf));
	write(tfd, clear, sizeof(clear) - 1);
	if (n < 4 + 8) {
		printf("FAIL: short read from %s: %zd\n", vcsa, n);
		close(afd);
		close(tfd);
		return 1;
	}

	/* First four cells of the text row: 'A' 0xff 0xfe 'B'. */
	if (buf[4] != 'A' || buf[6] != 0xff || buf[8] != 0xfe ||
	    buf[10] != 'B') {
		printf("FAIL: cells are %02x %02x %02x %02x, expected A ff fe B\n",
		       buf[4], buf[6], buf[8], buf[10]);
		close(afd);
		close(tfd);
		return 1;
	}

	/* The rest of the row must be untouched blanks. */
	if (buf[12] != ' ' && buf[12] != 0) {
		printf("FAIL: cell 4 is %02x, layout not preserved\n", buf[12]);
		close(afd);
		close(tfd);
		return 1;
	}

	printf("PASS: wide char uses a 0xff/0xfe pair, ASCII stays narrow\n");
	close(afd);
	close(tfd);
	return 0;
}
