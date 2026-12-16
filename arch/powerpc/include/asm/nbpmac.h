/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef _ASM_POWERPC_NBPMAC_H
#define _ASM_POWERPC_NBPMAC_H

#include <linux/io.h>
#include <linux/types.h>

#define NBPMAC_PDM_DMA_SIZE		0x40000

#define NBPMAC_PDM_MACE_RX_OFFSET	0x00000
#define NBPMAC_PDM_MACE_RX_SIZE		0x0c000
#define NBPMAC_PDM_MACE_TX0_OFFSET	0x14000
#define NBPMAC_PDM_MACE_TX1_OFFSET	0x14800

#define NBPMAC_PDM_SCC_A_TX_OFFSET	0x20000
#define NBPMAC_PDM_SCC_A_RX_OFFSET	0x26000
#define NBPMAC_PDM_SCC_B_TX_OFFSET	0x24000
#define NBPMAC_PDM_SCC_B_RX_OFFSET	0x22000

#define NBPMAC_PDM_AUDIO_IN0_OFFSET	0x0c000
#define NBPMAC_PDM_AUDIO_IN1_OFFSET	0x0e000
#define NBPMAC_PDM_AUDIO_OUT0_OFFSET	0x10000
#define NBPMAC_PDM_AUDIO_OUT1_OFFSET	0x12000

phys_addr_t nbpmac_pdm_dma_phys(void);
void __iomem *nbpmac_pdm_dma_virt(void);

#endif /* _ASM_POWERPC_NBPMAC_H */
