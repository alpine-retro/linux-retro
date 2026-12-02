// SPDX-License-Identifier: GPL-2.0-only
/*
 *   linux/include/linux/krom.h
 * 
 *   Written by T.MATSUBARA
 *   1994.12.25
 */

#define KROM_BASE  0xc2100000  /* TOWNS */
#define KROM_BASE2 0x00f00000  /* TOWNS2 */
#define KROM_SIZE  0x00040000

struct KanjiRom {
  unsigned int base, size;
};

extern struct KanjiRom kanjiRom;

#define KANJI_CODE1       (0xff94)
#define KANJI_CODE2       (0xff95)
#define KANJI_DATA1       (0xff96)
#define KANJI_DATA2       (0xff97)

#define KROMIOCANK   	  0x4701
#define KROMIOCK16        0x4702
