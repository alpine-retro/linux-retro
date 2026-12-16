// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Driver for SWIM (Sander Woz Integrated Machine) floppy controller
 *
 * Copyright (C) 2004, 2008 Laurent Vivier <Laurent@lvivier.info>
 *
 * based on Alastair Bridgewater SWIM analysis, 2001
 * based on SWIM3 driver (c) Paul Mackerras, 1996
 * based on netBSD IWM driver (c) 1997, 1998 Hauke Fath.
 *
 * See also:
 * Inside Macintosh, vol. III, ch. 2
 * https://archive.org/details/SWIMDesignDocs
 * NEC uPD72070 FDC datasheet
 * mkLinux source file swimiiicommonhal.c
 * http://www.mac.linux-m68k.org/devel/iwm.php.html
 * MAME source file sonydriv.cpp
 *
 * 2004-08-21 (lv) - Initial implementation
 * 2008-10-30 (lv) - Port to 2.6
 */

#include <linux/module.h>
#include <linux/fd.h>
#include <linux/slab.h>
#include <linux/blk-mq.h>
#include <linux/major.h>
#include <linux/mutex.h>
#include <linux/hdreg.h>
#include <linux/iopoll.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/platform_device.h>

#ifdef CONFIG_PPC
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#endif

#ifdef CONFIG_M68K
#include <asm/mac_via.h>
#endif

#define CARDNAME "swim"

struct sector_header {
	unsigned char side;
	unsigned char track;
	unsigned char sector;
	unsigned char size;
	unsigned char crc0;
	unsigned char crc1;
} __attribute__((packed));

#define DRIVER_VERSION "Version 0.2 (2008-10-30)"

#define REG(x)	unsigned char x, x ## _pad[0x200 - 1];

struct swim {
	REG(write_data)
	REG(write_mark)
	REG(write_CRC)
	REG(write_parameter)
	REG(write_phase)
	REG(write_setup)
	REG(write_mode0)
	REG(write_mode1)

	REG(read_data)
	REG(read_mark)
	REG(read_error)
	REG(read_parameter)
	REG(read_phase)
	REG(read_setup)
	REG(read_status)
	REG(read_handshake)
} __attribute__((packed));

#define swim_write(base, reg, v)	out_8(&(base)->write_##reg, (v))
#define swim_read(base, reg)		in_8(&(base)->read_##reg)

/* IWM registers */

struct iwm {
	REG(ph0L)
	REG(ph0H)
	REG(ph1L)
	REG(ph1H)
	REG(ph2L)
	REG(ph2H)
	REG(ph3L)
	REG(ph3H)
	REG(mtrOff)
	REG(mtrOn)
	REG(intDrive)
	REG(extDrive)
	REG(q6L)
	REG(q6H)
	REG(q7L)
	REG(q7H)
} __attribute__((packed));

#define iwm_write(base, reg, v)		out_8(&(base)->reg, (v))
#define iwm_read(base, reg)		in_8(&(base)->reg)

/* bits in phase register */

#define SEEK_POSITIVE	0x0F0
#define SEEK_NEGATIVE	0x0F4
#define STEP		0x0F1
#define MOTOR_ON	0x0F2
#define MOTOR_OFF	0x0F6
#define INDEX		0x0F3
#define EJECT		0x0F7
#define SETMFM		0x1F1
#define SETGCR		0x1F5

#define RELAX		0x0F3
#define LSTRB		0x0F8

#define CA_MASK		0x0F7
#define SEL_MASK	0x100

/* Select values for swim_select and swim_readbit */

#define STEPPING	0x0F1
#define READ_DATA_0	0x0F4
#define ONEMEG_DRIVE	0x0F5
#define SINGLE_SIDED	0x0F6
#define DRIVE_PRESENT	0x0F7
#define DISK_IN		0x1F0
#define WRITE_PROT	0x1F1
#define TRACK_ZERO	0x1F2
#define TACHO		0x1F3
#define READ_DATA_1	0x1F4
#define GCR_MODE	0x1F5
#define READY		0x1F6
#define TWOMEG_MEDIA	0x1F7

/* Bits in handshake register */

