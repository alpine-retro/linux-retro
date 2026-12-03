.. SPDX-License-Identifier: GPL-2.0

=========================
CJK glyphs in fbcon
=========================

Wide (double-width) CJK characters cannot be represented by the
traditional VC screen buffer, which stores one 16-bit character cell
per column.  Enabling ``CONFIG_VT_UNICODE`` makes the virtual terminal
keep a Unicode mirror of every visible line (``vc_uni_lines``) next to
the classic screen buffer.  The ordinary screen buffer keeps the
0xff/0xfe pair markers for the two halves of a wide character, so
drivers that only understand single cells (vgacon, hardware text
modes, ``/dev/vcs``) keep working; fbcon uses the mirror to learn the
real codepoints.

``/dev/vcsu`` exposes the mirror to userspace.

Glyph providers
===============

Instead of embedding a multi-megabyte CJK font into the kernel image,
fbcon can ask the machine's own font ROM for glyphs at runtime.  A
provider implements ``struct cjk_font_ops`` (see
``include/linux/cjk_font.h``) and registers itself with
``cjk_font_register()`` from an initcall (or a module init) so that it is
available before fbcon needs the first glyph.

The renderer asks the provider chain for the full bitmap at the size
of the console cell: ``8x16`` for a narrow character and ``2*width x
height`` for a wide one.  Two error codes mean "not from me" and move
on to the next provider: ``-ENOENT`` (codepoint not covered) and
``-ENOSYS`` (size not supported), so a platform ROM can shadow a
language font, which shadows a generic Unicode font.  Any other error
from a provider aborts the walk, is logged and is returned to the
caller: a broken higher-priority font must not be silently masked by
a lower-priority one.  When no provider has the glyph, fbcon draws a
blank cell as the replacement glyph.

The core also enforces the glyph buffer contract: the provider must
fill the caller's buffer, report exactly the requested width/height
and a size equal to ``pitch * height`` within the buffer.  A provider
that breaks it gets ``-EIO`` and its bitmap is neither returned nor
cached.

The VT always stores the real Unicode scalar; providers decide what
their font covers and the renderer decides how a missing glyph looks.

Providers are looked up in descending priority order and must be
usable from non-sleeping context (``CJK_FONT_NOSLEEP``).  The registry
is updated under a mutex but read under RCU, and every provider is
pinned with ``try_module_get()`` while its glyph is read, so
unregistering a provider (or unloading its module) during a lookup is
safe.  Unregistering waits for an RCU grace period before returning.

A small direct-mapped cache (``CONFIG_CJK_FONT_CACHE_GLYPHS``) holds
only glyphs of up to 32 bytes (8x16 and 16x16) and absorbs the cost of
ROM accesses for scrolling and screen redraws.  The cache is flushed
and its generation is bumped whenever a provider registers or
unregisters, so an in-flight lookup cannot reinsert a stale glyph.
Hit and miss counters are visible in ``debugfs`` as ``cjk_font``.

A provider appearing or disappearing triggers a repaint of the
foreground console through a blocking notifier.

The console maps a Unicode codepoint to a JIS X 0208 cell through a
shared table (``CJK_JIS0208_MAP``, generated from the original console
mapping and verified entry by entry in ``scripts/cjk/``).  The table is
selected by the Japanese providers that need it; the provider core
itself does not depend on it.

ROM providers do not ship ROM contents.  The font data stays on the
machine and is licensed with the machine, not with the kernel.

FM-TOWNS KROM
-------------

``CONFIG_FMTOWNS_FONTROM`` probes the KROM font ROM through the
``0xc2100000`` window (or ``0x00f00000`` on TOWNS2/386SX) and
validates it by reading the あ glyph.  If the window cannot be mapped
or does not read back valid glyph data, a fallback reads glyph rows
through the ``0xff96``/``0xff97`` ports; the provider flags reflect
which access path is in use.

PC-9800 CG-ROM
--------------

``CONFIG_PC98_FONTROM`` reads the character generator through the
PC-98 pattern port.  The code ports select the character (``0xa1``
takes the JIS second byte, ``0xa3`` the first byte minus 0x20), the
line port ``0xa5`` selects the scan line in bits 3-0 and the half of
a kanji cell in bit 5, and each access to ``0xa9`` moves one byte of
the 32-byte 1bpp cell.  The FF1 flip-flop at ``0x68`` switches the
generator between code access (``0x0a``) and bitmap access (``0x0b``);
pattern-port accesses are only reliable in bitmap mode, and the
generator is restored afterwards.  The provider registers at priority
100, above every software font, so a machine with a CG-ROM never
carries duplicate Japanese glyph data.

PC-9800 text console
--------------------

``CONFIG_PC98_CONSOLE`` drives the GDC text plane directly.  The
console is 80x25 in the standard 400-line text format programmed by
the firmware (16-dot font, ``bl=0x0f``/``cl=0x10``); the driver itself
only programs the cursor and leaves the display format to the BIOS.

For JIS text the GDC renders double-width glyphs in hardware: the vt
kanji mode stores the JIS byte pair in two adjacent cells and the
driver passes it through as a kanji code, exactly what the text VRAM
expects.  With ``KD_SETKANJICODE`` set to off the vt stores Unicode
markers instead and the driver encodes each wide character: JIS
characters are converted to the GDC kanji code, halfwidth katakana
maps to its ANK cell, and everything else (Simplified/Traditional
Chinese, Korean, non-JIS symbols) goes to the dynamic gaiji cache.

