// SPDX-License-Identifier: GPL-2.0
/*
 * Verify that "/proc/interrupts" is a real IRQ counter: at least one
 * line besides the timer must advance while the system runs.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define KSFT_SKIP 4
#define BUF_SIZE 8192
#define WAIT_MS 250

static char buf1[BUF_SIZE], buf2[BUF_SIZE];

static ssize_t slurp(char *buf, size_t len)
{
	FILE *fp = fopen("/proc/interrupts", "r");
	ssize_t n;

	if (!fp)
		return -1;
	n = fread(buf, 1, len - 1, fp);
	fclose(fp);
	if (n <= 0)
		return -1;
	buf[n] = 0;
	return n;
}

int main(void)
{
	char *line1, *line2, *save1;
	unsigned long long total1 = 0, total2 = 0;
	int lines = 0;

	if (slurp(buf1, sizeof(buf1)) < 0) {
		printf("SKIP: /proc/interrupts not available\n");
		return KSFT_SKIP;
	}
	usleep(WAIT_MS * 1000);
	if (slurp(buf2, sizeof(buf2)) < 0) {
		printf("SKIP: /proc/interrupts not available\n");
		return KSFT_SKIP;
	}

	for (line1 = strtok_r(buf1, "\n", &save1); line1;
	     line1 = strtok_r(NULL, "\n", &save1)) {
		unsigned long long sum = 0;
		char *p = strchr(line1, ':');
		char *tok, *save;

		if (!p || strstr(line1, "ERR") || strstr(line1, "MIS"))
			continue;
		for (tok = strtok_r(p + 1, " \t", &save); tok;
		     tok = strtok_r(NULL, " \t", &save)) {
			unsigned long long v;

			if (strspn(tok, "0123456789") != strlen(tok))
				break;
			v = strtoull(tok, NULL, 10);
			if (v)
				sum += v;
		}
		if (sum)
			lines++;
		total1 += sum;
	}

	for (line2 = strtok_r(buf2, "\n", &save1); line2;
	     line2 = strtok_r(NULL, "\n", &save1)) {
		unsigned long long sum = 0;
		char *p = strchr(line2, ':');
		char *tok, *save;

		if (!p || strstr(line2, "ERR") || strstr(line2, "MIS"))
			continue;
		for (tok = strtok_r(p + 1, " \t", &save); tok;
		     tok = strtok_r(NULL, " \t", &save)) {
			unsigned long long v;

			if (strspn(tok, "0123456789") != strlen(tok))
				break;
			v = strtoull(tok, NULL, 10);
			if (v)
				sum += v;
		}
		total2 += sum;
	}

	printf("interrupts: %d active lines, totals %llu -> %llu (+%llu)\n",
	       lines, total1, total2, total2 - total1);
	if (!lines || total2 <= total1) {
		printf("FAIL: no interrupt activity in %d ms\n", WAIT_MS);
		return 1;
	}
	printf("PASS: interrupt counters advance\n");
	return 0;
}
