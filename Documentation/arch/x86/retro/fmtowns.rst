.. SPDX-License-Identifier: GPL-2.0

==============================
Fujitsu FM-TOWNS support
==============================

FM-TOWNS machines are selected at compile time with::

    CONFIG_X86_TOWNS=y

which depends on ``X86_32`` and ``X86_EXTENDED_PLATFORM`` and cannot
be combined with ``CONFIG_X86_PC9800``.  ``CONFIG_M486`` is the
configuration validated under TOWNSEMU; with ``CONFIG_M386`` the same
kernel runs on the original 386-based models.

The platform differs from the PC/AT in its peripheral set rather
than in the CPU: the built-in CD-ROM is driven by ``CONFIG_TOWNS_CD``,
SCSI by ``CONFIG_SCSI_FM``, IC cards by ``CONFIG_FMICCARD``, the
keyboard by ``CONFIG_KEYBOARD_TOWNS``, and the serial port is a
non-8250 UART handled by ``CONFIG_SERIAL_TOWNS``.

Memory size is passed in through the platform setup
(``CONFIG_X86_TOWNS`` provides it where the PC/AT probe cannot), and
the console supports kanji through ``CONFIG_CONSOLE_KANJI`` with a
user-loadable font; see Documentation/arch/towns/ for the details of
each device and for the historical documentation set imported from
the Linux Towns project.

For build and boot instructions see
Documentation/arch/x86/retro/bringup.rst; ``make ARCH=i386
towns_defconfig`` produces the minimal configuration validated under
TOWNSEMU.
