/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_FMR_H
#define _ASM_X86_FMR_H

/*
 * Fujitsu FMR register map, for drivers that cannot use the generic PC/AT
 * numbers.  Taken from the cscp-linux fmr70 machine (src/vm/fmr50/) and not
 * checked against FMR hardware documentation.
 */

/* Machine control: address mask, reset, power, text-plane window. */
#define FMR_PORT_CTRL		0x20
/* 32-bit address mask, text planes visible at 0xf8000. */
#define FMR_CTRL_ADDR32		0x10
/* 32-bit address mask, main RAM over 0xf8000-0xfffff. */
#define FMR_CTRL_ADDR32_RAM	0x30

/* Interval timer interrupt gate: bit 7 clears the latch, bits 0-2 enable. */
#define FMR_PORT_TIMER		0x60
#define FMR_TIMER_CLEAR		0x80

/* Two 8259s, slave cascaded into the master's IR7. */
#define FMR_PIC0_CMD		0x00
#define FMR_PIC0_DATA		0x02
#define FMR_PIC1_CMD		0x10
#define FMR_PIC1_DATA		0x12
#define FMR_PIC_CASCADE_IR	7
#define FMR_PIC_VECTOR_BASE	0x20

/* 8253 #0: three counters, control register last.  307.2 kHz input. */
#define FMR_PIT0_CH0		0x40
#define FMR_PIT0_CH1		0x42
#define FMR_PIT0_CH2		0x44
#define FMR_PIT0_CTRL		0x46
/* 8253 #1: channel 1 clocks the 8251 baud rate generator. */
#define FMR_PIT1_CH0		0x50
#define FMR_PIT1_CH1		0x52
#define FMR_PIT1_CH2		0x54
#define FMR_PIT1_CTRL		0x56

/* HD46505 CRT controller: register select and data. */
#define FMR_CRTC_SELECT		0x500
#define FMR_CRTC_DATA		0x502

/* Character and attribute planes, two bytes per cell, 80x25 visible. */
#define FMR_TEXT_PLANE		0xf8000
#define FMR_ATTR_PLANE		0xfa000
#define FMR_PLANE_SIZE		0x2000

/* Built-in 8251: data and status (bit 0 = transmit ready). */
#define FMR_SIO_DATA		0xa00
#define FMR_SIO_STATUS		0xa02
#define FMR_SIO_TX_READY	0x01

/* Battery-backed clock MSM58321 and the DMA controller. */
#define FMR_RTC_DATA		0x70
#define FMR_RTC_CTRL		0x80
#define FMR_DMA_BASE		0xa0

/* SCSI host adapter. */
#define FMR_SCSI_DATA		0xc30
#define FMR_SCSI_CTRL		0xc32

#endif /* _ASM_X86_FMR_H */
