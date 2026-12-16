.. SPDX-License-Identifier: GPL-2.0

=========================================
Fujitsu FMR (FMR-60, FMR-70, FMR-80)
=========================================

``CONFIG_X86_FMR`` selects the 32-bit Fujitsu FMR series.  It depends on
``X86_32`` and ``X86_EXTENDED_PLATFORM`` and is mutually exclusive with
``X86_PC9800``, ``X86_TOWNS`` and ``X86_XBOX``.

This is a **bring-up port**.  What works today is the boot path, the
interrupt controllers and the interval timer, the battery-backed clock,
the SCSI host and the text console: a loader can hand a bzImage to the
kernel, the 16-bit setup stage programs the machine and prints to the
8251 serial port at 0xa00, the 8259 pair and the interval timer deliver
IRQ0, timekeeping runs on the 8253 clocksource, the MSM58321 supplies the
wall clock as ``/dev/rtc0``, a SCSI disk carries a root filesystem, and
the character and attribute planes carry a normal virtual terminal with
the keyboard attached, and a 2HD floppy is a block device::

	VFS: Mounted root (iso9660 filesystem) readonly on device 8:1.
	devtmpfs: mounted
	Run /init as init process

Still missing are interrupts (SCSI and floppy are both polled), the
framebuffer, and the battery-backed RAM; nothing here has been tried on
real hardware.

A working configuration is ``arch/x86/configs/fmr_defconfig``.  Three
options in it are not optional on this machine:

* ``CONFIG_M386``: the FMR-70 is a 386SX, and a kernel built for a
  higher CPU panics in ``arch_cpu_finalize_init()``.
* ``CONFIG_MATH_EMULATION`` (which needs ``CONFIG_MODIFY_LDT_SYSCALL``):
  neither the 386SX nor the 486SX has an x87, and without emulation
  ``fpu__init_system_early_generic()`` parks the boot CPU in an
  ``hlt`` loop.
* ``CONFIG_HZ_100``: at HZ=1000 a single tick costs about 3,400
  instructions here (``timekeeping_advance``, ``rcu_sched_clock_irq``,
  ``sched_tick``, ``hrtimer_run_queues``, plus ``div_s64_rem`` and
  ``cmpxchg8b_emu`` on a 386), which saturates the CPU and stops the
  boot making progress after ``Mountpoint-cache hash table entries``.
  Measurements: 436,069 instructions in seven emulated frames, all of
  them inside the interrupt and scheduler paths.

Register numbers quoted here were taken from the cscp-linux ``fmr70``
machine (``src/vm/fmr50/``) and have not been checked against FMR
hardware documentation.

Boot protocol
=============

An FMR has no PC/AT firmware, no ``int 10h``/``int 12h``/``int 13h``/
``int 15h``/``int 16h``/``int 1ah`` and no boot sector: the on-board IPL
reads an *IPL image* from the boot medium, copies it to physical 0xb0000
and enters it at ``b000:0004`` with::

	CS:IP	b000:0004
	SS:SP	f7a0:057e
	AX	0x00ff (floppy) or 0xffff (hard disk)
	BX	2 (floppy) or 1 (hard disk)
	CX	0
	IF	clear

The IPL image is a *loader*; booting Linux is the loader's job.  This port
expects the loader to:

* place the real-mode setup block at 0x10000.  Its length is
  ``setup_sects + 1`` sectors, where ``setup_sects`` is the byte at image
  offset 0x1f1 (0x1f means 32 sectors, not 0);
* place the compressed kernel at 0x100000, the ``code32_start`` value in
  the setup header (offset 0x214);
* write ``type_of_loader`` (offset 0x210) = 0xff, "unknown loader";
* set ``loadflags`` (offset 0x211) bit 7, ``CAN_USE_HEAP``, and provide
  ``heap_end_ptr`` (offset 0x224), or leave ``loadflags`` alone and let
  the kernel warn that no heap is available;
* store the kernel command line below 1 MiB and write its linear address to
  ``cmd_line_ptr`` (offset 0x228);
* jump to ``1020:0000`` (linear 0x10200) with ``ds = es = ss = 0x1000``,
  ``sp`` at the top of the heap (``heap_end_ptr`` plus 0x200) and
  interrupts disabled.

