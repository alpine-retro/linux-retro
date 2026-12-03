// SPDX-License-Identifier: GPL-2.0
/*
 * Exercise the exception entry paths that the very first 386 kernels
 * had to get right: INT3 (breakpoint), the trap flag single-step and
 * hardware breakpoints through DR0.
 */
#define _GNU_SOURCE
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/types.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <unistd.h>

#define KSFT_SKIP 4

static volatile int got_sig;
static volatile int got_code;

static void trap_handler(int sig, siginfo_t *si, void *ctx)
{
	(void)ctx;
	got_sig = sig;
	got_code = si->si_code;
}

static void install_handler(void)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_sigaction = trap_handler;
	sa.sa_flags = SA_SIGINFO;
	sigemptyset(&sa.sa_mask);
	if (sigaction(SIGTRAP, &sa, NULL) < 0) {
		perror("sigaction");
		exit(1);
	}
}

static int test_int3(void)
{
	got_sig = 0;
	got_code = 0;
	asm volatile("int3" ::: "memory");
	if (got_sig != SIGTRAP) {
		printf("FAIL: int3 did not raise SIGTRAP\n");
		return 1;
	}
	printf("PASS: int3 (si_code %d)\n", got_code);
	return 0;
}

static int test_single_step(void)
{
	got_sig = 0;
	got_code = 0;
	/*
	 * Set TF, execute one nop.  The CPU raises #DB after the nop;
	 * the kernel translates that into SIGTRAP with TRAP_TRACE.
	 * TF is not cleared by signal delivery, so the instructions
	 * that clear it also each take one more trap; the popf below
	 * ends the chain.
	 */
#ifdef __x86_64__
	asm volatile("pushfq\n\t"
		     "orq $0x100, (%%rsp)\n\t"
		     "popfq\n\t"
		     "nop\n\t"
		     "pushfq\n\t"
		     "andq $~0x100, (%%rsp)\n\t"
		     "popfq\n\t"
		     ::: "memory", "cc");
#else
	asm volatile("pushfl\n\t"
		     "orl $0x100, (%%esp)\n\t"
		     "popfl\n\t"
		     "nop\n\t"
		     "pushfl\n\t"
		     "andl $~0x100, (%%esp)\n\t"
		     "popfl\n\t"
		     ::: "memory", "cc");
#endif
	if (got_sig != SIGTRAP) {
		printf("FAIL: single step did not raise SIGTRAP\n");
		return 1;
	}
	printf("PASS: single step (si_code %d)\n", got_code);
	return 0;
}

static __attribute__((noinline, used)) void breakpoint_target(void)
{
	asm volatile("" ::: "memory");
}

static int test_dr0(void)
{
	pid_t pid;
	int st;
	long dr7;

	pid = fork();
	if (pid < 0) {
		perror("fork");
		return 1;
	}
	if (pid == 0) {
		if (ptrace(PTRACE_TRACEME, 0, 0, 0) < 0)
			_exit(2);
		raise(SIGSTOP);
		breakpoint_target();
		_exit(0);
	}

	if (waitpid(pid, &st, 0) < 0 || !WIFSTOPPED(st))
		return 1;

	if (ptrace(PTRACE_POKEUSER, pid,
		   offsetof(struct user, u_debugreg[0]),
		   (void *)(unsigned long)breakpoint_target) < 0) {
		printf("SKIP: PTRACE_POKEUSER DR0 not supported\n");
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
		return KSFT_SKIP;
	}
	dr7 = ptrace(PTRACE_PEEKUSER, pid,
		     offsetof(struct user, u_debugreg[7]), 0);
	dr7 |= 1;	/* local enable DR0, execute, one byte */
	if (ptrace(PTRACE_POKEUSER, pid,
		   offsetof(struct user, u_debugreg[7]),
		   (void *)(unsigned long)dr7) < 0) {
		printf("SKIP: PTRACE_POKEUSER DR7 not supported\n");
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
		return KSFT_SKIP;
	}

	if (ptrace(PTRACE_CONT, pid, 0, 0) < 0)
		return 1;
	if (waitpid(pid, &st, 0) < 0)
		return 1;
	if (!WIFSTOPPED(st) || WSTOPSIG(st) != SIGTRAP) {
		printf("FAIL: DR0 breakpoint did not fire\n");
		kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
		return 1;
	}
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	printf("PASS: DR0 execute breakpoint\n");
	return 0;
}

int main(void)
{
	int rc = 0, dr;

	install_handler();
	rc |= test_int3();
	rc |= test_single_step();
	dr = test_dr0();
	if (dr != KSFT_SKIP)
		rc |= dr;
	return rc ? 1 : 0;
}
