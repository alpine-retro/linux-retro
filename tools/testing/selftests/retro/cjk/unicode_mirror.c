// SPDX-License-Identifier: GPL-2.0
/*
 * Verify that the VT Unicode mirror tracks the text buffer: writing
 * "A<U+4E2D>B" to a console must leave the full scalar in both cells
 * of the wide character, with the surrounding narrow cells intact,
 * as seen through /dev/vcsuN.  The tty and vcsu device can be
 * overridden on the command line.
 *
 * usage: unicode_mirror [tty] [vcsu]
 */
#include "cjk_util.h"
#include <sys/ioctl.h>

#define KD_SETKANJICODE 0x4BFF

static void set_utf8_mode(int fd)
{
	char mode = 0;

	/* Only implemented on kanji consoles; harmless -EINVAL elsewhere. */
	if (ioctl(fd, KD_SETKANJICODE, &mode) < 0 && errno != EINVAL)
		perror("KD_SETKANJICODE");
}

int main(int argc, char **argv)
{
	const char *tty = argc > 1 ? argv[1] : "/dev/tty1";
	const char *vcsu = argc > 2 ? argv[2] : "/dev/vcsu1";
	/* "A" U+4E2D "B" followed by a reset, no newline */
	static const char text[] = "A\xe4\xb8\xad" "B";
	static const char clear[] = "\033[2J\033[H";
	unsigned char *cells;
	ssize_t n;
	int tfd, ufd, i, cols, hit = -1;

	tfd = open(tty, O_RDWR | O_NOCTTY);
	if (tfd < 0) {
		printf("SKIP: %s not available: %s\n", tty, strerror(errno));
		return KSFT_SKIP;
	}
	ufd = open(vcsu, O_RDONLY);
	if (ufd < 0) {
		printf("SKIP: %s not available (CONFIG_VT_UNICODE?): %s\n",
		       vcsu, strerror(errno));
		close(tfd);
		return KSFT_SKIP;
	}

	set_utf8_mode(tfd);
	if (write(tfd, clear, sizeof(clear) - 1) < 0 ||
	    write(tfd, text, sizeof(text) - 1) < 0) {
		printf("FAIL: cannot write to %s: %s\n", tty, strerror(errno));
		close(ufd);
		close(tfd);
		return 1;
	}
	usleep(200000);

	/* vcsu is 4-byte native-endian unscalars, rows*cols of them. */
	cells = malloc(65536);
	if (!cells) {
		printf("FAIL: out of memory\n");
		close(ufd);
		close(tfd);
		return 1;
	}
	n = read(ufd, cells, 65536);
	if (n < 16) {
		printf("FAIL: short read from %s: %zd\n", vcsu, n);
		free(cells);
		close(ufd);
		close(tfd);
		return 1;
	}
	cols = (int)(n / 4);

	for (i = 0; i < cols; i++) {
		unsigned int uc;

		memcpy(&uc, cells + 4 * i, 4);
		if (uc == 0x4e2d) {
			hit = i;
			break;
		}
	}

	write(tfd, clear, sizeof(clear) - 1);

	if (hit < 0) {
		printf("FAIL: U+4E2D not found in %s mirror\n", vcsu);
		free(cells);
		close(ufd);
		close(tfd);
		return 1;
	}
	if (hit < 1 || hit + 2 >= cols ||
	    memcmp(cells + 4 * (hit - 1), "A\0\0\0", 4) != 0 ||
	    memcmp(cells + 4 * (hit + 1), cells + 4 * hit, 4) != 0 ||
	    memcmp(cells + 4 * (hit + 2), "B\0\0\0", 4) != 0) {
		printf("FAIL: bad mirror layout around U+4E2D at cell %d\n",
		       hit);
		free(cells);
		close(ufd);
		close(tfd);
		return 1;
	}

	printf("PASS: U+4E2D mirrored as a wide cell at column %d\n", hit);
	free(cells);
	close(ufd);
	close(tfd);
	return 0;
}
