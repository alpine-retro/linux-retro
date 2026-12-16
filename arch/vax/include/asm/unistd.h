/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_UNISTD_KERNEL_H
#define _ASM_VAX_UNISTD_KERNEL_H

/*
 * The VAX uses the generic 32 bit system call table, which routes
 * __NR_clone to sys_clone.  That one is only built when an architecture
 * asks for it, since most of them provide clone() themselves.
 */
#define __ARCH_WANT_SYS_CLONE

#include <uapi/asm/unistd.h>

#endif /* _ASM_VAX_UNISTD_KERNEL_H */