Offsets are relative to the start of the setup block, that is 0x10000.  The
kernel copies the setup header into its own zero page itself, so a loader
must write into the loaded image, not into a "boot_params" pointer.

The kernel then, unlike a PC/AT kernel:

* writes port 0x20 = 0x30 (``arch/x86/boot/fmr.c``): the 32-bit address
  mask, and main RAM over the 0x0f8000-0x0fffff window, which otherwise
  shows the character planes and the IPL ROM.  The CPU starts with a 20-bit
  mask and the compressed kernel lives at 0x100000, so this has to happen
  before anything above 1 MiB is touched;
* programs both 8259s itself (master 0x00/0x02, slave 0x10/0x12, vector base
  0x20/0x28, slave on IR7) and masks everything but the cascade line.  The
  firmware leaves them at 0x40/0x48.  It does **not** use the generic PC/AT
  writes to 0x21 and 0xa1: on the FMR 0x21 is a read-only CPU register and
  0xa1 is the DMA channel select register;
* clears the interval timer gate (port 0x60 = 0x80) so nothing raises IRQ0;
* runs no A20 gate probe, no coprocessor reset, no PC/AT NMI-disable write
  to 0x70 (that is the RTC data port here) and no FM-TOWNS 0x480 window
  write.

The address-mask write has a side effect in the cscp-linux machine that
matters for the loader contract: the pseudo-BIOS fills all 256 interrupt
vectors with ``ffff:0008``, and once RAM covers 0x0f8000-0x0fffff that
vector points into RAM, not into the IPL ROM.  Only ``int 0x93`` - the disk
service, which the emulator intercepts in C++ before fetching the vector -
still works.  A loader must therefore not call any other BIOS service after
it has opened the mask, and neither does the kernel.

Early console
=============

``earlyprintk=fmr`` selects the built-in 8251 at 0xa00, 9600 8n1, with the
status register at 0xa02 (bit 0 = transmit ready) and the baud rate
generated by 8253 #1 channel 1 at 0x52 from control port 0x56.
``earlyprintk=serial`` and ``earlyprintk=ttyS0`` select the same port, and
``console=uart8250,io,0xa00`` works too.  The port is the same one the
FM-TOWNS port uses, but the FMR does not decode the FM-TOWNS interrupt
reason/enable registers at 0xa06/0xa08 in the emulator, so only polled
output is available and the "no interrupt" write that
``early_serial_init()`` inherits from the FM-TOWNS branch lands on an
undecoded port.

Example command line::

	earlyprintk=fmr debug ignore_loglevel

Interrupts
==========

Both 8259s are the standard pair: master at 0x00/0x02 with the vectors
from 0x20, slave at 0x10/0x12 with the vectors from 0x28, cascaded on
master IR2.  Linux programs them as it programs any AT, and with no
ELCR to read they stay in the 8259s' default edge mode.  Nothing on this
machine claims IRQ6 or IRQ8 - the battery clock is polled and there is no
CMOS RTC - so both are free for the drivers.

What separates the two devices is what clearing the line takes:

* the floppy controller is on IRQ6, and its acknowledge is a read of the
  status register at 0x200: the request stays up until somebody takes it
  while the controller is not busy.  That read is what the driver wants
  anyway - it carries the error bits of the command that just finished -
  so the interrupt costs nothing.  ``fmrfd`` uses it;

* the SCSI adapter is on IRQ8, and its acknowledge is a byte handshake:
  the line is the REQ line itself and only drops when the initiator's ACK
  pulse makes the target hand over the next byte.  ``fmrscsi`` moves that
  byte in the handler, in both directions, from the CDB phase onward -
  see the SCSI section.  A data phase is the one stretch with no
  interrupt at all: the controller asserts DRQ there, and the machine
  does not wire the DMA controller's terminal count to any interrupt
  input, so a transfer is completed by reading that count.

The emulated 8259 mirrors the input line into its request register
instead of latching an edge, so a service routine that does not clear its
source is entered again after the next end of interrupt.  The one driver
that uses its line clears the source inside the handler.

Interrupt controllers
=====================

Two 8259As: master at 0x00 (command) / 0x02 (mask), slave at 0x10 / 0x12
and the slave cascades into the master's IR7.  Those are the FM-TOWNS
registers, so ``asm/i8259.h`` selects them for both machines; the
difference is that the FMR initialises its own controllers, so
``PIC_CASCADE_IR`` really is 7 and ``ISA_IRQ_VECTOR()`` has to match the
vector base the boot code writes (0x20/0x28, which is also the base the
FMR firmware itself uses).