#define SENSE		0x08
#define DAT2BYTE	0x40
#define DAT1BYTE	0x80

/* bits in setup register */

#define S_FCLK_DIV2	0x08
#define S_IBM_DRIVE	0x20

/* bits in mode register */

#define CLFIFO		0x01
#define ENBL1		0x02
#define ENBL2		0x04
#define ACTION		0x08
#define WRITE_MODE	0x10
#define ISM_SELECT	0x40
#define MOTON		0x80

enum drive_location {
	NO_DRIVE = 0,
	INTERNAL_DRIVE = BIT(1),
	EXTERNAL_DRIVE = BIT(2),
};

enum media_type {
	DD_MEDIA,
	HD_MEDIA,
};

struct floppy_state {

	/* physical properties */

	enum drive_location location;	/* internal or external drive */
	int head_number;		/* single- or double-sided drive */

	/* media */

	int disk_in;
	int ejected;
	enum media_type type;
	int write_protected;

	unsigned int total_secs;
	unsigned int secpercyl;
	unsigned int secpertrack;

	/* in-use information */

	int track;
	int ref_count;
	bool registered;

	struct gendisk *disk;
	struct blk_mq_tag_set tag_set;

	/* parent controller */

	struct swim_priv *swd;
};

enum motor_action {
	OFF,
	ON,
};

enum head {
	LOWER_HEAD = 0,
	UPPER_HEAD = 1,
};

#define FD_MAX_UNIT	2

struct swim_priv {
	struct swim __iomem *base;
	int floppy_count;
	struct floppy_state unit[FD_MAX_UNIT];
};

extern int swim_read_sector_header(struct swim __iomem *base,
				   struct sector_header *header);
extern int swim_read_sector_data(struct swim __iomem *base,
				 unsigned char *data);

static DEFINE_MUTEX(swim_mutex);

#ifdef CONFIG_PPC
#define SWIM_PPC_VIA1_BASE	0x50f00000
#define SWIM_PPC_VIA1_SIZE	0x2000
#define SWIM_PPC_VIA1_VBUF_A	0x1e00
#define SWIM_PPC_VIA1_HEAD_SEL	0x20

static void __iomem *swim_via1;

static inline void swim_set_head(int sel)
{
	u8 v;

	if (!swim_via1)
		return;

	v = in_8(swim_via1 + SWIM_PPC_VIA1_VBUF_A);
	if (sel)
		v |= SWIM_PPC_VIA1_HEAD_SEL;
	else
		v &= ~SWIM_PPC_VIA1_HEAD_SEL;
	out_8(swim_via1 + SWIM_PPC_VIA1_VBUF_A, v);
}
#else
static inline void swim_set_head(int sel)
{
	via1_set_head(sel);
}
#endif

static void set_swim_mode(struct swim __iomem *base, int enable)
{
	struct iwm __iomem *iwm_base = (struct iwm __iomem *)base;
	unsigned long flags;

	if (!enable) {
		swim_write(base, mode0, ACTION);
		swim_write(base, mode0, ENBL1 | ENBL2 | MOTON);
		swim_write(base, mode0, ISM_SELECT);
		iwm_read(iwm_base, q7L);
		return;
	}

	local_irq_save(flags);

	iwm_read(iwm_base, q7L);
	iwm_read(iwm_base, q6L);
	iwm_read(iwm_base, mtrOff);
	iwm_read(iwm_base, q6H);

	iwm_write(iwm_base, q7H, 0x57);
	iwm_write(iwm_base, q7H, 0x17);
	iwm_write(iwm_base, q7H, 0x57);
	iwm_write(iwm_base, q7H, 0x57);

	local_irq_restore(flags);
}

static int get_swim_mode(struct swim __iomem *base)
{
	unsigned long flags;

	local_irq_save(flags);

	swim_write(base, phase, 0xf5);
	if (swim_read(base, phase) != 0xf5)
		goto is_iwm;
	swim_write(base, phase, 0xf6);
	if (swim_read(base, phase) != 0xf6)
		goto is_iwm;
	swim_write(base, phase, 0xf7);
	if (swim_read(base, phase) != 0xf7)
		goto is_iwm;
	local_irq_restore(flags);
	return 1;
is_iwm:
	local_irq_restore(flags);
	return 0;
}

