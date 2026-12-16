/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
#ifndef _ASM_VAX_SIGNAL_H
#define _ASM_VAX_SIGNAL_H

#include <linux/types.h>

/*
 * VAX signal handlers return through a restorer trampoline placed on the
 * user stack, so SA_RESTORER is part of the architecture ABI.
 */
#define SA_RESTORER	0x04000000

#include <asm-generic/signal.h>

#ifndef __KERNEL__
#define NSIG		32
#endif

#endif /* _ASM_VAX_SIGNAL_H */
