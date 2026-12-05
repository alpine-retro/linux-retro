// SPDX-License-Identifier: GPL-2.0
/*
 * Original Microsoft Xbox fixed disk partition map.
 *
 * The Xbox bootloader and dashboard use a hard-coded layout instead of
 * an MBR or GPT.  The layout is only valid for the 8 GB and 10 GB disks
 * shipped with the console; anything above the 8 GB boundary is exposed
 * as a trailing EXTEND partition.
 *
 * Copyright (C) 2002 John Scott Tillman <speedbump@users.sourceforge.net>
 *
 * Based on fs/partitions/xbox.c in the xbox-linux 2.6.16 patch.
 */

#include <linux/blkdev.h>
#include <linux/kernel.h>
#include <linux/string.h>

#include "check.h"

/* All values are 512-byte sectors. */
#define XBOX_CACHE1_START	0x00000400ULL
#define XBOX_CACHE2_START	0x00177400ULL
#define XBOX_CACHE3_START	0x002ee400ULL
#define XBOX_SYSTEM_START	0x00465400ULL
#define XBOX_DATA_START		0x0055f400ULL
#define XBOX_EXTEND_START	0x00ee8ab0ULL

#define XBOX_CACHE1_SIZE	(XBOX_CACHE2_START - XBOX_CACHE1_START)
#define XBOX_CACHE2_SIZE	(XBOX_CACHE3_START - XBOX_CACHE2_START)
#define XBOX_CACHE3_SIZE	(XBOX_SYSTEM_START - XBOX_CACHE3_START)
#define XBOX_SYSTEM_SIZE	(XBOX_DATA_START - XBOX_SYSTEM_START)
#define XBOX_DATA_SIZE		(XBOX_EXTEND_START - XBOX_DATA_START)

#define XBOX_MAGIC_SECTOR	3

/*
 * The detection magic is at the start of the sector, not at the usual
 * 0x1fe MBR signature.  "BRFR" lives in the configuration area and the
 * two FATX tags make a false positive very unlikely.
 */
static bool xbox_has_magic(struct parsed_partitions *state, sector_t sector,
			   const char *magic)
{
	Sector sect;
	void *data;
	bool found;

	data = read_part_sector(state, sector, &sect);
	if (!data)
		return false;

	found = !memcmp(data, magic, 4);
	put_dev_sector(sect);
	return found;
}

int xbox_partition(struct parsed_partitions *state)
{
	sector_t capacity = get_capacity(state->disk);
	sector_t size;
	int slot = 50;

	/*
	 * Don't call read_part_sector() for a disk that cannot contain the
	 * DATA partition: that would mark access_beyond_eod and turn a
	 * normal small disk into an I/O error for the other parsers.
	 */
	if (capacity <= XBOX_DATA_START)
		return 0;

	if (!xbox_has_magic(state, XBOX_MAGIC_SECTOR, "BRFR"))
		return 0;
	if (!xbox_has_magic(state, XBOX_SYSTEM_START, "FATX"))
		return 0;
	if (!xbox_has_magic(state, XBOX_DATA_START, "FATX"))
		return 0;

	/*
	 * Keep the slot numbers stable across kernels.  DATA and SYSTEM
	 * come first because those are the two partitions users normally
	 * mount; the cache partitions follow.
	 */
	put_partition(state, slot++, XBOX_DATA_START, XBOX_DATA_SIZE);
	put_partition(state, slot++, XBOX_SYSTEM_START, XBOX_SYSTEM_SIZE);
	put_partition(state, slot++, XBOX_CACHE1_START, XBOX_CACHE1_SIZE);
	put_partition(state, slot++, XBOX_CACHE2_START, XBOX_CACHE2_SIZE);
	put_partition(state, slot++, XBOX_CACHE3_START, XBOX_CACHE3_SIZE);

	/*
	 * An 8 GB disk ends exactly at XBOX_EXTEND_START.  Larger disks
	 * expose the remainder as EXTEND.  Never subtract past the end:
	 * a short image can still pass the three magic checks.
	 */
	if (capacity > XBOX_EXTEND_START) {
		size = capacity - XBOX_EXTEND_START;
		put_partition(state, slot++, XBOX_EXTEND_START, size);
	}

	strlcat(state->pp_buf, " [xbox]", PAGE_SIZE);
	return 1;
}