static inline void swim_select(struct swim __iomem *base, int sel)
{
	swim_write(base, phase, RELAX);

	swim_set_head(sel & SEL_MASK);

	swim_write(base, phase, sel & CA_MASK);
}

static inline void swim_action(struct swim __iomem *base, int action)
{
	unsigned long flags;

	local_irq_save(flags);

	swim_select(base, action);
	udelay(1);
	swim_write(base, phase, action | LSTRB);
	udelay(2);
	swim_write(base, phase, action);
	udelay(1);

	local_irq_restore(flags);
}

static inline bool swim_readbit(struct swim __iomem *base, int bit)
{
	int stat;

	swim_select(base, bit);

	udelay(10);

	stat = swim_read(base, handshake);

	return (stat & SENSE) == 0;
}

static int swim_readbit_timeout(struct swim __iomem *base, int bit,
				bool val, unsigned int timeout_us)
{
	bool state;

	return read_poll_timeout(swim_readbit, state, state == val,
				 1000, timeout_us, false, base, bit);
}

static int swim_readbit_timeout_atomic(struct swim __iomem *base, int bit,
				       bool val, unsigned int timeout_us)
{
	bool state;

	return read_poll_timeout_atomic(swim_readbit, state, state == val,
					1, timeout_us, false, base, bit);
}

#define swim_READY_timeout(base) \
({ \
	int ret = swim_readbit_timeout(base, READY, true, 1000 * 1000); \
	if (ret) \
		printk(KERN_DEBUG "%s: drive not ready\n", __func__); \
	ret; \
})

static void swim_drive(struct swim __iomem *base,
			      enum drive_location location)
{
	if (location == INTERNAL_DRIVE) {
		swim_write(base, mode0, EXTERNAL_DRIVE); /* clear drive 1 bit */
		swim_write(base, mode1, INTERNAL_DRIVE); /* set drive 0 bit */
		swim_write(base, mode1, MOTON);
	} else if (location == EXTERNAL_DRIVE) {
		swim_write(base, mode0, INTERNAL_DRIVE); /* clear drive 0 bit */
		swim_write(base, mode1, EXTERNAL_DRIVE); /* set drive 1 bit */
		swim_write(base, mode1, MOTON);
	} else {
		swim_write(base, mode0, INTERNAL_DRIVE);
		swim_write(base, mode0, EXTERNAL_DRIVE);
		swim_write(base, mode0, MOTON);
	}
	udelay(1);
}

static void swim_motor(struct swim __iomem *base,
		       enum motor_action action)
{
	if (action == ON) {
		swim_action(base, MOTOR_ON);
		swim_readbit_timeout(base, MOTOR_ON, true, 2000 * 1000);
	} else if (action == OFF) {
		swim_action(base, MOTOR_OFF);
		swim_write(base, phase, RELAX);
	}
}

static void swim_eject(struct swim __iomem *base)
{
	swim_action(base, EJECT);
	swim_readbit_timeout(base, DISK_IN, false, 2000 * 1000);
	msleep(1);
}

static inline void swim_head(struct swim __iomem *base, enum head head)
{
	if (head == UPPER_HEAD)
		swim_select(base, READ_DATA_1);
	else if (head == LOWER_HEAD)
		swim_select(base, READ_DATA_0);
}

static int swim_step(struct swim __iomem *base)
{
	swim_action(base, STEP);
	udelay(150);
	return swim_readbit_timeout_atomic(base, STEPPING, false, 20 * 1000);
}

static int swim_track00(struct swim __iomem *base)
{
	int try;

	swim_action(base, SEEK_NEGATIVE);

	for (try = 0; try < 100; try++) {
		msleep(3);

		if (swim_readbit(base, TRACK_ZERO))
			return 0;

		if (swim_step(base))
			break;
	}

	pr_err("swim: track zero recalibration failed\n");
	return -1;
}

