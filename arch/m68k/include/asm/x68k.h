/* SPDX-License-Identifier: GPL-2.0 */
/*
 * asm/x68k.h -- definitions shared by the X68000 (no-MMU) and X68030
 *		  (MMU) ports
 */

#ifndef _M68K_X68K_H_
#define _M68K_X68K_H_

#include <asm/irq.h>

/* On-board MC68901 MFP; registers are byte-wide at odd addresses */
#define X68K_MFP_BASE		0x00e88000
#define X68K_MFP_GPIP		0x01
#define X68K_MFP_IERA		0x07
#define X68K_MFP_IERB		0x09
#define X68K_MFP_IMRA		0x13
#define X68K_MFP_IMRB		0x15
#define X68K_MFP_VR		0x17
#define X68K_MFP_TCDCR		0x1d
#define X68K_MFP_TCDR		0x23
#define X68K_MFP_RSR		0x2b
#define X68K_MFP_UDR		0x2f

/* MFP interrupt channels (0-7 in IERB/IMRB, 8-15 in IERA/IMRA) */
#define X68K_MFP_TIMER_C	5
#define X68K_MFP_KBD		12

/*
 * The no-MMU port uses the MFP channel as the Linux IRQ number, while the
 * MMU port maps the channels above the generic m68k user interrupt range.
 */
#ifdef CONFIG_X68KMMU
#define X68K_MFP_IRQ(ch)	((ch) + IRQ_USER)
#else
#define X68K_MFP_IRQ(ch)	(ch)
#endif

#endif /* _M68K_X68K_H_ */
