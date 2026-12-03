/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_PC98_GAJI_H
#define _LINUX_PC98_GAJI_H

#include <linux/types.h>

#ifdef CONFIG_PC98_GAJI

/*
 * Map a Unicode codepoint onto a CG-RAM user character slot for the
 * PC-98 text console.  Returns the hardware code word to place in both
 * cells of a double-width character, or 0 when no glyph is available
 * (yet).  The glyph is uploaded in the next vertical sync window and
 * the console is repainted then; cells written before that show the
 * replacement glyph.  Safe from non-sleeping context.
 */
u16 pc98_gaiji_resolve(u32 unicode);

#else

static inline u16 pc98_gaiji_resolve(u32 unicode)
{
	return 0;
}

#endif

#endif /* _LINUX_PC98_GAJI_H */
