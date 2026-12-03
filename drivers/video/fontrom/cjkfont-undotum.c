// SPDX-License-Identifier: GPL-2.0
/*
 * UnDotum 16x16 CJK console font.
 *
 * UnDotum (GPL v2, copyright (c) 1998-2004 Koanughi Un) converted
 * from the Korean gothic vector font into the CJKF v1 sparse
 * container with cjktty_fontgen.py --size 16 --embolden 8 --sparse:
 * 155 Unicode pages, about 19.5k narrow and wide glyphs, 580 KiB of
 * glyph data.  The container is then LZ4-packed by cjkfpack.py with
 * 8 KiB blocks, bringing the module's data to 305 KiB so it fits the
 * 6 MiB of the original FM TOWNS.  Registers above the generic BMP
 * bitmaps so loading it overrides them; a platform font ROM still
 * takes precedence.
 */

#include <linux/cjk_font.h>
#include <linux/cjk_sparse.h>
#include <linux/init.h>
#include <linux/module.h>

#include "cjkfont-undotum-data.h"

static struct cjk_sparse_font undotum_font;

static int __init undotum_init(void)
{
	undotum_font.blob = cjkfont_undotum_data;
	undotum_font.size = sizeof(cjkfont_undotum_data);
	return cjk_sparse_register(&undotum_font, "undotum", THIS_MODULE,
				   60, CJK_FONT_NOSLEEP);
}

static void __exit undotum_exit(void)
{
	cjk_sparse_unregister(&undotum_font);
}

module_init(undotum_init);
module_exit(undotum_exit);

MODULE_DESCRIPTION("UnDotum 16x16 CJK console font (CJKF sparse)");
MODULE_LICENSE("GPL");
