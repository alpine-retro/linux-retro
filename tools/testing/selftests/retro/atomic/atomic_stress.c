// SPDX-License-Identifier: GPL-2.0
/*
 * Exercise the kernel's atomic operations from a retro user space.
 *
 * A real 386 has no cmpxchg, so nothing here may use user-space
 * atomics: the futex round trips drive the kernel's internal atomic
 * code paths using plain loads and stores, which is exactly what a
 * 386 user space can do.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define KSFT_SKIP 4
#define ROUNDS 2000

static int futex_wait(int *uaddr, int val)
{
	struct timespec ts = { .tv_sec = 2, .tv_nsec = 0 };

	return syscall(SYS_futex, uaddr, FUTEX_WAIT, val, &ts, NULL, 0);
}

static int futex_wake(int *uaddr)
{
	return syscall(SYS_futex, uaddr, FUTEX_WAKE, 1, NULL, NULL, 0);
}

static int futex_pingpong(void)
{
	volatile int *word;
	pid_t pid;
	int i, st;

	word = mmap(NULL, sizeof(*word), PROT_READ | PROT_WRITE,
		    MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (word == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	*word = 0;

	pid = fork();
	if (pid < 0) {
		perror("fork");
		return 1;
	}
	if (pid == 0) {
		for (i = 0; i < ROUNDS; i++) {
			while (*word != 1) {
				if (futex_wait((int *)word, 0) < 0 &&
				    errno != EAGAIN && errno != EINTR)
					_exit(1);
			}
			asm volatile("" ::: "memory");
			*word = 0;
			futex_wake((int *)word);
		}
		_exit(0);
	}

	for (i = 0; i < ROUNDS; i++) {
		while (*word != 0) {
			if (futex_wait((int *)word, 1) < 0 &&
			    errno != EAGAIN && errno != EINTR) {
				kill(pid, SIGKILL);
				waitpid(pid, NULL, 0);
				return 1;
			}
		}
		asm volatile("" ::: "memory");
		*word = 1;
		futex_wake((int *)word);
	}

	if (waitpid(pid, &st, 0) < 0 || !WIFEXITED(st) ||
	    WEXITSTATUS(st) != 0)
		return 1;
	munmap((void *)word, sizeof(*word));
	return 0;
}

static int fork_storm(void)
{
	pid_t kids[16];
	int i, j, st;

	for (i = 0; i < 16; i++) {
		kids[i] = fork();
		if (kids[i] < 0)
			return 1;
		if (kids[i] == 0) {
			for (j = 0; j < 100; j++) {
				int fd = open("/dev/null", O_RDWR);

				if (fd < 0)
					_exit(1);
				if (write(fd, "x", 1) != 1)
					_exit(1);
				close(fd);
				sched_yield();
			}
			_exit(0);
		}
	}
	for (i = 0; i < 16; i++) {
		if (waitpid(kids[i], &st, 0) < 0 || !WIFEXITED(st) ||
		    WEXITSTATUS(st) != 0)
			return 1;
	}
	return 0;
}

int main(void)
{
	if (futex_pingpong()) {
		printf("FAIL: futex ping-pong did not complete\n");
		return 1;
	}
	printf("PASS: futex ping-pong (%d rounds)\n", ROUNDS);

	if (fork_storm()) {
		printf("FAIL: fork/exec storm\n");
		return 1;
	}
	printf("PASS: fork storm\n");
	return 0;
}
