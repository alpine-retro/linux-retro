// SPDX-License-Identifier: GPL-2.0-or-later
/*
 *  setup.c, Board setup for the remaining VR41xx Windows CE handhelds.
 *
 *  The VR41xx platform code (SIU at 0x0c000000/0x0f000800, VRC4171 at its
 *  fixed I/O window, ICU/BCU/CMU/GIU) is shared by every machine.  What a
 *  board file has to supply is the physical base of the ISA-like I/O
 *  window used by CF/IDE and the size of that window.
 *
 *  Hardware references:
 *   - NetBSD hpcmips conf/VR41XX and the supported-machines table;
 *   - the existing casio-e55 (0x1400c000) and ibm-workpad (0x15000000)
 *     board files for the two known-good values.
 *
 *  The values below are best-effort: the exact I/O window base and RAM
 *  size of each model still need confirmation on real hardware.
 */
#include <linux/init.h>
#include <linux/ioport.h>

#include <asm/io.h>

#if defined(CONFIG_VR41XX_CASIO_PPET) || \
	defined(CONFIG_VR41XX_CASIO_EXXX) || \
	defined(CONFIG_VR41XX_CASIO_BE)
#define HPC_IO_BASE	0x1400c000
#elif defined(CONFIG_VR41XX_FUJITSU) || \
	defined(CONFIG_VR41XX_NEC_MCCS) || \
	defined(CONFIG_VR41XX_NEC_MCR3XX) || \
	defined(CONFIG_VR41XX_NEC_MCR4XX) || \
	defined(CONFIG_VR41XX_NEC_SIGMARION) || \
	defined(CONFIG_VR41XX_NEC_MCR7XX) || \
	defined(CONFIG_VR41XX_NEC_MOBILEPRO)
#define HPC_IO_BASE	0x15000000
#else
#define HPC_IO_BASE	0x14000000
#endif

#define HPC_IO_SIZE	0x04000000

static int __init vr41xx_hpc_pda_setup(void)
{
	set_io_port_base(KSEG1ADDR(HPC_IO_BASE));
	ioport_resource.start = 0;
	ioport_resource.end = HPC_IO_SIZE - 1;

	return 0;
}

arch_initcall(vr41xx_hpc_pda_setup);
