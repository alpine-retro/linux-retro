/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_ATOMIC_H
#define _ASM_VAX_ATOMIC_H

#ifdef CONFIG_SMP
#error "SMP VAX configurations are not supported"
#endif

/*
 * The base VAX instruction set has no interlocked arithmetic that works on
 * longwords (ADAWI only covers words), so the generic uniprocessor
 * implementation, which masks interrupts around each update, is used.
 */
#include <asm-generic/atomic.h>

#endif /* _ASM_VAX_ATOMIC_H */