static int swim_seek(struct swim __iomem *base, int step)
{
	if (step < 0) {
		swim_action(base, SEEK_NEGATIVE);
		step = -step;
	} else if (step > 0)
		swim_action(base, SEEK_POSITIVE);
	udelay(1);

	swim_READY_timeout(base);

	if (step == 0)
		return 0;

	for (; step > 0; step--) {
		if (swim_step(base))
			return -1;
	}

	msleep(30);
	swim_READY_timeout(base);

	return 0;
}

static int swim_track(struct floppy_state *fs, int track)
{
	struct swim __iomem *base = fs->swd->base;
	int ret;

	ret = swim_seek(base, track - fs->track);

	if (ret == 0)
		fs->track = track;
	else {
		swim_track00(base);
		fs->track = 0;
	}

	return ret;
}

static int floppy_eject(struct floppy_state *fs)
{
	struct swim __iomem *base = fs->swd->base;

	swim_drive(base, fs->location);
	swim_track(fs, 1);
	swim_motor(base, OFF);
	swim_eject(base);
	swim_drive(base, NO_DRIVE);

	fs->disk_in = 0;
	fs->ejected = 1;

	return 0;
}

static unsigned int swim_read_sector_range(struct floppy_state *fs,
					unsigned int side, unsigned int track,
					unsigned int start, unsigned int count,
					unsigned char *buffer)
{
	struct swim __iomem *base = fs->swd->base;
	unsigned long flags;
	struct sector_header header;
	int i, bits = 0;

	for (i = 0; i < 18; i++) { /* A track has at most 18 sectors */
		if (i >= count)
			break;
		bits |= BIT(i);
	}

	local_irq_save(flags);
	for (i = 0; i < 36; i++) {
		if (bits == 0) /* All count sectors were read ok */
			break;

		if (swim_read_sector_header(base, &header) ||
		    swim_read(base, error) || header.track != track ||
		    header.side != side || header.size != 2)
			continue;

		if (header.sector >= start && header.sector < start + count) {
			unsigned int offset = header.sector - start;
			int ret;

			if ((bits & BIT(offset)) == 0)
				continue; /* This sector was already read ok */

			ret = swim_read_sector_data(base, buffer + 512 * offset);
			if (ret == 512 && swim_read(base, error) == 0)
				bits &= ~BIT(offset);
		}
	}
	local_irq_restore(flags);

	return bits ? ffs(bits) - 1 : count; /* No. of contiguous ok sectors */
}

static blk_status_t floppy_read_sectors(struct floppy_state *fs,
					unsigned int req_sector,
					unsigned int sectors_nb,
					unsigned char *buffer)
{
	struct swim __iomem *base = fs->swd->base;
	unsigned int failures = 0;

	swim_drive(base, fs->location);
	swim_READY_timeout(base);

	while (sectors_nb) {
		unsigned int cyl, x, head, sector, n, ret;

		cyl = req_sector / fs->secpercyl;
		x = req_sector % fs->secpercyl;
		head = (x >= fs->secpertrack) ? 1 : 0;
		sector = x % fs->secpertrack;
		n = min(sectors_nb, fs->secpertrack - sector);

		swim_track(fs, cyl);
		swim_head(base, head);

		ret = swim_read_sector_range(fs, head, cyl, sector + 1, n, buffer);
		if (ret != n)
			++failures;
		if (failures >= 5)
			return BLK_STS_IOERR;

		buffer += 512 * ret;
		sectors_nb -= ret;
		req_sector += ret;
	}

	return 0;
}

static blk_status_t swim_queue_rq(struct blk_mq_hw_ctx *hctx,
				  const struct blk_mq_queue_data *bd)
{
	struct floppy_state *fs = hctx->queue->queuedata;
	struct request *req = bd->rq;
	blk_status_t err;

	mutex_lock(&swim_mutex);

	blk_mq_start_request(req);

	/* TODO: writes are rejected; format ioctls are not implemented. */
	if (!fs->disk_in || rq_data_dir(req) == WRITE) {
		err = BLK_STS_IOERR;
		goto out;
	}

	do {
		err = floppy_read_sectors(fs, blk_rq_pos(req),
					  blk_rq_cur_sectors(req),
					  bio_data(req->bio));
	} while (blk_update_request(req, err, blk_rq_cur_bytes(req)));
	__blk_mq_end_request(req, err);

	err = BLK_STS_OK;
out:
	mutex_unlock(&swim_mutex);
	return err;

}

