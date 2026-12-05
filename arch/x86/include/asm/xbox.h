/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Based on the mach-xbox architecture hooks in the xbox-linux 2.6.16
 * patch.  The original headers carried no copyright notice.
 */
#ifndef _ASM_X86_XBOX_H
#define _ASM_X86_XBOX_H

#include <linux/init.h>

#ifdef CONFIG_X86_XBOX
void xbox_detect(void);
void __init xbox_init_platform(void);
#else
static inline void xbox_detect(void) { }
static inline void __init xbox_init_platform(void) { }
#endif

#endif /* _ASM_X86_XBOX_H */
