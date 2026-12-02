// SPDX-License-Identifier: GPL-2.0-only
/*
 *  Copyright (C) 1992        TECO (TOWNS version patch)
 *  Copyright (C) 1994        S.Nomura  add FMR/TOWNS DOS partition type
 */

#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/major.h>
#include <linux/string.h>
#include <linux/blkdev.h>
#include <linux/init.h>

#include <asm/byteorder.h>

#include "check.h"

#define TOWNS_MAX_PARTITION 10

struct fm_partition {
	unsigned char boot_ind;		/* 0xff - active (unused) */
	unsigned char id;		/* only 0x10 use (XENIX) */
	unsigned long start_sect;	/* starting sector counting from 0 */
	unsigned long nr_sects;		/* nr of sectors in partition */
	unsigned char sys_name[10];     /* system name */	
	unsigned char password[6];      /* password */	
	unsigned char pat_name[16];     /* partition name */	
} __attribute__((packed));

int fujitsu_fm_partition(struct parsed_partitions *state)
{
	int i;
	unsigned int sector_size;
	unsigned char *data;
	Sector sect;
	int slot = 1;
	struct fm_partition *p;

	if (!(data = read_part_sector(state,0, &sect))) {
		printk(" unable to read partition table\n");
		return -1;
	}
	sector_size = queue_logical_block_size(state->disk->queue);
#ifdef CONFIG_FM_PARTITION_PHYSICAL_ORDER
	for (i=1 ; i<=TOWNS_MAX_PARTITION ; i++) {
	    p = (struct fm_partition *)
		(sector_size + 0x20+(i-1)*0x30 + (void *)data);
	    if(p->id != 0) {
		/* temporary decliment nr_sects by 1 */
		put_partition(state, slot++, p->start_sect, p->nr_sects-1);
	    }
 	}
#else	/* CONFIG_FM_PARTITION_PHYSICAL_ORDER */
	for (i=1 ; i<=TOWNS_MAX_PARTITION ; i++) {
	    p = (struct fm_partition *)
		(sector_size + 0x20+(i-1)*0x30 + (void *)data);
	    if(p->id ==0x20 || p->id ==0x21) { /* 0x20 is LINUX (^_^; */
		/* temporary decliment nr_sects by 1 */
		put_partition(state, slot++, p->start_sect, p->nr_sects-1);
	    }
 	}
 	for (i=1 ; i<=TOWNS_MAX_PARTITION ; i++) {
	    p = (struct fm_partition *)
		(sector_size + 0x20+(i-1)*0x30 + (void *)data);
	    if(p->id ==0x01 || p->id ==0x04 || p->id ==0x06) {
		/* 0x01/4/6 is MS-DOG (^_^;;; */
		/* temporary decliment nr_sects by 1 */
		put_partition(state, slot++, p->start_sect, p->nr_sects-1);
	    }
 	}
#endif	/* CONFIG_FM_PARTITION_PHYSICAL_ORDER */
	printk("\n");
	put_dev_sector(sect);
	return 1;
}
