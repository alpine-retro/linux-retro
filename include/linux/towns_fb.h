// SPDX-License-Identifier: GPL-2.0-only
/*
 * TOWNS Frame Buffer
 *         By S.Nomura
 *         Modified by M.Murakami
 *         Modified by S.Nishi
 */
#ifndef __TOWNSOLDFB__
#define __TOWNSOLDFB__

#include <linux/fbioc.h>
#include <linux/major.h>
#include <linux/types.h>
#include <linux/wait.h>
#ifndef FB_MAJOR
#define FB_MAJOR TOWNS_FB_MAJOR
#endif

/* TOWNS */
#define VRAM_BASE     0x80100000  /* 1 page           */
#define VRAM_BASE_L0  0x80000000  /* 2 pages, layer 0 */
#define VRAM_BASE_L1  0x80040000  /* 2 pages, layer 1 */
#define VRAM_SIZE     0x00080000  /* 1 page           */
#define VRAM_SIZE_L0  0x00040000  /* 2 pages, layer 0 */
#define VRAM_SIZE_L1  0x00040000  /* 2 pages, layer 1 */

/* TOWNS2 */
#define VRAM_BASE2    0x00b00000  /* 1 page           */
#define VRAM_BASE2_L0 0x00a00000  /* 2 pages, layer 0 */
#define VRAM_BASE2_L1 0x00a40000  /* 2 pages, layer 1 */
#define VRAM_SIZE2    0x00080000  /* 1 page           */
#define VRAM_SIZE2_L0 0x00040000  /* 2 pages, layer 0 */
#define VRAM_SIZE2_L1 0x00040000  /* 2 pages, layer 1 */

/* High Resolution TOWNS */
#define VRAM_BASE_HRESO    0x83000000 /* 1 page           */
#define VRAM_BASE_HRESO_L0 0x82000000 /* 2 pages, layer 0 */
#define VRAM_BASE_HRESO_L1 0x82800000 /* 2 pages, layer 1 */
#define VRAM_SIZE_HRESO    0x00100000 /* 1 page           */
#define VRAM_SIZE_HRESO_L0 0x00080000 /* 2 pages, layer 0 */
#define VRAM_SIZE_HRESO_L1 0x00080000 /* 2 pages, layer 1 */

struct FrameBuffer {
  unsigned int base, size;
  char *map;
};

extern struct FrameBuffer frameBuf[];

struct vsync_req {
  struct vsync_req *next;
#if 0
  struct wait_queue *proc;
#else
   wait_queue_head_t proc;
#endif
  unsigned int cmd;
  unsigned int minor;
};
  

#define VSYNC_IRQ         (11)
#define CLR_VSYNC         (0x05ca)

#define CRTC_ADDR         (0x0440)
#define CRTC_DATA         (0x0442)
#define VOUT_ADDR         (0x0448)
#define VOUT_DATA         (0x044a)
#define CRTC_OUTPUTCTRL   (0xfda0)
#define CRTC_STAT         (0xfda0)
#define CLUT_CODE         (0xfd90)
#define CLUT_BLUE         (0xfd92)
#define CLUT_RED          (0xfd94)
#define CLUT_GREEN        (0xfd96)

#define CRT_VSYNC         0x01
#define CRT_HSYNC         0x02

#define CRTC2_ID          (0x0470)
#define CRTC2_ADDR        (0x0472)
#define CRTC2_DATA        (0x0474)

/* VideoCard3 Port */
#define VC3_ADDR          (0x047a)
#define VC3_DATA          (0x047c)

void townsfbres_regist(const char *name);
void townsfbres_unregist(const char *name);
void townsfbres_set_regset(int mode);
void townsfbres_doresize(unsigned int w, unsigned int h);
void set_crtc(u_int reg, u_short data);
u_short get_crtc(u_int reg);

#endif /* __TOWNSOLDFB__ */
