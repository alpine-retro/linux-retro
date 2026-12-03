/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _CJKFONT_BMP16_H
#define _CJKFONT_BMP16_H

#include <linux/types.h>

extern const u8 cjkfont_bmp16_glyphs[];
bool cjkfont_bmp16_covers(u32 unicode);

#endif /* _CJKFONT_BMP16_H */