static struct floppy_struct floppy_type[4] = {
	{    0,  0, 0,  0, 0, 0x00, 0x00, 0x00, 0x00, NULL }, /* no testing */
	{  720,  9, 1, 80, 0, 0x2A, 0x02, 0xDF, 0x50, NULL }, /* 360KB SS 3.5"*/
	{ 1440,  9, 2, 80, 0, 0x2A, 0x02, 0xDF, 0x50, NULL }, /* 720KB 3.5" */
	{ 2880, 18, 2, 80, 0, 0x1B, 0x00, 0xCF, 0x6C, NULL }, /* 1.44MB 3.5" */
};

static int get_floppy_geometry(struct floppy_state *fs, int type,
			       struct floppy_struct **g)
{
	if (type >= ARRAY_SIZE(floppy_type))
		return -EINVAL;

	if (type)
		*g = &floppy_type[type];
	else if (fs->type == HD_MEDIA) /* High-Density media */
		*g = &floppy_type[3];
	else if (fs->head_number == 2) /* double-sided */
		*g = &floppy_type[2];
	else
		*g = &floppy_type[1];

	return 0;
}

static void setup_medium(struct floppy_state *fs)
{
	struct swim __iomem *base = fs->swd->base;

	if (swim_readbit(base, DISK_IN)) {
		struct floppy_struct *g;

		fs->disk_in = 1;
		fs->write_protected = swim_readbit(base, WRITE_PROT);
		fs->type = swim_readbit(base, TWOMEG_MEDIA) ?
			   HD_MEDIA : DD_MEDIA;
		fs->head_number = swim_readbit(base, SINGLE_SIDED) ? 1 : 2;
		get_floppy_geometry(fs, 0, &g);
		fs->total_secs = g->size;
		fs->secpercyl = g->head * g->sect;
		fs->secpertrack = g->sect;
	} else {
		fs->disk_in = 0;
	}
}

static int floppy_open(struct gendisk *disk, blk_mode_t mode)
{
	struct floppy_state *fs = disk->private_data;
	struct swim __iomem *base = fs->swd->base;
	int err;

	if (fs->ref_count == -1 || (fs->ref_count && mode & BLK_OPEN_EXCL))
		return -EBUSY;
	if (mode & BLK_OPEN_EXCL)
		fs->ref_count = -1;
	else
		fs->ref_count++;

	swim_drive(base, fs->location);

	if (fs->ejected)
		setup_medium(fs);
	if (!fs->disk_in) {
		err = -ENXIO;
		goto out;
	}

	swim_motor(base, ON);
	swim_action(base, SETMFM);
	msleep(30);
	swim_READY_timeout(base);

	set_capacity(fs->disk, fs->total_secs);

	if (mode & BLK_OPEN_NDELAY)
		return 0;

	if (mode & (BLK_OPEN_READ | BLK_OPEN_WRITE)) {
		if (disk_check_media_change(disk) && fs->disk_in)
			fs->ejected = 0;
		if ((mode & BLK_OPEN_WRITE) && fs->write_protected) {
			err = -EROFS;
			goto out;
		}
	}
	return 0;
out:
	if (fs->ref_count < 0)
		fs->ref_count = 0;
	else if (fs->ref_count > 0)
		--fs->ref_count;

	if (fs->ref_count == 0) {
		swim_motor(base, OFF);
		swim_drive(base, NO_DRIVE);
	}
	return err;
}

static int floppy_unlocked_open(struct gendisk *disk, blk_mode_t mode)
{
	int ret;

	mutex_lock(&swim_mutex);
	ret = floppy_open(disk, mode);
	mutex_unlock(&swim_mutex);

	return ret;
}

static void floppy_release(struct gendisk *disk)
{
	struct floppy_state *fs = disk->private_data;
	struct swim __iomem *base = fs->swd->base;

	mutex_lock(&swim_mutex);
	if (fs->ref_count < 0)
		fs->ref_count = 0;
	else if (fs->ref_count > 0)
		--fs->ref_count;

	if (fs->ref_count == 0) {
		swim_drive(base, fs->location);
		swim_motor(base, OFF);
		swim_drive(base, NO_DRIVE);
	}
	mutex_unlock(&swim_mutex);
}

