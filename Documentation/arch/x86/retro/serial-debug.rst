.. SPDX-License-Identifier: GPL-2.0

==========================================
Serial consoles and KGDB on retro machines
==========================================

NEC PC-9800
===========

The built-in serial port is a uPD8251 USART, not an 8250:

======  ==========================================
0x30    data
0x32    status (read) / command (write)
0x33    modem status
0x75    PIT channel 2, used as the baud clock
IRQ 4   interrupt (PC-98 interrupt controller)
======  ==========================================

``CONFIG_SERIAL_PC98_8251`` registers the port as ``ttyPC0``;
``CONFIG_SERIAL_PC98_8251_CONSOLE`` allows
``console=ttyPC0``.

Early console
-------------

``earlyprintk=pc98serial`` programs the 8251 at 9600 baud and
registers a polling console named ``earlypc98ser``.  The same option
covers the boot stages (16-bit setup and decompressor) when a
bzImage is booted; on the ELF test harness only the kernel early
console is used.

The early console also implements the console read callback, so
``kgdboc_earlycon=earlypc98ser`` can pick up GDB packets before the
tty driver exists, and ``kgdboc=ttyPC0,9600`` takes over afterwards.

The GDC text console has its own polling early console,
``earlyprintk=pc9800`` (name ``earlypc98``).

KGDB
----

The debug profile fragment ``arch/x86/configs/pc98_debug.config``
adds KGDB over the serial port, KDB, debug symbols and GDB scripts,
and switches the kernel to full DWARF debug info::

    make ARCH=i386 pc98_defconfig
    scripts/kconfig/merge_config.sh -m -O <builddir> <builddir>/.config \
            arch/x86/configs/pc98_debug.config
    make ARCH=i386 olddefconfig

Boot with::

    earlyprintk=pc98serial kgdboc_earlycon=earlypc98ser \
    kgdboc=ttyPC0,9600 kgdbwait

and connect from the host::

    gdb vmlinux
    (gdb) target remote /dev/ttyUSB0

FM-TOWNS
========

The FM-TOWNS UART is not 8250-compatible either; its line status
register sits at the mode-register offset and the baud rate is
derived from PIT channel 4.  ``CONFIG_SERIAL_TOWNS`` drives it, and
``earlyprintk=towns`` enables the boot-stage console at 0xa00,
9600 baud.
