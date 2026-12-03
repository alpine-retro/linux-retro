// SPDX-License-Identifier: GPL-2.0
/*
 * Unload and reload a CJK provider module and verify that the
 * registry listing follows the module lifetime: the provider must
 * disappear when the module is unloaded and come back when it is
 * loaded again.  Skipped when the provider is built in, when there
 * is nothing to unload with, or when modprobe is unavailable.
 *
 * usage: module_lifecycle [debugfs-root] [module] [provider]
 */
#include "cjk_util.h"
#include <sys/wait.h>

static int provider_listed(const char *path, const char *name)
{
	char buf[4096];

	if (read_file(path, buf, sizeof(buf)) < 0)
		return 0;
	return strstr(buf, name) != NULL;
}

static int run_modprobe(const char *flag, const char *mod)
{
	pid_t pid = fork();
	int status;

	if (pid < 0)
		return -1;
	if (!pid) {
		execlp("modprobe", "modprobe", "-q", flag, mod, (char *)NULL);
		_exit(127);
	}
	if (waitpid(pid, &status, 0) < 0)
		return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int main(int argc, char **argv)
{
	const char *root = cjk_root(argc, argv);
	const char *mod = argc > 2 ? argv[2] : "cjkfont-bmp16";
	const char *prov = argc > 3 ? argv[3] : "bmp16";
	char path[256];

	if (cjk_stats_path(root, path, sizeof(path)) < 0) {
		printf("SKIP: %s not available\n", path);
		return KSFT_SKIP;
	}

	run_modprobe("-r", mod);
	if (provider_listed(path, prov)) {
		printf("SKIP: provider %s is built in, cannot test lifecycle\n",
		       prov);
		return KSFT_SKIP;
	}
	printf("unloaded: %s gone from registry\n", prov);

	if (run_modprobe("", mod) != 0 &&
	    !provider_listed(path, prov)) {
		printf("SKIP: modprobe %s not available\n", mod);
		return KSFT_SKIP;
	}
	if (!provider_listed(path, prov)) {
		printf("FAIL: %s not in registry after modprobe %s\n",
		       prov, mod);
		return 1;
	}
	printf("loaded: %s present in registry\n", prov);

	run_modprobe("-r", mod);
	if (provider_listed(path, prov)) {
		printf("FAIL: %s still in registry after unload\n", prov);
		return 1;
	}

	run_modprobe("", mod);
	if (!provider_listed(path, prov)) {
		printf("FAIL: %s not restored after reload\n", prov);
		return 1;
	}

	printf("PASS: provider follows module lifetime\n");
	return 0;
}