Port 0x20 must never be written by the PIC code or by anything that
believes it is a PC/AT: on the FMR it is the machine control register
(address mask, reset, power, text-plane window).

There is no ELCR (0x4d0/0x4d1 are undecoded), no IO-APIC and no PC/AT
interrupt routing, so the only interrupt source used so far is the
interval timer, which appears as irq 0.

Interval timer
==============

Three counters in 8253 #0 at 0x40 (ch0), 0x42 (ch1), 0x44 (ch2) with the
control register *after* them at 0x46, all clocked from 307.2 kHz - that
is ``PIT_TICK_RATE``, and ``PIT_MODE`` is 0x46.  A second 8253 at
0x50/0x52/0x54/0x56 has channel 1 clocking the 8251 baud rate generator.

Channel 0 runs in mode 3 and reloads by itself, one interrupt per period.
With HZ=1000 the latch is 307 (0x0133).

The counter outputs do not reach the PIC directly: port 0x60 gates them.
Bit 0 enables channel 0, bit 1 channel 1, and bit 7 clears a latched
time-out.  A time-out keeps IR0 asserted until that latch is cleared, so
``timer_interrupt()`` writes 0x80 | (bits 0-2 of a read of 0x60) - the
read returns the channel enables in bits 2-4 - on every tick.  Without
that write IRQ0 fires exactly once and the tick stops.

Verified in the cscp-linux ``fmr70`` machine with ``--trace-io`` (the
runs quoted below used HZ=1000; the interrupt pattern is the same at
HZ=100):

* ``0x46 <- 0x36`` (ch0, LSB/MSB, mode 3) and ``0x40 <- 0x33, 0x01``
  (latch 307), then ``0x60 <- 0x81`` (enable ch0, clear a stale
  time-out);
* 123280 interrupts, each ``0x02 <- 0x7e`` (mask), ``0x00 <- 0x60``
  (specific EOI for IR0), ``0x02 <- 0x7f`` (unmask) and ``0x60 <- 0x81``
  (clear the latch);
* jiffies advance, ``Calibrating delay loop... 0.69 BogoMIPS (lpj=348)``
  completes, and neither ``Using NULL legacy PIC`` nor ``Failed to
  register legacy timer interrupt`` is printed any more.

The measured tick rate is about 18.0 interrupts per emulator frame where
HZ=1000 predicts 16.67, so the emulated 8253 is roughly 8% fast.  That is
an emulator timebase question, not a kernel one, but it means the
emulator cannot be used to check timer accuracy.

I/O delay
=========

``inb_p()``/``outb_p()`` delay by touching port 0x80 on a PC/AT.  On the
FMR that port is not a debug latch: it is the chip select of the
MSM58321 battery-backed clock, so the default delay type deselects the
RTC thousands of times per second - a boot with the dense ports in this
port wrote 0x80 233,061 times, all of it from ``native_io_delay()``.
``arch/x86/kernel/io_delay.c`` therefore has an ``IO_DELAY_FMR`` type
that reads the interval timer status register at 0x60 instead, the same
trick ``IO_DELAY_TOWNS`` uses.  With it a full boot writes 0x80 zero
times and reads 0x60 399,581 times.

Battery-backed clock
====================

There is no MC146818 on an FMR.  Port 0x70 is a four bit data bus to an
MSM58321 and port 0x80 a command latch: bit 7 chip select, bit 2 read,
bit 1 write, bit 0 address write.  A read of 0x70 returns the selected
digit in the low nibble and the /BUSY output in bit 7.  The registers
hold one decimal digit each, two per field - seconds, minutes, hours,
day of the month, month, a two digit year - plus a day-of-week counter,
and the tens-of-hours register carries the 24-hour flag (bit 3) and the
PM flag (bit 2).

``arch/x86/platform/fmr/fmr_rtc.c`` owns the protocol and replaces both
wallclock hooks, so ``read_persistent_clock64()`` gets a real time at
boot instead of the ``Unable to read current time from RTC`` that the
generic CMOS path produced here.  ``x86_platform.legacy.rtc`` is cleared
as well, which keeps ``add_rtc_cmos()`` from registering a device and
the generic code from touching 0x70/0x71.

