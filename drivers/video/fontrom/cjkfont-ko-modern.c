// SPDX-License-Identifier: GPL-2.0
/*
 * Korean modern profile console font.
 *
 * UnDotum (GPL v2, copyright (c) 1998-2004 Koanughi Un) restricted
 * to its ASCII and modern Hangul syllable glyphs (U+AC00..U+D7A3),
 * wrapped in the CJKF v1 sparse container and LZ4-packed by
 * cjkfpack.py: 45 pages, 11266 glyphs in 136 KiB.  Full Hangul
 * coverage without hanja.
 */

#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/init.h>
#include <linux/module.h>

#include "cjkfont-ko-modern-data.h"

static struct cjk_sparse_font ko_modern_font;

static int __init ko_modern_init(void)
{
	ko_modern_font.blob = cjkfont_ko_modern_data;
	ko_modern_font.size = sizeof(cjkfont_ko_modern_data);
	return cjk_sparse_register(&ko_modern_font, "ko-modern",
				   THIS_MODULE, 60, CJK_FONT_NOSLEEP);
}

static void __exit ko_modern_exit(void)
{
	cjk_sparse_unregister(&ko_modern_font);
}

module_init(ko_modern_init);
module_exit(ko_modern_exit);

MODULE_DESCRIPTION("Korean modern profile console font (CJKF sparse)");
MODULE_LICENSE("GPL");
