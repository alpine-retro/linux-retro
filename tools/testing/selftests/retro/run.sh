#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Run the retro platform self tests.  Each test exits with 0 on pass,
# 1 on failure and 4 (KSFT_SKIP) when the facility it tests is not
# present, in which case it is reported as skipped.

TESTS="atomic/atomic_stress exception/exception timer/timer irq/irq dma/dma serial/serial framebuffer/fb storage/storage"

# Optional suites; benchmarks just print CSV and always pass/skip.
TESTS="$TESTS cjk/provider cjk/module_lifecycle cjk/unicode_mirror cjk/width_policy cjk/font_fallback"
TESTS="$TESTS benchmark/glyph_lookup benchmark/glyph_cache benchmark/console_scroll benchmark/framebuffer_copy benchmark/decompress"

pass=0
fail=0
skip=0

for t in $TESTS; do
	if [ ! -x "$t" ]; then
		echo "not found: $t"
		fail=$((fail + 1))
		continue
	fi
	"$t"
	rc=$?
	case $rc in
	0)
		echo "ok: $t"
		pass=$((pass + 1))
		;;
	4)
		echo "skip: $t"
		skip=$((skip + 1))
		;;
	*)
		echo "not ok: $t (exit $rc)"
		fail=$((fail + 1))
		;;
	esac
done

echo "retro selftests: $pass passed, $fail failed, $skip skipped"

[ "$fail" -eq 0 ]
