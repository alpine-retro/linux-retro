.. SPDX-License-Identifier: GPL-2.0

==================
Sega Dreamcast
==================

The Dreamcast is a Hitachi SH-4 (SH7750) machine with a G2 expansion bus,
a maple bus for controllers and memory cards, a GD-ROM drive, a NEC
PowerVR2 display controller and a Yamaha AICA sound chip.  The kernel
platform support lives in ``arch/sh/boards/mach-dreamcast/``,
``arch/sh/drivers/pci/{pci,fixups}-dreamcast.c`` and
``arch/sh/drivers/dma/dma-pvr2.c``; the devices hang off the maple bus
(``drivers/sh/maple/``), the G2 bus (GD-ROM, AICA, the HIT-0300 LAN
adapter and the modem) or the PCI bridge (the Broadband Adapter, an
RTL8139).

What this tree carries on top of v6.12 is the patch set of the Dreamcast
Linux distribution, https://github.com/foxdrodd/dreamcast-linux, which is
developed on top of current mainline.  It adds what mainline never got:

 - maple bus fixes for empty ports, in-flight packets, the sent queue and
   the bus timeout;
 - GD-ROM fixes (MMIO accessors instead of ``insw()``/``outsw()``, gendisk
   capacity on open, a TEST UNIT command after a disc swap, DMA API
   mapping, signal-proof completion waits, read error reporting);
 - ``fs/vmufat``, the VMU filesystem, and ``drivers/auxdisplay/vmu-lcd.c``,
   the VMU's 48x32 LCD;
 - a ``/dev/pvr`` character device for the PowerVR2
   (``drivers/gpu/pvr2/``) and a VRAM block device for swapping
   (``drivers/block/vramblk.c``);
 - the HIT-0300 LAN adapter (``drivers/net/ethernet/fujitsu/lan_adapter.c``)
   and the Dreamcast modem (``drivers/tty/dcmodem.c``);
 - pvr2fb and sh-sci fixes, the unaligned access fixup for branch delay
   slots, the slhc checksum fix and an ipconfig carrier check.

Booting
=======

The boot ROM loads ``1ST_READ.BIN`` to 0x8c010000 and jumps to it; the
1ST_READ payload built from https://github.com/foxdrodd/sh-boot jumps to
the zImage right after it.  The zImage then relocates itself to
``CONFIG_BOOT_LINK_OFFSET``, which therefore has to lie above the
decompressed kernel: this tree raises it to 0x00600000 for SH_DREAMCAST,
because the kernel no longer fits below the old 0x00210000 default.  The
decompressor also turns the caches on while it inflates the kernel and
restores the original CCR before jumping to the kernel (on a Dreamcast
that takes reset-to-first-message from 26 s down to 18.6 s).

Upstream since v6.12
====================

Between v6.12 (November 2024) and v7.4-rc7 (December 2026) mainline
gained about 199,000 commits, 126 of them touching ``arch/sh``.  None of
those touches the Dreamcast platform glue:

 ==========================================  ==========================
 File / directory                            Commits since v6.12
 ==========================================  ==========================
 arch/sh/boards/mach-dreamcast/              0
 arch/sh/drivers/pci/pci-dreamcast.c         0
 arch/sh/drivers/pci/fixups-dreamcast.c      0
 arch/sh/drivers/dma/dma-pvr2.c              0
 arch/sh/include/mach-dreamcast/             0
 arch/sh/kernel/traps_32.c                   0
 drivers/sh/maple/                           3
 drivers/cdrom/gdrom.c                       4
 drivers/mtd/maps/vmu-flash.c                4
 drivers/video/fbdev/pvr2fb.c                5
 drivers/input/keyboard/maple_keyb.c         8
 drivers/input/mouse/maplemouse.c            7
 drivers/input/joystick/maplecontrol.c       8
 sound/sh/aica.c                             11
 drivers/tty/serial/sh-sci.c                 51
 net/ipv4/ipconfig.c                         8
 drivers/net/slip/slhc.c                     4
 ==========================================  ==========================

