/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_PC9800_H
#define _ASM_X86_PC9800_H

#include <linux/types.h>

struct pc98_boot_disk_setup;

#ifdef CONFIG_X86_PC9800
/*
 * DMA capabilities of the machine.  The four 8237 channels reach 16 MiB
 * through the classic page registers at 0x21-0x27.  The extended page
 * registers at 0xe05-0xe0b that would lift the limit to 32 bits exist
 * only on later machines and stay disabled until one is confirmed, so
 * DMA buffers must live below 16 MiB and must not cross a 64 KiB
 * boundary.
 */
struct pc9800_dma_caps {
	unsigned int address_bits;	/* 24, or 32 with extended pages */
	unsigned int boundary;		/* transfers must not cross this */
	bool extended_page;
};

extern struct pc9800_dma_caps pc9800_dma_caps;

struct pc9800_rtc_raw {
	u8 sec;		/* BCD */
	u8 min;		/* BCD */
	u8 hour;	/* BCD */
	u8 mday;	/* BCD */
	u8 month_week;	/* month (1-12) in the upper nibble, weekday below */
	u8 year;	/* BCD, two digits */
};

void pc9800_rtc_read_raw(struct pc9800_rtc_raw *raw);
int pc9800_rtc_write_raw(const struct pc9800_rtc_raw *raw);

void pc9800_init_platform(void);
void pc9800_set_boot_disk_info(const struct pc98_boot_disk_setup *info);
bool pc9800_get_boot_disk_geometry(unsigned int *heads,
				   unsigned int *sectors);
bool pc9800_get_boot_disk_geometry_for(unsigned int bios_base,
				       unsigned int unit,
				       unsigned int *heads,
				       unsigned int *sectors);
#else
static inline void pc9800_init_platform(void) { }
static inline void pc9800_set_boot_disk_info(
	const struct pc98_boot_disk_setup *info) { }
static inline bool pc9800_get_boot_disk_geometry(unsigned int *heads,
					  unsigned int *sectors)
{
	return false;
}
static inline bool pc9800_get_boot_disk_geometry_for(unsigned int bios_base,
					      unsigned int unit,
					      unsigned int *heads,
					      unsigned int *sectors)
{
	return false;
}
#endif

#endif /* _ASM_X86_PC9800_H */
