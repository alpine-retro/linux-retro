/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __XBOXFB_H
#define __XBOXFB_H

#include <linux/fb.h>
#include <video/vga.h>
#include <uapi/linux/xboxfbctl.h>

#include "riva_hw.h"

/* GGI compatibility macros */
#define NUM_SEQ_REGS		0x05
#define NUM_CRT_REGS		0x41
#define NUM_GRC_REGS		0x09
#define NUM_ATC_REGS		0x15
#define NUM_CONEXANT_REGS	0x69

/* holds the state of the VGA core and extended Riva hw state from riva_hw.c.
 * From KGI originally. */
struct riva_regs {
	u8 attr[NUM_ATC_REGS];
	u8 crtc[NUM_CRT_REGS];
	u8 gra[NUM_GRC_REGS];
	u8 seq[NUM_SEQ_REGS];
	u8 misc_output;
	RIVA_HW_STATE ext;
	u8 encoder_regs[0x240];
};

struct riva_par {
	RIVA_HW_INST riva;	/* interface to riva_hw.c */
	u32 pseudo_palette[16]; /* default palette */
	u32 palette[16];        /* for Riva128 */
	u8 __iomem *ctrl_base;	/* virtual control register base addr */
	unsigned dclk_max;	/* max DCLK */

	struct riva_regs initial_state;	/* initial startup video mode */
	struct riva_regs current_state;
#ifdef CONFIG_X86
	struct vgastate state;
#endif
	struct mutex open_lock;
	unsigned int ref_count;
	unsigned int Chipset;
	int forceCRTC;
	Bool SecondCRTC;
	int FlatPanel;
	struct pci_dev *pdev;
	int cursor_reset;
	int wc_cookie;
	unsigned long riva_fb_start; /* start of the UMA framebuffer */
	int use_default_var;
	xbox_tv_encoding tv_encoding;
	xbox_av_type av_type;
	xbox_encoder_type video_encoder;
	double hoc;
	double voc;
};

void xboxfb_common_setup(struct riva_par *);
unsigned long xboxfb_get_memlen(struct riva_par *);
unsigned long xboxfb_get_maxdclk(struct riva_par *);

#endif /* __XBOXFB_H */
