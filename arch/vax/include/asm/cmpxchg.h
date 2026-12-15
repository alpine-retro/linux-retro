/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_CMPXCHG_H
#define _ASM_VAX_CMPXCHG_H

/*
 * There is no compare-and-swap instruction in the base VAX instruction set,
 * so use the generic uniprocessor implementation which disables interrupts
 * around the access.
 */
#include <asm-generic/cmpxchg.h>

#endif /* _ASM_VAX_CMPXCHG_H */
