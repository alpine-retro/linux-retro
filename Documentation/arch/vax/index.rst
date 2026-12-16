.. SPDX-License-Identifier: GPL-2.0

=========================
VAX architecture support
=========================

This directory holds the notes that came with the 2.6-era Linux/VAX port.
They describe the machine and the design decisions of the port itself
rather than a finished, supported architecture, and they are kept in
their original plain text form until the port is brought up again.

Memory management
=================

``memory.txt``
	The VAX memory map, the 512 byte hardware "pagelet", the system
	page table and the process page table slots.

``task-memory.txt``
	How user address space is carved up between the P0 and P1 regions
	and what that costs.

``xdelta.txt``
	Notes on the XDELTA debugger stub.

CPU and buses
=============

``cpu.txt``
	The CPU types the port knows about (KA410 through KA660) and how
	they are told apart by SID/SIDEX.

``interrupts.txt``, ``ka43-interrupts.txt``
	The SCB based interrupt and exception model, and the machine check
	frames of the KA43 in particular.

``assembler.txt``
	Notes on the VAX assembler syntax used by the port.

System calls and userland
=========================

``syscall.txt``
	The ``chmk`` based system call entry and the argument checking
	that goes with it.

``userland.txt``
	What a VAX Linux userland needs, including the status of the
	libc ports.

``README``
	The original getting started notes, including the toolchain
	versions of the time.  These are historical: binutils and GCC
	support ``vax-linux`` natively now.

``keep_an_eye_on.txt``
	Things that were known to be fragile in the 2.6 port.
