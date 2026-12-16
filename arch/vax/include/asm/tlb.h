/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _VAX_TLB_H
#define _VAX_TLB_H

/*
 * The VAX TLB is small and fully invalidated by TBIA, so the generic
 * mmu_gather code, driven by flush_tlb_range(), does the right thing.
 */
#include <asm-generic/tlb.h>

#endif /* _VAX_TLB_H */
