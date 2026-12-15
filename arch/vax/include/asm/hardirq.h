/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_HARDIRQ_H
#define _ASM_VAX_HARDIRQ_H

#include <asm-generic/hardirq.h>

/* Enough space to represent our 384 IRQs. */
#define HARDIRQ_BITS	10

/*
 * The hardirq mask has to be large enough to have space for potentially all
 * IRQ sources in the system nesting on a single CPU.
 */
#if (1 << HARDIRQ_BITS) < NR_IRQS
# error "HARDIRQ_BITS is too low!"
#endif

#endif /* _ASM_VAX_HARDIRQ_H */
