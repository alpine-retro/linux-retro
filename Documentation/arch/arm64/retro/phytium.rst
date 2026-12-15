.. SPDX-License-Identifier: GPL-2.0

======================================
Phytium FT-1500A/4 (``ARCH_PHYTIUM``)
======================================

The FT-1500A is the first ARMv8 SoC designed by Phytium.  The /4 variant
has four cores, a GICv3 with ITS at 0x29800000, two DesignWare 8250 UARTs,
two DesignWare I2C controllers, two GMAC ethernet controllers and one PCIe
host bridge.  There is no PSCI: the firmware hands the secondary cores to
Linux through the spin-table protocol, with the release address at
0x8007fff0, and power off and reset are two GPIO pins.

Device trees
============

Three boards are described, all in ``arch/arm64/boot/dts/phytium/``:

``ft1500a4-simple.dtb``
   The SoC alone: console on the first UART, PCIe, PMU, no ethernet.

``ft1500a4-simple-altpci.dtb``
   The same, with both GMACs enabled (``snps,dwmac``), the second UART and
   a PCIe window that differs from the first board.

``ft1500a4-pc.dtb``
   The PC-style board: two I2C buses with a DS1307 RTC on the first, both
   GMACs, a 32-entry interrupt map on the SoC bus and a larger PCIe I/O
   window.

The device trees come from the vendor, through saeziae's 2022 out-of-tree
patch; they are kept close to their original shape, with the phandles and
the redundant ``linux,phandle`` properties left in place.  Two known
problems are carried as well:

 * the ``interrupt-map`` on the ``soc`` node of ``ft1500a4-pc.dtb`` is
   unused: every device resolves its ``interrupts`` directly against the
   GIC.  Its entries do not match the mask, and the GMAC nodes on that
   board have one-cell ``interrupts`` that no GIC binding can resolve.

 * ``snps,abl`` is not a known property.  Chen Baozi's 2015 series
   proposed it for the AXI burst length; what was merged upstream instead
   is ``snps,blen``, which only the dwmac4 and gmac5 glue honours, so the
   property is inert here.

A SoC ``.dtsi`` plus three board files, as in Chen Baozi's 2015 series,
would be the upstream shape for these; the port keeps the vendor's flat
files until someone can test the split on hardware.

Power off and restart
=====================

The SoC has no reset controller and no PSCI calls.  Both are wired to pins
13 and 14 of the GPIO block at 0x28006000, which is why
``arch/arm64/kernel/phytium-ft1500a.c`` programs those two pins directly:
both lines idle as hardware-driven inputs, the sequence drives them high,
switches them to software-driven outputs and then pulls one of them -
pin 13 for power off, pin 14 for reset.  The code registers itself as a
restart handler and installs ``pm_power_off``, but only on a
``phytium,ft-1500a`` machine.

Booting
=======

The loader takes a U-Boot image at 0x80080000, so ``CONFIG_ARCH_PHYTIUM``
adds a ``uImage`` target to ``arch/arm64/boot/Makefile`` that uses the
generic ``cmd_uimage`` rule with that load address.  ``make uImage`` needs
``mkimage`` in ``$PATH``.  An ``Image`` loaded at 0x80080000 works just as
well if the loader accepts a raw image.

Configuration
=============

``CONFIG_ARCH_PHYTIUM=y`` in ``arch/arm64/configs/defconfig`` is enough to
build the three DTBs; the drivers they use (``SERIAL_8250_DW``,
``I2C_DESIGNWARE_PLATFORM``, ``STMMAC_ETH``, ``PCI_HOST_GENERIC``,
``ARM_GIC_V3_ITS``) are already selected there.

Status
======

The port was assembled from two out-of-tree sources and checked by
compiling: the three DTBs build with 6.12.117 and
``arch/arm64/kernel/phytium-ft1500a.o`` compiles.  Nothing here has been
booted on an FT-1500A/4 - no hardware was available - so the GPIO
power-off sequence, the absence of PSCI and the ``uImage`` load address
are as reported by saeziae, not as observed here.