To read one digit: put its address on 0x70, pulse ADDR_WRITE with the
chip selected to latch it, pulse READ and take the nibble from 0x70.
Writing is the same with WRITE instead of READ, the digit having been
put on 0x70 first.  The chip rewrites its registers once a second, so
every snapshot is taken twice inside a spinlock and only accepted when
both passes agree.

Bit 7 of a data read is the /BUSY output as this port maps it, but the
driver is deliberately not gated on it.  Its polarity and timing cannot
be checked against hardware here, and the emulated chip drives it
inverted - its ``set_busy()`` writes the value ``busy`` had before the
change, so the bit reads clear except inside the 430 us update window,
which makes it useless as a "ready" indicator.  The double read is what
makes a snapshot taken across an update detectable, and unlike /BUSY it
works whatever the real wiring turns out to be.

``CONFIG_RTC_DRV_FMR`` puts the RTC class interface on top of the same
two functions: ``/dev/rtc0``, ``/proc/driver/rtc`` and ``hwclock``.  Two
digit years below 70 are taken to be in the 2000s; nothing in the chip
records which century it means.  A chip that reads back as clear
decodes to an invalid date, a month of -1, and is reported once instead
of being handed to timekeeping.

Verified in the emulator: the boot read decodes the host's local time
(the emulated chip is initialised from it), ``rtc-fmr`` registers
``rtc0`` and reports the same date fifteen emulated seconds later, and
the whole boot produces 468 accesses on 0x70/0x80 - the four command
bytes 0x81/0x80/0x84/0x00 around thirteen digit reads, once per
snapshot and six snapshots in all, with no /BUSY polling and nothing at
all on 0x71, so no CMOS code ran.  The
write path was checked with a temporary read-back self test, because
there is no root filesystem to run ``hwclock -w`` from: 1999-12-31
23:59:58 read back as exactly that, PM flag and day-of-week counter
included, ``fmr_set_wallclock()`` of 1234567890 read back as 2009-02-13
23:31:30, and the original time was written back afterwards.

Not done: nothing about the real chip, the century boundary, the
1024 Hz and 1 s/1 min/1 h status registers 14 and 15, and alarm support.

SCSI
====

The adapter is an initiator at 0xc30 (eight bit data register) and 0xc32
(control when written, bus status when read): chip enable, interrupt
mask, ATN, SEL, DMA enable and reset go out through the first, and REQ,
IO, MSG, C/D, BSY, interrupt and parity error come back through the
second.  Every access to the data register pulses ACK for the byte just
moved, so a command is run by polling for REQ and handshaking one byte
per phase.  The adapter's interrupt on IRQ8 is that same REQ line: it
goes up when REQ rises during a command, status or message phase and
drops when REQ falls, which happens when the initiator's ACK pulse makes
the target hand over the next byte.  There is therefore no acknowledge
register - the acknowledge is the byte handshake itself - and the request
bit of the control register at 0xc32 only gates the line to the PIC;
clearing it does not clear what the 8259 already latched.

That shapes the driver.  The handler dispatches on the IO line of the
status register: IO set means the target is offering a byte, so it reads
the data register; IO clear with C/D set means it wants the next byte of
the CDB, so the handler writes it out of the command block, which the
driver has armed beforehand.  Either way the handshake is the
acknowledge, and the byte goes to the waiter.  The line is armed from
the CDB phase onward - the data phase asserts DRQ instead and never
interrupts.  The waiter keeps a poll behind the interrupt, the same
handshake under the same lock, so a request that rose while the line was
muted is picked up instead of hanging: which of the two takes the byte
does not matter, the other finds REQ gone.  The first CDB byte is
usually the polled one, because its request rises before the line is
armed; the rest are interrupts.  See `Interrupts`_.  A target that does not
answer the selection within 200 ms is reported as ``DID_NO_CONNECT`` -
ids 1 to 6 are simply empty - and a phase that stops moving is reported
with its status byte before the bus is reset.

Two timing details matter more than they look:

* REQ drops for about one clock after the acknowledge and rises again a
  microsecond later, so polling for the low level cannot see it; the
  driver spaces its bytes with ``udelay(2)`` instead.  Without that,
  ten byte CDBs lose bytes and the phase desynchronises;
