/* 
 * TOWNS FrameBuffer
 *       By S.Nomura
 *       Modified by M.Murakami
 */
#ifndef _FBIOC_H
#define _FBIOC_H

#define FBIOCSETCRTC   0x4601
#define FBIOCSETPAL    0x4602
#define FBIOCSETCRTC2  0x4603
#define FBIOCSETPAL2   0x4604
#define FBIOCSPOLICY   0x4605

#define FBIOCGETINFO   0x4610
# define  FBIOC_INFO_HIRESO 0x0001
#define FBIOCGETPAL    0x4611
# define  FBIOC_PAL_NORMAL 0
# define  FBIOC_PAL_H16_0  1
# define  FBIOC_PAL_H16_1  2
# define  FBIOC_PAL_H256   3
# define  FBIOC_PAL_N16_0  4
# define  FBIOC_PAL_N16_1  5
# define  FBIOC_PAL_N256   6
#define FBIOCGETSTAT   0x4612
#define FBIOCGETCRTC   0x4613
#define FBIOCGETINFO2  0x4614

#define FBIOCSETVC3REG 0x4621
#define FBIOCGETVC3REG 0x4622
#define FBIOCSETVC3    0x4623
#define FBIOCGETVC3    0x4624

#define FBIOCNONBLOCK  0x80000000
#define FBIOCNOWAIT    0x40000000
#define FBIOCNOSELCRTC 0x20000000


struct sgvc3 {
    unsigned long  mask;     /* mask bits */
    unsigned short state;    /* 0:no board 1:freeze 2:through */
    unsigned short mode;     /* 0:odd 1:odd/even 2:even 3:flame */
    unsigned short xpos;     /* 0..1024 */
    unsigned short ypos;     /* 0..768  */
    unsigned short xsize;    /* 1..256  */
    unsigned short ysize;    /* 1..256  */
    unsigned short xmag;     /* 0..15   */
    unsigned short ymag;     /* 0..15   */
    unsigned short sharp;
    unsigned short contrast;
    unsigned short bright;
    unsigned short color;
    unsigned short hue;
};

/* FBIOC(SET|GET)VC3 bitmask definitions */
#define VC3M_STATE    0x00000001
#define VC3M_MODE     0x00000002
#define VC3M_XPOS     0x00000004
#define VC3M_YPOS     0x00000008
#define VC3M_XSIZE    0x00000010
#define VC3M_YSIZE    0x00000020
#define VC3M_XMAG     0x00000040
#define VC3M_YMAG     0x00000080
#define VC3M_SHARP    0x00000100
#define VC3M_CONTRAST 0x00000200
#define VC3M_BRIGHT   0x00000400
#define VC3M_COLOR    0x00000800
#define VC3M_HUE      0x00001000

#endif /* _FBIOC_H */