``CONFIG_PC98_GAJI`` provides that cache: 188 CG-RAM slots
(``0x7621``-``0x767e`` and ``0x7721``-``0x777e``) hold 16x16 1bpp
glyphs taken from the provider chain and are resolved on demand.
Since the character generator serves the display while it draws,
uploads run from a worker in the vertical-sync window, switch FF1 to
bitmap mode, store as many glyphs as fit the time budget and return;
the cells repaint once their glyph is resident, and the replacement
glyph is a blank until then.  Gaiji codes live in the same two-cell
TRAM scheme as JIS kanji, so scrolling and repaints keep working
without driver involvement.  Uploaded glyphs are shared by every
console; JIS pairs never alias a gaiji slot because the CG-ROM is
read-only and the cache only fills rows 0x76/0x77.  Slot liveness is
derived from the text plane itself: a slot is in use while some
visible cell holds its code, so scrolling, clearing and console
switches need no reference counts and slots that left the screen are
reclaimed for new characters.  The ``slots`` module parameter caps
the cache at 63, 94 or 188 entries.

BMP16 and BMP32 font modules
----------------------------

``CONFIG_CJK_FONT_BMP16`` builds ``cjkfont-bmp16``, a 2 MiB bitmap
covering the Unicode Basic Multilingual Plane at 8x16 and 16x16.
``CONFIG_CJK_FONT_BMP32`` builds ``cjkfont-bmp32``, which serves the
16x32 and 32x32 shapes of a double-height console by scaling the
BMP16 bitmap 2x; it depends on ``cjkfont-bmp16``, and modprobe loads
that first.  Both can be built in (=y) instead of loaded as modules.

Lookups are gated by a generated coverage bitmap: the first 256
entries of the flat BMP16 bitmap are CP437 font indices rather than
Unicode glyphs, and several double-byte slots are blank, so both
providers answer ``-ENOENT`` for the whole below-U+0100 range and for
uncovered codepoints (U+3000 is treated as covered because a blank
ideographic space is a real glyph).  The bitmap is regenerated with
``scripts/cjk/gen_bmp16_coverage.py``; ``--check`` verifies that the
generated header is current.

Unlike the ROM providers, these modules carry their font data in the
kernel source (GPL-2.0, derived from the cjktty console font).  They
register below the platform ROM, so the machine's own glyphs still
win, and the data only occupies memory while the module is loaded.

Sparse font container
---------------------

``CONFIG_CJK_FONT_SPARSE`` builds ``cjkfont-sparse``, a decoder for
the CJKF v1 container, which holds only the glyphs a font actually
provides (the full BMP16 bitmap has entries for every codepoint and
spends most of its 2 MiB on blank cells).  The layout is described in
``include/linux/cjk_sparse.h``: a 64-byte header, license text, a
directory of 76-byte entries for the Unicode pages that have glyphs
(covering bitmap plus a wide-character bitmap), and packed 1bpp glyph
data in ascending codepoint order.  A narrow request takes the left
cell of a wide glyph; a wide request for a narrow glyph falls through
to the next provider.

The decoder never reads files or hardware and carries no font data.
Font modules wrap their blob in the container and hand it over with
``cjk_sparse_register()``; the decoder validates the header, entry
order, bitmaps and glyph area against the blob size, then registers it
as an ordinary provider with the given priority and flags.  The
``cjktty_fontgen.py`` conversion tooling emits this format with
``--sparse``, and ``scripts/cjk/cjkf2h.py`` turns such a blob into a
kernel header.

Containers may store the glyph area as fixed-size LZ4 blocks
(``CJK_SPARSE_FLAG_LZ4_BLOCKS``); ``scripts/cjk/cjkfpack.py`` packs a
raw blob that way, using LZ4 HC, keeping incompressible blocks raw and
self-checking its output.  The decoder then keeps one decompressed
block per font in memory and splices glyphs that cross a block
boundary, so reads stay cheap.  This is what makes a large font fit a
6 MiB machine: the UnDotum container shrinks from 578 KiB to 305 KiB.

``CONFIG_CJK_FONT_UNDOTUM`` builds ``cjkfont-undotum``, the reference
font module: UnDotum (GPL v2) rendered at 8x16 and 16x16, packed with
the sparse generator and then LZ4-packed, 155 Unicode pages and about
19.5k glyphs in 305 KiB.  It registers at priority 60, above the
generic BMP bitmaps and below a platform font ROM.

Three reduced profiles of the same font are shipped as separate
modules for machines that cannot afford the full container:
``CONFIG_CJK_FONT_KO_ESSENTIAL`` (ASCII plus the non-hanja KS X 1001
repertoire, 58 KiB), ``CONFIG_CJK_FONT_KO_MODERN`` (ASCII plus all
Hangul syllables, 136 KiB) and ``CONFIG_CJK_FONT_TOWNS_ROMDELTA``
(only the glyphs the FM-TOWNS KROM does not serve, 187 KiB; load it
next to the KROM provider to add Korean without duplicating the
ROM's Japanese glyphs).  All register at priority 60; load one.

Selecting the font
------------------

``CONFIG_CJK_FONT_PROVIDER`` enables the provider core and selects
``CONFIG_VT_UNICODE``.  The console font itself stays a normal RAM
font (for example ``FONT_8x16``); wide characters are rendered
through the provider chain, so no multi-megabyte CJK font needs to
be built into the kernel.  Load ``cjkfont-bmp16`` on machines
without a usable font ROM.