* a data phase only starts after the drive has finished seeking, and
  the emulated drive charges milliseconds per cylinder, so the phase
  timeout is wall time (10 s), not a poll count.  A count that seemed
  generous measured about 100 ms and made every read beyond the first
  cylinders look like a hang.

Verified in the emulator: the scan finds the disk
(``Direct-Access NECITSU NECITSU 1.0``), ``READ CAPACITY`` reports
49152 blocks, the MBR in the boot image is parsed into ``sda1``, and a
boot with ``root=/dev/sda1 rootfstype=iso9660 init=/init`` ends with

	VFS: Mounted root (iso9660 filesystem) readonly on device 8:1.
	devtmpfs: mounted
	Run /init as init process
	fmr-initramfs: init is running as pid 1 from /dev/sda1
	fmr-initramfs: powering off
	reboot: Power off not available: System halted instead

so user space runs from the SCSI disk.  The test ``/init`` is a
freestanding i386 binary built for this bring-up, not part of the tree.
The first filesystem on that disk was an ISO9660 image made with
xorriso, because it needs no write path; ``CONFIG_EXT2_FS`` is on now and
the same disk carries a writable ext2, see `Writable root`_.

Data phase DMA
--------------

``CONFIG_SCSI_FMR_DMA`` (on by default) hands the data phase to channel 1
of the uPD71071 instead of handshaking it through 0xc30.  Commands,
status and messages stay polled - they are a handful of bytes, and the
adapter raises IRQ8 for each of them with no acknowledge register to
clear it.

The setup is a single chained transfer per command into a bounce buffer
below 16 MiB, because the controller only has a 24 bit address register
and the block layer hands out pages anywhere.  The adapter passes its
request line on only while DMAE is set, and the controller latches a
request even while the channel is masked, so DMAE is on for the whole
command and the channel is unmasked once the buffer is programmed.

Two things about the part matter here, and both were wrong in the
emulator until the SCSI data phase could work at all:

* the low two bits of the mode register are the channel number, exactly
  as on the 8237.  Mode 0x45 is "channel 1, single transfer, I/O to
  memory" - not a word transfer;
* in single-transfer mode one request moves one byte, and the request
  latch is cleared by the transfer, the way DACK clears it on the part.
  A device that holds DRQ for a moment after DACK must not be read
  twice, and the emulated SCSI host holds it for 0.1 us while device
  time does not advance inside the controller's burst loop.

Verified in the emulator: a 512 KiB file read through 128 block requests
comes back with the FNV-1a hash the generator computed
(``0xedd90b15``), and the INQUIRY reply is complete since the data phase
no longer loses bytes - ``scsi scan: INQUIRY result too short (21)``
followed by ``Direct-Access NECITSU NECITSU 1.0 PQ: 0 ANSI: 2 CCS``
instead of a five byte fragment and ``ANSI: 0``.

Still missing: interrupts instead of polling.

Floppy
======

Two drives on a uPD765-class controller, an MB8877 or its Fujitsu
equivalent.  The registers are spread out over eight ports, one register
per word::

	0x200  command, and status when read
	0x202  track
	0x204  sector
	0x206  data
	0x208  control: bit 0 interrupt enable, bit 1 MFM, bit 2 side,
	       bit 4 motor; read back, bit 1 says a disk is present
	0x20c  drive select: bits 0-3 the drive, bits 6-7 the rate,
	       0x40 for a 2HD (1.2 MB) medium in a 1.44 MB drive

Transfers are channel 0 of the uPD71071, and the controller interrupts on
IRQ6 when a command is over.  ``CONFIG_BLK_DEV_FMRFD`` is a plain block
driver with no ``gendisk`` minors: 77 tracks of two sides of eight 1024
byte sectors, 1,261,568 bytes, for a ``.d88`` image of a 2HD medium.

The interrupt is acked by reading the status register: the controller
holds its request until somebody takes the status while it is not busy,
so the handler does exactly that read, keeps the value - it is the status
of the finished command, the very thing the caller needs - and wakes the
waiter.  The waiter is not allowed to trust the interrupt alone.  The
line only reaches the PIC while bit 0 of 0x208 lets it through, and the
8259 latches a request it saw, so a request raised while the line was
masked comes back after the next end of interrupt; a wait that only
listened to the interrupt would sit on it.  Each wait therefore sleeps on
the completion for 20 ms and then polls the status, which is the same
acknowledge and cannot lose a byte either way.

