.. SPDX-License-Identifier: GPL-2.0

=====================================
Boot protocol on PC-9800 and FM-TOWNS
=====================================

The usual x86 boot path (16-bit setup, the decompressor and the
32-bit entry protocol described in
Documentation/arch/x86/boot.rst) assumes PC/AT firmware services for
disk, video and memory discovery.  Both retro platforms break one or
more of those assumptions.

PC-9800: no BIOS services at all
================================

The PC-98 BIOS provides no ``int 10h``, ``int 12h``, ``int 13h`` or
``int 15h`` services that a PC/AT boot loader could use.  The 16-bit
setup stage therefore cannot discover memory through the BIOS, and
the loader has to know the disk geometry itself (the kernel's boot
disk hand-off carries a small geometry structure; see
``pc9800_get_boot_disk_geometry()``).

The kernel accepts two kinds of loaders:

* a loader that fills ``struct boot_params``, including an e820
  table, and enters the 32-bit kernel directly.  The e820 table is
  used as-is; this is the only way to describe holes.
* a loader that does not supply an e820 table.  The platform memory
  setup then reads the system common area (0x401, 0x501 and 0x594 in
  the I/O window), see Documentation/arch/x86/retro/pc98.rst.

The 16-bit setup and decompressor stages do run from a bzImage if
the loader can execute them, but the ``earlyprintk=pc98serial``
option covers them only where the 8251 is accessible.

A minimal 32-bit loader used for emulator testing
=================================================

The development harness boots the uncompressed ELF ``vmlinux``
directly from a FAT16 hard-disk image:

* the image is a raw HDI volume (a FAT16 partition with a 4 KiB
  header that qemu-pc98 strips);
* the loader copies the ELF ``PT_LOAD`` segments to their physical
  addresses (all above 1 MiB), zeroes ``.bss`` and jumps to the
  entry point at 0x01000000;
* ``struct boot_params`` is placed as the 32-bit ``boot_params``
  pointer (in ``%esi``) and may supply a two-entry e820 table.

This is not an ABI; it is a small test vehicle that keeps the
firmware out of the picture.  It also means the bzImage stages are
not exercised by normal emulator testing; test them explicitly when
touching ``arch/x86/boot/``.

FM-TOWNS
========

FM-TOWNS loaders supply the memory size in
``boot_params.screen_info.ext_mem_k`` (in MiB); ``CONFIG_X86_TOWNS``
memory setup uses that value rather than any BIOS call.  The early
serial console for the boot stages is enabled with
``earlyprintk=towns`` (UART at 0xa00, 9600 baud).

Kernel command lines used in testing
====================================

PC-9800, serial and GDC consoles both enabled::

    earlyprintk=pc98serial,keep_bootcon console=tty0 console=ttyPC0 \
    root=/dev/ram0 rdinit=/init

The first ``console=`` is the one that receives
``/dev/console``; put the one you can read last on the command line
if you need single-console behaviour.
