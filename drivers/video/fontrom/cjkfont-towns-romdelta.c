// SPDX-License-Identifier: GPL-2.0
/*
 * FM-TOWNS KROM delta console font.
 *
 * UnDotum (GPL v2, copyright (c) 1998-2004 Koanughi Un) reduced to
 * the glyphs the FM-TOWNS KROM does not serve: everything outside
 * ASCII, halfwidth katakana and the JIS X 0208 mapping table, i.e.
 * Hangul, Korean hanja and extra symbols.  Wrapped in the CJKF v1
 * sparse container and LZ4-packed by cjkfpack.py: 152 pages, 14913
 * glyphs in 187 KiB.
 *
 * Loaded next to the KROM provider it extends the console to Korean
 * without duplicating the Japanese glyphs the ROM already supplies.
 */

#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/init.h>
#include <linux/module.h>

#include "cjkfont-towns-romdelta-data.h"

static struct cjk_sparse_font towns_romdelta_font;

static int __init towns_romdelta_init(void)
{
	towns_romdelta_font.blob = cjkfont_towns_romdelta_data;
	towns_romdelta_font.size = sizeof(cjkfont_towns_romdelta_data);
	return cjk_sparse_register(&towns_romdelta_font, "towns-romdelta",
				   THIS_MODULE, 60, CJK_FONT_NOSLEEP);
}

static void __exit towns_romdelta_exit(void)
{
	cjk_sparse_unregister(&towns_romdelta_font);
}

module_init(towns_romdelta_init);
module_exit(towns_romdelta_exit);

MODULE_DESCRIPTION("FM-TOWNS KROM delta console font (CJKF sparse)");
MODULE_LICENSE("GPL");
