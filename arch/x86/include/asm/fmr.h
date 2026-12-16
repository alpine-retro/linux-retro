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

/*
 * Battery-backed clock MSM58321 and the DMA controller.
 *
 * The clock hangs off the interval timer interface rather than off a CMOS
 * port pair: 0x70 is a four bit data bus and 0x80 a command latch.
 */
#define FMR_RTC_DATA		0x70
#define FMR_RTC_CTRL		0x80
/* Command latch bits. */
#define FMR_RTC_CS		0x80	/* chip select */
#define FMR_RTC_READ		0x04	/* /RD: the chip drives the bus */
#define FMR_RTC_WRITE		0x02	/* /WR: falling edge stores a digit */
#define FMR_RTC_ADDR_WRITE	0x01	/* falling edge latches the address */
/* Data port: the low nibble is the digit, bit 7 the /BUSY output. */
#define FMR_RTC_DATA_MASK	0x0f
/* Digit addresses, one decimal digit each, two per time field. */
#define FMR_RTC_REG_SEC_LO	0x00
#define FMR_RTC_REG_SEC_HI	0x01
#define FMR_RTC_REG_MIN_LO	0x02
#define FMR_RTC_REG_MIN_HI	0x03
#define FMR_RTC_REG_HOUR_LO	0x04
#define FMR_RTC_REG_HOUR_HI	0x05
#define FMR_RTC_REG_WDAY	0x06
#define FMR_RTC_REG_MDAY_LO	0x07
#define FMR_RTC_REG_MDAY_HI	0x08
#define FMR_RTC_REG_MON_LO	0x09
#define FMR_RTC_REG_MON_HI	0x0a
#define FMR_RTC_REG_YEAR_LO	0x0b
#define FMR_RTC_REG_YEAR_HI	0x0c
#define FMR_RTC_NREGS		13
/* Flags in the tens-of-hours register. */
#define FMR_RTC_HOUR_24		0x08
#define FMR_RTC_HOUR_PM		0x04

#define FMR_DMA_BASE		0xa0

/* SCSI host adapter. */
#define FMR_SCSI_DATA		0xc30
#define FMR_SCSI_CTRL		0xc32

#ifndef __ASSEMBLY__
#include <linux/dma-mapping.h>
#include <linux/init.h>
#include <linux/types.h>

struct rtc_time;
struct timespec64;

#ifdef CONFIG_X86_FMR
/* arch/x86/platform/fmr/fmr.c */
void __init fmr_init_platform(void);

/* arch/x86/platform/fmr/fmr_rtc.c */
void fmr_get_wallclock(struct timespec64 *now);
int fmr_set_wallclock(const struct timespec64 *now);
int fmr_rtc_read_time(struct rtc_time *tm);
int fmr_rtc_set_time(const struct rtc_time *tm);

/* arch/x86/platform/fmr/fmr_dma.c */
void __init fmr_dma_init(void);
int fmr_dma_start(unsigned int channel, unsigned long phys,
		  unsigned int count, bool to_memory);
void fmr_dma_stop(unsigned int channel);
int fmr_dma_wait(unsigned int channel);
unsigned int fmr_dma_remaining(unsigned int channel);
void *fmr_dma_alloc(size_t *size, dma_addr_t *addr);
void fmr_dma_free(void *buf, size_t size);
#else
static inline void __init fmr_init_platform(void) { }
#endif
#endif /* __ASSEMBLY__ */

#endif /* _ASM_X86_FMR_H */
