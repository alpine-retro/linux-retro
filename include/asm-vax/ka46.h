/*
 * $Id$
 *
 * definitions for KA46 CPU
 */

#ifndef __KA46_H__
#define __KA46_H__

#define KA46_CCR 0x23000000

#define KA46_CCR_CENA   0x00000001
#define KA46_CCR_SPECIO 0x00000010

#define KA46_BWF0       0x20080014
#define KA46_BWF0_FEN   0x01000000

/* memory addresses of interest */
#define KA46_INVFLT     0x20200000
#define KA46_INVFLTSZ   32768
#define KA46_CCR        0x23000000
#define KA46_TAGST      0x2d000000
#define KA46_TAGSZ      32768
#define KA46_DMAMAP	0x20080008

/* IPR bits definitions */
#define PCSTS_FLUSH     4
#define PCSTS_ENABLE    2
#define PCTAG_PARITY    0x80000000
#define PCTAG_VALID     1

#endif /* #ifndef __KA46_H__ */
