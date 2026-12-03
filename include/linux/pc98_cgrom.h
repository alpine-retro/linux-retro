/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_PC98_CGROM_H
#define _LINUX_PC98_CGROM_H

#include <linux/types.h>

/*
 * NEC PC-9800 character generator.
 *
 * A JIS X 0208 pair (first, second) is addressed by the hardware as
 *
 *	code = (second << 8) | (first - 0x20)
 *
 * The user character area (外字) occupies JIS rows 0x76 and 0x77,
 * i.e. code bytes 0x56xx and 0x57xx, and can be written from the CPU.
 * Glyph bitmaps are 16x16 1bpp interleaved: byte 2*r is the left
 * eight dots of row r, byte 2*r+1 the right eight dots.
 */

/* jis uses the map form (first byte << 8) | second byte. */
static inline bool pc98_cgrom_is_gaiji_jis(u16 jis)
{
	u8 row = jis >> 8;
	u8 cell = jis & 0xff;

	return (row == 0x76 || row == 0x77) && cell >= 0x21 && cell <= 0x7e;
}

/* Hardware code word of a JIS pair. */
static inline u16 pc98_cgrom_kanji_code(u16 jis)
{
	return ((jis & 0xff) << 8) | ((jis >> 8) - 0x20);
}

/* JIS pair of gaiji slot 'slot'; slots 0-93 are row 0x76, 94-187 row 0x77. */
static inline u16 pc98_cgrom_gaiji_jis(unsigned int slot)
{
	unsigned int row = slot < 94 ? 0x76 : 0x77;
	unsigned int cell = 0x21 + (slot < 94 ? slot : slot - 94);

	return (row << 8) | cell;
}

static inline u16 pc98_cgrom_gaiji_code(unsigned int slot)
{
	return pc98_cgrom_kanji_code(pc98_cgrom_gaiji_jis(slot));
}

struct pc98_cgrom_glyph {
	u16 jis;
	const u8 *data;
};

#ifdef CONFIG_PC98_CGROM

int pc98_cgrom_read_ank(u8 code, u8 *glyph);
int pc98_cgrom_read_kanji(u16 jis, u8 *glyph);
unsigned int pc98_cgrom_upload(const struct pc98_cgrom_glyph *list,
			       unsigned int count);

#else

static inline int pc98_cgrom_read_ank(u8 code, u8 *glyph)
{
	return -ENODEV;
}

static inline int pc98_cgrom_read_kanji(u16 jis, u8 *glyph)
{
	return -ENODEV;
}

static inline unsigned int pc98_cgrom_upload(const struct pc98_cgrom_glyph *list,
					      unsigned int count)
{
	return 0;
}

#endif

#endif /* _LINUX_PC98_CGROM_H */
