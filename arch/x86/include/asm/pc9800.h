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

/* Machine type bits, as reported in the system common area at 0x620. */
#define PC98_TYPE_H98		0x00000020	/* PC-98 H98 */
#define PC98_TYPE_NOTE		0x00000040	/* notebook */
#define PC98_TYPE_EPSON		0x00000002	/* EPSON 98 compatible */

/*
 * What kind of PC-98 (or compatible) this is.  The EPSON model byte and
 * the flag bytes are supplied by the BIOS; the type word only carries
 * useful bits when a PC-98 aware loader filled it in.  Without either,
 * everything stays at the conservative NEC defaults.
 */
struct pc9800_machine_caps {
	u32 type;		/* machine type word from SCA 0x620 */
	u8 epson_model;		/* EPSON model byte from SCA 0x624 */
	bool detected;
	bool epson;
	bool note;
	bool h98;
	bool mem_window;	/* 15-16 MiB is an EPSON memory window */
	unsigned long dma_limit;	/* highest address ISA DMA can reach */
};

extern struct pc9800_machine_caps pc9800_machine_caps;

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
