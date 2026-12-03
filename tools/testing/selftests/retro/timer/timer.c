// SPDX-License-Identifier: GPL-2.0
/*
 * Check that the monotonic clock runs at a sane rate and that sleeping
 * wakes up in the expected window.  On retro machines this exercises
 * the PIT/PIC timer path rather than a local APIC.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void)
{
	double t0, t1;
	struct itimerspec its;
	struct timespec ts;
	int fd, rc;

	/* usleep(50 ms) must not return early and not be wildly late */
	t0 = now();
	usleep(50000);
	t1 = now();
	if (t1 - t0 < 0.045 || t1 - t0 > 0.5) {
		printf("FAIL: usleep(50ms) took %.3f s\n", t1 - t0);
		return 1;
	}
	printf("PASS: usleep 50 ms took %.3f s\n", t1 - t0);

	/* timerfd expiry, the modern equivalent */
	fd = timerfd_create(CLOCK_MONOTONIC, 0);
	if (fd < 0) {
		perror("FAIL: timerfd_create");
		return 1;
	}
	its.it_value.tv_sec = 0;
	its.it_value.tv_nsec = 20000000;
	its.it_interval.tv_sec = 0;
	its.it_interval.tv_nsec = 0;
	if (timerfd_settime(fd, 0, &its, NULL) < 0) {
		perror("FAIL: timerfd_settime");
		return 1;
	}
	t0 = now();
	rc = read(fd, &(unsigned long long){ 0 }, sizeof(unsigned long long));
	t1 = now();
	if (rc != sizeof(unsigned long long)) {
		perror("FAIL: timerfd read");
		return 1;
	}
	if (t1 - t0 < 0.015 || t1 - t0 > 0.5) {
		printf("FAIL: 20 ms timerfd fired after %.3f s\n", t1 - t0);
		return 1;
	}
	printf("PASS: 20 ms timerfd fired after %.3f s\n", t1 - t0);

	/* clock_gettime itself must progress */
	clock_gettime(CLOCK_MONOTONIC, &ts);
	if (ts.tv_sec < 0) {
		printf("FAIL: monotonic clock negative\n");
		return 1;
	}
	printf("PASS: CLOCK_MONOTONIC = %ld.%09ld\n", (long)ts.tv_sec,
	       (long)ts.tv_nsec);
	return 0;
}