static int floppy_ioctl(struct block_device *bdev, blk_mode_t mode,
			unsigned int cmd, unsigned long param)
{
	struct floppy_state *fs = bdev->bd_disk->private_data;
	int err;

	if ((cmd & 0x80) && !capable(CAP_SYS_ADMIN))
		return -EPERM;

	switch (cmd) {
	case FDEJECT:
		if (fs->ref_count != 1)
			return -EBUSY;
		mutex_lock(&swim_mutex);
		err = floppy_eject(fs);
		mutex_unlock(&swim_mutex);
		return err;

	case FDGETPRM:
		if (copy_to_user((void __user *) param, (void *) &floppy_type,
				 sizeof(struct floppy_struct)))
			return -EFAULT;
		return 0;
	}
	return -ENOTTY;
}

static int floppy_getgeo(struct block_device *bdev, struct hd_geometry *geo)
{
	struct floppy_state *fs = bdev->bd_disk->private_data;
	struct floppy_struct *g;
	int ret;

	ret = get_floppy_geometry(fs, 0, &g);
	if (ret)
		return ret;

	geo->heads = g->head;
	geo->sectors = g->sect;
	geo->cylinders = g->track;

	return 0;
}

static unsigned int floppy_check_events(struct gendisk *disk,
					unsigned int clearing)
{
	struct floppy_state *fs = disk->private_data;

	return fs->ejected ? DISK_EVENT_MEDIA_CHANGE : 0;
}

static const struct block_device_operations floppy_fops = {
	.owner		 = THIS_MODULE,
	.open		 = floppy_unlocked_open,
	.release	 = floppy_release,
	.ioctl		 = floppy_ioctl,
	.getgeo		 = floppy_getgeo,
	.check_events	 = floppy_check_events,
};

static int swim_add_floppy(struct swim_priv *swd, enum drive_location location)
{
	struct floppy_state *fs = &swd->unit[swd->floppy_count];
	struct swim __iomem *base = swd->base;

	fs->swd = swd;
	fs->location = location;

	swim_motor(base, OFF);

	fs->type = HD_MEDIA;
	fs->head_number = 2;

	fs->ref_count = 0;
	fs->ejected = 1;
	fs->track = 0;

	swd->floppy_count++;

	return 0;
}

static const struct blk_mq_ops swim_mq_ops = {
	.queue_rq = swim_queue_rq,
};

static void swim_cleanup_floppy_disk(struct floppy_state *fs)
{
	struct gendisk *disk = fs->disk;

	if (!disk)
		return;

	if (fs->registered)
		del_gendisk(fs->disk);

	put_disk(disk);
	blk_mq_free_tag_set(&fs->tag_set);
}

static void swim_set_parameters(struct swim __iomem *base)
{
	unsigned int i;
	static const u8 mem[] = { 0x18, 0x41, 0x2e, 0x2e, 0x18, 0x18, 0x1b, 0x1b,
				  0x2f, 0x2f, 0x19, 0x19, 0x97, 0x1b, 0x57, 0x3b, };

	swim_write(base, mode0, 0); /* reset parameter memory index */
	for (i = 0; i < 16; ++i)
		swim_write(base, parameter, mem[i]);
}

