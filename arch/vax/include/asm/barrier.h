/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_BARRIER_H
#define _ASM_VAX_BARRIER_H

/*
 * mb is the Alpha instruction that serialises memory operations.  According
 * to a software note in section 5.5.4 of part I of the Alpha architecture
 * handbook (p/no ey-l520e-dp), the VAX does not need anything of the sort.
 */
#define mb()	__asm__ __volatile__("" : : : "memory")
#define rmb()	mb()
#define wmb()	mb()

#include <asm-generic/barrier.h>

#endif /* _ASM_VAX_BARRIER_H */