The register that is not where a PC expects it is the seek destination:
it goes to the *data* register, not to the track register, which is the
controller's own present position and can be read back to check that the
seek landed.  A driver that writes the destination to the track register
gets status 0x10, record not found, on every track but track 0 - and 0x10
is exactly what a wrong seek destination looks like, which is a long way
to go before the mistake is obvious.

Completion is the terminal count, not the lost-data bit.  The controller
raises its interrupt at the end of the sector, and the DMA channel says
whether the whole sector arrived, so the driver waits for the channel's
count to be exhausted (``inb(0xab) & 1``) and then reads the status
register.  The lost-data bit is only trustworthy on real hardware: a
byte that the host has not fetched yet raises it, and a host that fetches
the byte a few microseconds after the controller scheduled the check
gets the flag on a sector it transferred completely.  The status is
therefore read for record-not-found, CRC, write fault and not-ready, and
the byte count decides whether the transfer is complete.  Reading that
bit as a desynchronisation, and consuming the register byte behind it,
shifts every following byte by one and turns a harmless late service
into an EIO.

Verified in the emulator: ``fmrfd: 77 tracks, 2 heads, 8 sectors of
1024 bytes``, and a user space read of the whole ``/dev/fd0`` comes back
with the FNV-1a hash the image generator computed
(``1261568 bytes, 0x1aa512a1``), over all 77 tracks and both sides.

Writable root
=============

``CONFIG_EXT2_FS`` is part of the defconfig, and the SCSI driver moves a
data phase in either direction: the phase the target asks for decides
whether the uPD71071 runs I/O to memory or memory to I/O, and the bounce
buffer is filled or read back on either side of the transfer.  Nothing
in the write path is separate from the read path, which is why a
``WRITE(10)`` works without a driver of its own.

A 16 MiB ext2 filesystem with 1024 byte blocks is what fits the
partition the loader carves out.  Mounted ``rw`` from the command line
of the boot loader, it is the root::

	ext2 filesystem being mounted at /root supports timestamps until 2038-01-19
	VFS: Mounted root (ext2 filesystem) on device 8:1.
	Run /init as init process

Two details about the 16-bit setup path are worth knowing before
replacing the loader, because both cost a debugging round here:

* the loader is entered at ``b000:0004`` and its data references are
  absolute, so it has to be *linked* at offset 4 (``-Ttext=4``) - an
  object file converted to a flat binary still carries the assembler's
  addends, which are 4 bytes low, and every parameter the patcher
  writes then lands in the command line instead of in the parameter
  block.  The symptom is a read of a random block number and a loader
  parked in its ``hlt`` loop;
* the block service refuses a range that leaves the medium, and answers
  ``AH=0x80`` with the reason in ``CX``; a loader that only checks the
  carry flag cannot tell a bad block number from a missing disk.

Verified in the emulator: a user space program writes 64 KiB to
``/data.bin`` on the ext2 root, syncs, drops the caches, reads the file
back and hashes it, then renames it.  The image the machine left behind
was taken out of the emulator's private copy afterwards: ``e2fsck -fn``
reports it clean, the directory holds ``moved.bin`` with 65536 bytes,
and those bytes are identical to the sequence a host side generator
produces from the same seeds.  A raw ``O_DIRECT`` read of ``/dev/sda1``
finds the written pattern on the medium after the caches were dropped,
so the data went through the controller and back.

Text console
============

``CONFIG_FMR_CONSOLE`` (on by default, and only offered when ``VT`` is
on) drives the character and attribute planes as the system console: a
``struct consw`` driver, so the planes carry the boot log, the virtual
terminals, selection and the usual console escape sequences, and
``/dev/console`` has a write path.  Glyphs come from the machine's
character generator ROM, so ``KD_FONT_OP_*`` returns ``-ENOSYS`` and
there is nothing to load.

The driver takes over ``conswitchp`` from a ``console_initcall`` in
``arch/x86/platform/fmr/``.  ``arch/x86/`` is linked into ``core-y`` and
``drivers/tty/vt`` into ``drivers-y``, which comes later, so that
initcall runs before the VT's own ``con_init()`` and the VT binds this
driver to every virtual console.  The console the VT registers then
replays the log buffer, which is why there is no separate printk console
any more: two consoles drawing into the same planes would interleave two
cursors and two renderings of the same text.

