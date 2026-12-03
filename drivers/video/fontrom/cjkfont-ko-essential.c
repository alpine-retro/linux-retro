// SPDX-License-Identifier: GPL-2.0
/*
 * Korean essential profile console font.
 *
 * UnDotum (GPL v2, copyright (c) 1998-2004 Koanughi Un) restricted
 * to its ASCII, kana and non-hanja KS X 1001 glyphs, wrapped in the
 * CJKF v1 sparse container and LZ4-packed by cjkfpack.py: 63 pages,
 * 3694 glyphs in 58 KiB.  A minimal Hangul console font for machines
 * where even the full UnDotum container is too large.
 */

#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/init.h>
#include <linux/module.h>

#include "cjkfont-ko-essential-data.h"

static struct cjk_sparse_font ko_essential_font;

static int __init ko_essential_init(void)
{
	ko_essential_font.blob = cjkfont_ko_essential_data;
	ko_essential_font.size = sizeof(cjkfont_ko_essential_data);
	return cjk_sparse_register(&ko_essential_font, "ko-essential",
				   THIS_MODULE, 60, CJK_FONT_NOSLEEP);
}

static void __exit ko_essential_exit(void)
{
	cjk_sparse_unregister(&ko_essential_font);
}

module_init(ko_essential_init);
module_exit(ko_essential_exit);

MODULE_DESCRIPTION("Korean essential profile console font (CJKF sparse)");
MODULE_LICENSE("GPL");
