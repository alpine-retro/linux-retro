.. SPDX-License-Identifier: GPL-2.0

=====================================
Hardware matrix: PC-9800 and FM-TOWNS
=====================================

The table lists which facilities the kernel provides and which
machines and emulators exercise them.  "Emulated" means the feature
is modelled closely enough to test the driver; real hardware still
needs to confirm timing-sensitive paths (DMA, FDC, and the 386-only
atomic fallbacks).

=====================================  =====================  ================  ============
Facility                               PC-9800                FM-TOWNS          Notes
=====================================  =====================  ================  ============
CPU floor                              M386                   M386              M486 image runs on all
Interrupt controller                   8259, PC-98 vectors    custom            arch/x86/kernel/pc9800.c
Interval timer                         PIT at 0x71..          PIT channel 4     CH0 lent to TSC calibration only at boot
RTC                                    uPD4993                custom            selection differs from PC/AT
Text console                           GDC 80x25              VGA-compatible    kanji via CONSOLE_KANJI
Graphics                               EGC/GRCG, Cirrus,      VGA, Cirrus       fbdev drivers
                                       Trident
Serial                                 uPD8251 0x30, IRQ4     non-8250, 0xa00   ttyPC0; earlyprintk
Keyboard                               uPD8251 0x41, IRQ1     custom            input layer
Mouse                                  bus mouse              bus mouse         MOUSE_PC98 / towns
Storage                                SCSI 92-pin, IDE,      CD-ROM, SCSI,     see pc98.rst
                                       PCMCIA/CardBus         IC card
Sound                                  WSS, SB16, OPNA        CS4231, OPNA      ALSA drivers
Printer                                old-style port         -                 PC9800_OLDLP
DMA                                    24-bit, 64K boundary   custom            pc9800_dma_caps
=====================================  =====================  ================  ============

Memory map rules
================

PC-9800 conventional memory is reported in the system common area in
128 KiB units and is at most 640 KiB, as on the PC/AT.  Extended
memory obeys one of two layouts:

* ``EXPMMSZ`` below saturation (0x78): ``[1M, 1M + EXPMMSZ*128K)``
  and, if present, ``[16M, 16M + MMSZ16M*1M)``; the 15-16 MiB slice
  does not exist;
* ``EXPMMSZ`` saturated: ``[1M, 16M + MMSZ16M*1M)`` contiguous, the
  15-16 MiB slice being reported through ``MMSZ16M``.

DMA address capability
======================

The 8237-compatible controller uses 24-bit addresses and cannot
cross a 64 KiB boundary.  Machines with extended page registers can
reach above 16 MiB, but the kernel keeps the conservative capability
(``pc9800_dma_caps``: 24 bits, 64 KiB boundary, no extended page)
until a specific model is confirmed; first-round testing should keep
DMA buffers below 16 MiB.  Getting this wrong shows up as random
memory corruption in FDD, SCSI and PCM transfers, not as a clean
failure.

Emulators
=========

=======  ==========================================  ============
Feature  qemu-pc98                                   NP2kai
=======  ==========================================  ============
Machine  -M pc9821 (486-class, IDE, PCI)              PC-9821 models
Memory   system common area, sys16m modeled           system common area
Console  GDC text, EGC framebuffer                    GDC text
Serial   uPD8251 at 0x30                              uPD8251 at 0x30
Storage  IDE (raw image), FDD                          FDD/HDD images
Sound    WSS/SB16/OPNA partially                      OPNA (YM2608)
=======  ==========================================  ============

Both emulators are authoritative only for the modelled subset; a
driver that passes there may still need real-hardware tuning.
