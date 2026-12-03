.. SPDX-License-Identifier: GPL-2.0

========================================
Building and booting a retro x86 kernel
========================================

Build profiles
==============

=======  ==========================================================
Profile  Contents
=======  ==========================================================
full     pc98_defconfig: 486-class machine, storage, sound, GDC
         console with kanji, serial, input, printer port
386      pc98_386_defconfig: the same feature set for an 80386
         floor
debug    pc98_defconfig plus pc98_debug.config: KGDB, KDB,
         DWARF symbols, GDB scripts, LKDTM
=======  ==========================================================

Build one of them with::

    make ARCH=i386 pc98_defconfig
    make ARCH=i386 -j4

For the debug profile merge the fragment before building::

    scripts/kconfig/merge_config.sh -m -O <builddir> <builddir>/.config \
            arch/x86/configs/pc98_debug.config
    make ARCH=i386 olddefconfig

FM-TOWNS equivalent: ``make ARCH=i386 towns_defconfig``; device
specifics are described in Documentation/arch/towns/.

Booting under qemu-pc98
=======================

qemu-pc98 boots PC-98 disk images directly.  The development harness
puts the uncompressed ELF ``vmlinux`` on a FAT16 HDI volume and
enters it through a small 32-bit loader (see
Documentation/arch/x86/retro/boot-protocol.rst)::

    qemu-system-i386 -M pc9821 -m 64M \
        -L <qemu-pc98-install>/share/qemu \
        -drive if=ide,format=raw,file=disk.img \
        -serial file:serial.log -display none -monitor none

A suitable command line for both consoles::

    earlyprintk=pc98serial,keep_bootcon console=tty0 console=ttyPC0 \
    loglevel=8 root=/dev/ram0 rdinit=/init

Expected early output on the serial log::

    printk: legacy bootconsole [earlypc98ser0] enabled
    Console: colour PC-98-TEXT 80x25
    printk: legacy console [tty0] enabled
    printk: legacy console [ttyPC0] enabled
    ...
    VFS: Cannot open root device "ram0" or unknown-block(0,0)

The VFS line is the expected end of a boot-test with no root
filesystem; what matters is that the kernel reaches ``mount_root``
without warnings.

Troubleshooting
===============

No serial output
    Check ``earlyprintk=pc98serial,keep_bootcon`` on the kernel
    command line, the 8251 cable (PC-98 pinout is not RS-232C
    pin-compatible with the PC/AT DB-9), and 9600 8n1 on the host.

Memory size is wrong
    Use a loader-supplied e820 table, or check the system common
    area values with the debug profile.  A 15-16 MiB hole appears
    only when EXPMMSZ is saturated; see
    Documentation/arch/x86/retro/pc98.rst.

Garbled kanji
    Kanji cells are JIS byte pairs stored in two adjacent GDC cells;
    the user-space side must use the EUC-JP (``CONSOLE_KANJI_EUC``)
    or Shift-JIS mapping that matches the loaded keymap.

Warnings from the clock or TSC code
    The platform hooks must be installed before ``setup_arch()``
    runs the memory setup; if you see PC/AT port accesses
    (0x61, PIT channel 2 system-speaker gating) the platform
    selection did not take effect.  Check that ``CONFIG_X86_PC9800``
    is set and that the kernel was not built for a PC/AT platform.

KGDB
====

Use the debug profile; boot with ``kgdboc_earlycon=earlypc98ser
kgdboc=ttyPC0,9600 kgdbwait`` and connect GDB to the host serial
port.  See Documentation/arch/x86/retro/serial-debug.rst.