static int swim_floppy_init(struct platform_device *pdev)
{
	struct swim_priv *swd = platform_get_drvdata(pdev);
	unsigned int *data = pdev->dev.platform_data;
	unsigned int fclk_div2 = data ? *data : 0;
	struct queue_limits lim = {
		.features = BLK_FEAT_ROTATIONAL,
	};
	int err;
	int drive;
	struct swim __iomem *base = swd->base;

	swim_write(base, setup, S_IBM_DRIVE | (fclk_div2 ? S_FCLK_DIV2 : 0));

	swim_set_parameters(base);

	/* scan floppy drives */

	swim_drive(base, INTERNAL_DRIVE);
	if (swim_readbit(base, DRIVE_PRESENT) &&
	    !swim_readbit(base, ONEMEG_DRIVE) && !swim_track00(base))
		swim_add_floppy(swd, INTERNAL_DRIVE);
	swim_drive(base, EXTERNAL_DRIVE);
	if (swim_readbit(base, DRIVE_PRESENT) &&
	    !swim_readbit(base, ONEMEG_DRIVE) && !swim_track00(base))
		swim_add_floppy(swd, EXTERNAL_DRIVE);
	swim_drive(base, NO_DRIVE);

	/* register floppy drives */

	err = register_blkdev(FLOPPY_MAJOR, "fd");
	if (err) {
		printk(KERN_ERR "Unable to get major %d for SWIM floppy\n",
		       FLOPPY_MAJOR);
		return -EBUSY;
	}

	for (drive = 0; drive < swd->floppy_count; drive++) {
		err = blk_mq_alloc_sq_tag_set(&swd->unit[drive].tag_set,
				&swim_mq_ops, 2, BLK_MQ_F_BLOCKING | BLK_MQ_F_SHOULD_MERGE);
		if (err)
			goto exit_put_disks;

		swd->unit[drive].disk =
			blk_mq_alloc_disk(&swd->unit[drive].tag_set, &lim,
					  &swd->unit[drive]);
		if (IS_ERR(swd->unit[drive].disk)) {
			blk_mq_free_tag_set(&swd->unit[drive].tag_set);
			err = PTR_ERR(swd->unit[drive].disk);
			goto exit_put_disks;
		}
	}

	for (drive = 0; drive < swd->floppy_count; drive++) {
		swd->unit[drive].disk->flags = GENHD_FL_REMOVABLE;
		swd->unit[drive].disk->major = FLOPPY_MAJOR;
		swd->unit[drive].disk->first_minor = drive;
		swd->unit[drive].disk->minors = 1;
		sprintf(swd->unit[drive].disk->disk_name, "fd%d", drive);
		swd->unit[drive].disk->fops = &floppy_fops;
		swd->unit[drive].disk->flags |= GENHD_FL_NO_PART;
		swd->unit[drive].disk->events = DISK_EVENT_MEDIA_CHANGE;
		swd->unit[drive].disk->private_data = &swd->unit[drive];
		set_capacity(swd->unit[drive].disk, 2880);
		err = add_disk(swd->unit[drive].disk);
		if (err)
			goto exit_put_disks;
		swd->unit[drive].registered = true;
	}

	return 0;

exit_put_disks:
	unregister_blkdev(FLOPPY_MAJOR, "fd");
	do {
		swim_cleanup_floppy_disk(&swd->unit[drive]);
	} while (drive--);
	return err;
}

static int swim_probe(struct platform_device *dev)
{
	struct resource *res;
	struct swim __iomem *swim_base;
	struct swim_priv *swd;
	int ret;

#ifdef CONFIG_PPC
	res = platform_get_resource(dev, IORESOURCE_MEM, 0);
	if (!res) {
		ret = -ENODEV;
		goto out;
	}

	/* NBPMAC macio devices already own their memory resources. */
	swim_base = devm_ioremap(&dev->dev, res->start, resource_size(res));
	if (!swim_base) {
		ret = -ENOMEM;
		goto out;
	}

	swim_via1 = devm_ioremap(&dev->dev, SWIM_PPC_VIA1_BASE,
				 SWIM_PPC_VIA1_SIZE);
	if (!swim_via1) {
		ret = -ENOMEM;
		goto out;
	}
#else
	res = platform_get_resource(dev, IORESOURCE_MEM, 0);
	if (!res) {
		ret = -ENODEV;
		goto out;
	}

	if (!request_mem_region(res->start, resource_size(res), CARDNAME)) {
		ret = -EBUSY;
		goto out;
	}

	swim_base = (struct swim __iomem *)res->start;
	if (!swim_base) {
		ret = -ENOMEM;
		goto out_release_io;
	}
#endif

	/* probe device */

	set_swim_mode(swim_base, 1);
	if (!get_swim_mode(swim_base)) {
		printk(KERN_INFO "SWIM device not found !\n");
		ret = -ENODEV;
		goto out_release_io;
	}

	/* set platform driver data */

	swd = kzalloc(sizeof(struct swim_priv), GFP_KERNEL);
	if (!swd) {
		ret = -ENOMEM;
		goto out_release_io;
	}
	platform_set_drvdata(dev, swd);

	swd->base = swim_base;

	ret = swim_floppy_init(dev);
	if (ret)
		goto out_kfree;

	return 0;

out_kfree:
	kfree(swd);
out_release_io:
#ifdef CONFIG_PPC
	swim_via1 = NULL;
#else
	release_mem_region(res->start, resource_size(res));
#endif
out:
	return ret;
}

