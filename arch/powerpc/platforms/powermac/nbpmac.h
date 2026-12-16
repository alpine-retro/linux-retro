#ifndef _PPC_KERNEL_PMAC_NUBUS_H
#define _PPC_KERNEL_PMAC_NUBUS_H

#include <linux/io.h>
#include <linux/types.h>
#include <asm/nbpmac.h>

/* PDM */
extern void __init pmac_pdm_init(void);
extern void __init nbpmac_pdm_dma_alloc(void);

/* PowerBook */
extern void __init pmac_m2_init(void);
extern void __init nbpbook_exp_init(void);

/* Performa 5/6200 */
extern void __init pmac_pfm_init(void);
extern void __init pfm_vlk_init(void);

extern int __init nbpmac_pic_probe(void);

#endif /* _PPC_KERNEL_PMAC_NUBUS_H */
