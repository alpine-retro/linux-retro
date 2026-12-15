/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_BUG_H
#define _ASM_VAX_BUG_H

/*
 * There is nothing clever to do here: "bugw $0" raises a reserved operand
 * fault, which the kernel reports as a BUG, so the generic implementation is
 * all that is needed.
 */
#include <asm-generic/bug.h>

#endif /* _ASM_VAX_BUG_H */