static void swim_remove(struct platform_device *dev)
{
	struct swim_priv *swd = platform_get_drvdata(dev);
	int drive;
#ifndef CONFIG_PPC
	struct resource *res;
#endif

	for (drive = 0; drive < swd->floppy_count; drive++)
		swim_cleanup_floppy_disk(&swd->unit[drive]);

	unregister_blkdev(FLOPPY_MAJOR, "fd");

	/* eject floppies */

	for (drive = 0; drive < swd->floppy_count; drive++)
		floppy_eject(&swd->unit[drive]);

#ifdef CONFIG_PPC
	swim_via1 = NULL;
#else
	res = platform_get_resource(dev, IORESOURCE_MEM, 0);
	if (res)
		release_mem_region(res->start, resource_size(res));
#endif

	kfree(swd);
}

static struct platform_driver swim_driver = {
	.probe		= swim_probe,
	.remove_new	= swim_remove,
	.driver		= {
		.name	= CARDNAME,
	},
};

#ifdef CONFIG_PPC
static struct platform_device *swim_pdev;
static u32 swim_fclk_div2 = 1;

static int __init swim_ppc_register_device(void)
{
	struct platform_device_info pdevinfo = { };
	struct device_node *np;
	struct resource res;
	int ret;

	np = of_find_node_by_name(NULL, "swim2");
	if (!np)
		return -ENODEV;

	if (!of_device_is_available(np)) {
		ret = -ENODEV;
		goto out_put;
	}

	ret = of_address_to_resource(np, 0, &res);
	if (ret)
		goto out_put;

	/* The SWIM register window spans 0x2000, though old DTS files
	 * only described the first 0x1000 bytes.
	 */
	if (resource_size(&res) < 0x2000)
		res.end = res.start + 0x2000 - 1;

	pdevinfo.name = CARDNAME;
	pdevinfo.id = PLATFORM_DEVID_NONE;
	pdevinfo.fwnode = of_fwnode_handle(np);
	pdevinfo.res = &res;
	pdevinfo.num_res = 1;
	pdevinfo.data = &swim_fclk_div2;
	pdevinfo.size_data = sizeof(swim_fclk_div2);

	swim_pdev = platform_device_register_full(&pdevinfo);
	if (IS_ERR(swim_pdev)) {
		ret = PTR_ERR(swim_pdev);
		swim_pdev = NULL;
		goto out_put;
	}

	of_node_put(np);
	return 0;

out_put:
	of_node_put(np);
	return ret;
}
#endif

static int __init swim_init(void)
{
	int ret;

	printk(KERN_INFO "SWIM floppy driver %s\n", DRIVER_VERSION);

#ifdef CONFIG_PPC
	ret = swim_ppc_register_device();
	if (ret && ret != -ENODEV)
		return ret;
#endif

	ret = platform_driver_register(&swim_driver);
	if (ret) {
#ifdef CONFIG_PPC
		if (swim_pdev) {
			platform_device_unregister(swim_pdev);
			swim_pdev = NULL;
		}
#endif
		return ret;
	}

	return 0;
}
module_init(swim_init);

static void __exit swim_exit(void)
{
	platform_driver_unregister(&swim_driver);
#ifdef CONFIG_PPC
	if (swim_pdev) {
		platform_device_unregister(swim_pdev);
		swim_pdev = NULL;
	}
#endif
}
module_exit(swim_exit);

MODULE_DESCRIPTION("Driver for SWIM floppy controller");
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Laurent Vivier <laurent@lvivier.info>");
MODULE_ALIAS_BLOCKDEV_MAJOR(FLOPPY_MAJOR);