``CONFIG_VGA_CONSOLE`` must stay off here.  It defaults to ``y``,
``setup_arch()`` would install it as ``conswitchp``, and its ``no_vga``
path would leave a dummy console behind, so ``VGA_CONSOLE`` now depends
on ``!X86_FMR`` as well.

The planes live at 0xf8000 (characters) and 0xfa000 (attributes), two
bytes per cell and 80x25 visible.  The first character byte is the code
and the second is zero for an ANK cell or has bit 7 set for a kanji
cell; in the attribute pair the low nibble of the first byte selects a
palette entry and the second byte carries the reverse (bit 3), blink
(bit 4) and blank (bit 6) flags.  The window only shows the planes while
bit 5 of the machine control register at 0x20 is clear, so the driver
writes 0x10 there - the 32-bit address mask the loader selected, minus
the RAM window - and leaves it that way.

The driver stores one attribute byte per cell in the VT's 16 bit cell,
laid out as the palette entry in bits 0-3, blink in bit 4 and reverse in
bit 5, which is also the mask ``con_invert_region`` flips (``0x2000`` of
the cell).  The console colour nibble counts blue, green, red from bit 0
up while the FMR palette counts blue, red, green, so red and green are
swapped when the attribute is built; the plane has no separate
background attribute, so a coloured background with black text becomes
that colour with reversed video.  Underline and italic have no bit in
the cell format and are dropped.  A cell is written as four bytes: code,
zero, palette, reverse and blink.  No kanji cell is ever written, which
is what keeps ``vc_kanji_flag`` clear.

Geometry and cursor come from the HD46505 CRT controller at 0x500
(register select) and 0x502 (data): register 6 holds the displayed rows,
register 9 the scan lines per row minus one, registers 12/13 the start
address and 14/15 the cursor address, both in cells.  The driver sets
those and leaves the timing registers alone, because the firmware has
already programmed them.  The cursor shape in registers 10/11 is a
steady block over rasters 0x10-0x12, inside the 24 dot band the glyphs
occupy (rasters 3-26 of a 30 line row); hiding it writes an end raster
below the start raster rather than using the emulator's "cursor off"
encoding in register 8, because on a real HD46505 those two bits select
an interlace mode.  The emulator never draws a cursor on the FMR-60,
-70 and -80 - the cursor block in its ``draw_text()`` is commented out -
so the shape can only be checked on real hardware.

Scrolling copies both planes and returns ``false``, which makes the VT
scroll its own shadow as well; the CRT controller start address stays at
zero instead of being used to scroll, because that would need
``con_scrolldelta()`` and ``con_set_origin()`` to keep the shadow in
step.

The screen font in the emulator is an ``ANK24.ROM`` synthesised from the
kernel's own ``lib/fonts/font_8x16.c`` (256 glyphs of 24 rows by two
bytes), because no FMR font ROM is available here; the glyph shapes on
the screen are therefore not the machine's, but the cell contents are.

Keyboard
========

``CONFIG_KEYBOARD_FMR`` (on by default) drives the keyboard controller at
0x600-0x604.  It is a read-only device: 0x600 returns the next byte and
reading it *is* the acknowledge, 0x602 bit 0 says a byte is waiting, and
0x604 bit 0 is the interrupt enable - every other write, including any
reset or command byte, is ignored by the machine, so the driver never
writes anything but that one bit and there is no self test to run.

Keys arrive on IRQ1 (master 8259 IR1, vector 0x21), two bytes per key and
one byte per frame::

	0xa0 | ctrl << 3 | shift << 2	press, followed by the scan code
	0xb0				release, followed by the scan code

Scan codes are always below 0x80, which is what separates them from a
prefix byte, and the modifiers report themselves as ordinary keys as well
as in the prefix, so the driver only feeds ``EV_KEY`` events to the input
layer and lets the VT keymap own the modifier and caps-lock state.  A
repeated press is reported as value 2, the hardware repeat.  There is no
LED or beep path in the protocol, so the driver registers no ``EV_LED``.