Most of the ``arch/sh`` churn is SH-wide cleanup: NUMA and sparsemem
removal, two-byte cmpxchg emulation, uaccess and cache-flush rework.  The
maple, gdrom, vmu-flash and pvr2fb changes are dominated by treewide
mechanical work (``kmalloc_obj`` conversion, ``BLK_MQ_F_SHOULD_MERGE``
removal, ``platform_driver::remove_new`` removal, named initializers);
the genuinely functional fixes are:

 - ``e3ef44e77b40`` sh: maple: Use the matching IRQ cookie when invoking
   free_irq()
 - ``357e3b8e3a87`` mtd: maps: vmu-flash: fix NULL pointer dereference in
   initialization
 - ``79d1661502c6`` mtd: maps: vmu-flash: fix fault in unaligned fixup
 - ``5f566c0ac51c`` fbdev: pvr2fb: Fix leftover reference to
   ONCHIP_NR_DMA_CHANNELS
 - ``5dc2e70dd74b`` fbdev: pvr2fb: correct user pointer annotation and
   sentinel initializer
 - the maple input rework by Dmitry Torokhov: open/close and polling
   handling for maplemouse and maplecontrol, driver data ordering, EV_SYN
   after a report, only present axes, and the key press detection fix

Three of the patches ported here have meanwhile been merged upstream from
this very series, so a later rebase of this tree onto mainline will drop
them:

 ================================================= ====================
 Ported patch                                      Upstream commit
 ================================================= ====================
 Input: maplecontrol - emit EV_SYN                 ``2f201770cd4a``
 Input: maple_keyb - fix key press detection       ``cf92023f517d``
 ALSA: sh: aica - Fix spu_memset() stride          ``0d01f90b07e8``
 ================================================= ====================

Everything else in the set is not upstream: the GD-ROM series was posted
and reviewed in April 2026 but never applied, and vmufat, vmu-lcd, the
PVR2 device, vramblk, the HIT-0300 driver and the modem driver are
out-of-tree by design.

Two upstream trees diverge from this one and the port has to take that
into account: mainline has removed the whole ``drivers/net/ethernet/fujitsu``
directory (``fmvj18x_cs`` was the last driver in it), while this tree
still carries the at1700 and fe98 drivers there, so the HIT-0300 driver
joins the existing ``NET_VENDOR_FUJITSU`` menu; and the ``kzalloc_obj()``
family that the newer GD-ROM code uses is already backported here.

Porting notes
=============

The patches were written against v7.3 and need these adaptations for
v6.12:

 - ``fs/vmufat``: ``->write_begin()`` still takes ``struct file *``
   instead of ``const struct kiocb *``, ``->create()`` has the trailing
   ``bool excl``, ``inode_state_read_once()`` is spelled
   ``inode->i_state & I_NEW``, and ``simple_fsync`` does not exist, so the
   directory uses ``noop_fsync`` and files use ``generic_file_fsync``;
 - ``sh-sci``: the port's register type is ``s->cfg->regtype``, not
   ``s->regtype``;
 - ``drivers/gpu/Makefile`` and the Fujitsu Kconfig/Makefile needed the
   entries added by hand, see above.

Not ported
----------

Three upstream fixes to code this tree keeps are neither in the patch set
nor in this port, and are the obvious next candidates:

 - ``357e3b8e3a87`` mtd: maps: vmu-flash: fix NULL pointer dereference in
   initialization
 - ``79d1661502c6`` mtd: maps: vmu-flash: fix fault in unaligned fixup
 - ``5f566c0ac51c`` fbdev: pvr2fb: Fix leftover reference to
   ONCHIP_NR_DMA_CHANNELS

The maple input rework that went upstream (open/close and polling
handling, driver data ordering) is a larger series and would rewrite most
of maple_keyb.c, maplemouse.c and maplecontrol.c; only the two bug fixes
out of it, EV_SYN after a report and the key press detection, are carried
here.

Testing
=======

Compile tested with ``make ARCH=sh CROSS_COMPILE=sh4-linux-gnu-`` against
a ``dreamcast_defconfig`` extended with the new drivers: the platform
files, every driver and filesystem the patch set touches, and the
decompressor code build clean.  Nothing here was run on a Dreamcast; the
distribution that the patches come from is tested on real hardware, and
its README lists which revisions and which emulators boot.
