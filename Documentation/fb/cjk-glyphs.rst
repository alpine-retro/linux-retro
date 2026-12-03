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
``cjk_font_register()`` from an ``arch_initcall`` so that it is
available before fbcon needs the first glyph.

The console maps a Unicode codepoint to a JIS X 0208 cell through a
shared table (``CJK_JIS0208_MAP``, generated from the original console
mapping and verified entry by entry in ``scripts/cjk/``) and then asks
the active provider for the corresponding 8x16 (ANK/half-width kana) or
16x16 (JIS X 0208) bitmap.  A small direct-mapped cache
(``CONFIG_CJK_FONT_CACHE_GLYPHS``) absorbs the cost of ROM accesses for
scrolling and screen redraws.

Providers do not ship ROM contents.  The font data stays on the
machine and is licensed with the machine, not with the kernel.

FM-TOWNS KROM
-------------

``CONFIG_FMTOWNS_FONTROM`` reads the KROM font ROM through the
``0xc2100000`` window (or ``0x00f00000`` window on TOWNS2/386SX) that
the platform code maps at boot.  If the window is unavailable, a
fallback reads glyph rows through the ``0xff96``/``0xff97`` ports.

Selecting the font
------------------

``CONFIG_CJK_FONT_PROVIDER`` enables the provider core and selects
``CONFIG_VT_UNICODE``.  The traditional built-in font
(``CONFIG_FONT_CJK_16x16``, about 2 MiB) remains available as a
fallback and is no longer enabled by default when providers are
enabled.
