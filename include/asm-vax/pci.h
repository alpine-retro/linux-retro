#ifndef _ASM_VAX_PCI_H
#define _ASM_VAX_PCI_H

/*
 * VAX asm/pci.h file.
 *
 * We dont have PCI busses on vaxes, but since someone added in an
 * #include <linux/pci.h> to drivers/scsi/hosts.h at or around 2.4.3,
 * without encasing it in a #ifdef CONFIG_PCI we need this stub file
 * to prevent the compilation dying as we compile the scsi routines.
 *
 * atp Mar 2002
 */

#define PCI_DMA_BUS_IS_PHYS     (0)

#endif /* _ASM_VAX_PCI_H */