The scan code map is not a PC set.  The digit row and the ``A``-``L`` row
match PC set 1, but the top letter row is one code higher, the bottom row
two codes lower, ``Enter`` is 0x1d (where set 1 has ``[``), ``Backspace``
is 0x0f and the arrows are a contiguous block at 0x4d-0x51.  Function
keys are 0x5d-0x66 with ``F11``/``F12`` at 0x72/0x73.  Two codes are
ambiguous because the emulator sends one code for two host keys - 0x52
for both ctrl and kana, 0x28 for both the semicolon and the backtick -
and those are mapped to ctrl and semicolon.  The punctuation row is the
emulator's approximation of a JIS layout, so a real keyboard's yen, caret
and underscore positions are not modelled.  0x6b-0x6d come only from
host codes the emulator never defines and stay unmapped.

The VT reads the keys itself, so ``CONFIG_INPUT_EVDEV`` is not enabled in
``fmr_defconfig``: the console is interactive through ``/dev/tty0`` and
``/dev/console`` without it.

Memory size
===========

Nothing on the emulated FMR reports the installed RAM size: there is no
equivalent of the FM-TOWNS port 0x5e8, and the battery-backed RAM is a
memory window, not an I/O port.  A loader cannot supply the value either,
because ``screen_info`` sits in the zero page that ``start_of_setup``
clears.  ``arch/x86/boot/memory.c`` therefore reports a fixed 4 MiB, the
size of the emulated machine, in the unit the generic (non-FM-TOWNS)
fallback in ``e820__memory_setup_default()`` expects.  Replace this once a
real size register, or a loader-provided value, is identified.

Status
======

Verified with the cscp-linux ``fmr70`` machine (``--headless``,
``--trace-cpu``), with a D88 floppy holding an IPL image that loads the
setup block with ``int 0x93`` per the contract above:

* the IPL entry state, the setup header hand-off and the jump to 0x10200;
* the 32-bit address mask (port 0x20 = 0x30) and the RAM window over
  0x0f8000-0xfffff: the setup code runs at 0x10200 with no ROM in the way;
* the 8259 initialisation (0x19/0x20/0x80/0x01/0x7f on 0x00/0x02 and
  0x19/0x28/0x07/0x01/0xff on 0x10/0x12) and the timer gate write
  0x60 = 0x80;
* ``earlyprintk=fmr``: 29 bytes on port 0xa00, ``early console in setup
  code`` followed by CR LF, in frame 0 of the emulator;
* the MSM58321 through the FMR timer interface: the boot reads the
  host's date and time, ``rtc-fmr`` probes and publishes ``rtc0``, the
  protocol on 0x70/0x80 is limited to the four command bytes and digit
  transfers, and no CMOS code ran.;
* the SCSI host: the disk is found, the MBR is parsed, and an ISO9660
  filesystem on it is mounted as root with ``init`` running from it;
* the SCSI data phase on uPD71071 channel 1: a 512 KiB file read through
  128 block requests hashes to the value the generator computed;
* the text console: ``Console: colour FMR-TEXT 80x25`` and ``printk:
  legacy console [tty0] enabled``, port 0x20 written once with 0x10, and
  a user space write to file descriptor 1, that is ``/dev/console``,
  landing in the character plane - read back out of the emulator with
  ``--dump-mem`` on 0xff8000/0xffa000 - with the attribute plane holding
  0x07 for exactly the 2000 visible cells and 80 column wrapping working;
* the keyboard: ``--type FRAME:A{RETURN}`` on the emulator's command line
  arrives on ``/dev/tty0`` as ``a`` plus a newline in canonical mode, and
  the tty echo of the key appears on the screen;
* the floppy: ``/dev/fd0`` reads back a whole 2HD image, over the FDC and
  DMA channel 0, with the hash of the generator's image;
* a writable ext2 root on the SCSI disk: a file is written, synced, read
  back after the caches were dropped and renamed, and the image the
  machine left behind passes ``e2fsck`` with the file byte for byte.

Not verified, and not implemented:

* the framebuffer and the battery-backed RAM;
* the second floppy drive, and writing to the first one;
* the floppy interrupt: IRQ6 is polled, not handled;
* the FPU: ``CONFIG_MATH_EMULATION`` lets the kernel boot without an
  x87, it does not make floating point fast, and no floating point has
  been exercised from user space here;
* the real memory size and the real address-mask register layout;
* anything at all on real hardware.

The 32-bit setup of the machine id is consistent with the FM-TOWNS code,
which reads ``inb(0x30)``; see ``arch/x86/mm/init_32.c``.
