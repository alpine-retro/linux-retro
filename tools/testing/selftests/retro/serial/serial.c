// SPDX-License-Identifier: GPL-2.0
/*
 * Check that the serial console port can be reconfigured.  The default
 * device is the PC-98 uPD8251 as ttyPC0; pass another node as argv[1]
 * (for example /dev/ttyS0 on the FM-TOWNS machine or in an emulator
 * that only wires up an 8250).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define KSFT_SKIP 4

int main(int argc, char **argv)
{
	const char *dev = argc > 1 ? argv[1] : "/dev/ttyPC0";
	struct termios tio, back;
	speed_t speed;
	int fd;

	fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (fd < 0) {
		printf("SKIP: cannot open %s: %s\n", dev, strerror(errno));
		return KSFT_SKIP;
	}

	if (tcgetattr(fd, &tio) < 0) {
		printf("SKIP: %s is not a tty: %s\n", dev, strerror(errno));
		close(fd);
		return KSFT_SKIP;
	}

	speed = cfgetospeed(&tio);
	printf("current output speed: %lu baud\n", (unsigned long)speed);

	tio.c_cflag &= ~(CBAUD | CSIZE | PARENB | CSTOPB);
	tio.c_cflag |= B9600 | CS8;
	tio.c_lflag &= ~(ICANON | ECHO);
	tio.c_cc[VMIN] = 0;
	tio.c_cc[VTIME] = 0;
	if (tcsetattr(fd, TCSANOW, &tio) < 0) {
		printf("FAIL: tcsetattr(9600 8N1) on %s: %s\n", dev,
		       strerror(errno));
		close(fd);
		return 1;
	}

	memset(&back, 0, sizeof(back));
	if (tcgetattr(fd, &back) < 0 || cfgetospeed(&back) != B9600) {
		printf("FAIL: %s did not retain 9600 baud\n", dev);
		close(fd);
		return 1;
	}
	printf("PASS: %s set to 9600 8N1\n", dev);
	close(fd);
	return 0;
}
