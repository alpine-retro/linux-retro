// SPDX-License-Identifier: GPL-2.0-only
#ifndef _GS_H_
#define _GS_H_

#include <linux/types.h>

int     GS_pt_tempo_set(int division, int tempo);
int     GS_pt_init(clock_t clk);
int     GS_pt_getClock(clock_t clk);

#define FM_CLOCK_TCK 200
#endif
