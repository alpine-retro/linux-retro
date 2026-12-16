// SPDX-License-Identifier: GPL-2.0
/*
 * Fujitsu FMR floppy disk.
 *
 * The drive is an MB8877 (WD1793 compatible) at 0x200-0x206, with the drive
 * control register at 0x208 and the drive select register at 0x20c.  Sectors
 * move through DMA channel 0 of the on-board uPD71071 and the controller
 * interrupts on IRQ6 when a command is over.  Reading the status register
 * is the acknowledge - the controller drops its request once it is not
 * busy any more - so the handler takes that read, checks the error bits of
 * what it got, and wakes the waiter.  The media is the machine's 2HD
 * format, 77 tracks of two sides and eight 1024 byte sectors.
 *
 *	0x200	write: command   read: status
 *	0x202	track register
 *	0x204	sector register
 *	0x206	data register
 *	0x208	write: interrupt enable (bit 0), MFM (bit 1), side (bit 2),
 *		       motor on (bit 4)
 *		read:  bit 1 set while a disk is in the selected drive
 *	0x20c	write: drive select in bits 0-3, data rate in bits 6-7
 *		(0x40 selects the 2HD rate, 0x00 the 2DD one)
 *
 * A sector is one DMA transfer of 1024 bytes.  The controller raises DRQ
 * once per byte, the transfer's terminal count is the end of the sector, and
 * the controller clears its busy bit - or sets one of its error bits - when
 * it is done.  The bounce buffer is below 16 MiB because that is all the
 * controller's address register reaches; the pages are ordinary memory, so
 * nothing here flushes a cache, which is only sound on a machine that has no
 * DMA-incoherent cache to speak of.
 *
 * Register numbers come from the cscp-linux fmr70 machine
 * (src/vm/fmr50/floppy.cpp, src/vm/mb8877.cpp) and have not been checked
 * against FMR hardware documentation.
 */

#include <linux/blkdev.h>
#include <linux/completion.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/module.h>

#include <asm/fmr.h>

#define FMRFD_CMD		0x200
#define FMRFD_TRACK		0x202
#define FMRFD_SECTOR		0x204
#define FMRFD_DATA		0x206
#define FMRFD_CONTROL		0x208
#define FMRFD_SELECT		0x20c

/* Status register, WD1793 layout. */
#define FMRFD_ST_BUSY		0x01
#define FMRFD_ST_DRQ		0x02	/* type 2/3: data request */
#define FMRFD_ST_LOST		0x04	/* type 2/3: lost data */
#define FMRFD_ST_CRC		0x08
#define FMRFD_ST_RNF		0x10	/* type 2/3: record not found */
#define FMRFD_ST_SEEK_ERROR	0x10	/* type 1 */
#define FMRFD_ST_WRITE_FAULT	0x20
#define FMRFD_ST_WRITE_PROTECT	0x40
#define FMRFD_ST_NOT_READY	0x80

/* Commands. */
#define FMRFD_CMD_SEEK		0x10
#define FMRFD_CMD_READ		0x80
#define FMRFD_CMD_WRITE		0xa0

/* Drive control register. */
#define FMRFD_CTL_IRQ		0x01
#define FMRFD_CTL_MFM		0x02
#define FMRFD_CTL_SIDE		0x04
#define FMRFD_CTL_MOTOR		0x10

/* Drive select register. */
#define FMRFD_SEL_DRIVE0	0x01
#define FMRFD_SEL_2HD		0x40

#define FMRFD_TRACKS		77
#define FMRFD_HEADS		2
#define FMRFD_SECTORS		8
#define FMRFD_BLOCK_SIZE	1024
#define FMRFD_BLOCKS		(FMRFD_TRACKS * FMRFD_HEADS * FMRFD_SECTORS)
#define FMRFD_DMA_CHANNEL	0
#define FMRFD_IRQ		6
#define FMR_DMA_STATUS		0x0b	/* offset from FMR_DMA_BASE */

/* A sector is about 16 ms and a seek up to 30 ms; be generous. */
#define FMRFD_TIMEOUT_MS	2000

/* How long one wait trusts the interrupt before it polls the status. */
#define FMRFD_IRQ_SLICE_MS	20

struct fmrfd {
	void *bounce;
	dma_addr_t bounce_phys;
	int cylinder;		/* where the head is, -1 when unknown */
	struct completion done;
	u8 irq_status;		/* the status the handler read, that is the ack */
	bool irq_seen;
};

static struct fmrfd fmrfd;

static DEFINE_MUTEX(fmrfd_mutex);

static inline u8 fmrfd_status(void)
{
	return inb(FMRFD_CMD);
}

static irqreturn_t fmrfd_irq(int irq, void *dev)
{
	struct fmrfd *fd = dev;

	/*
	 * The read is the acknowledge: the controller holds its interrupt
	 * request until somebody takes the status register while it is not
	 * busy.  Keeping the value means the waiter does not have to read it
	 * a second time, which would be an acknowledge of nothing.
	 */
	fd->irq_status = fmrfd_status();
	complete(&fd->done);

	if (!fd->irq_seen) {
		fd->irq_seen = true;
		pr_info("fmrfd: interrupt on IRQ %d\n", irq);
	}

	return IRQ_HANDLED;
}

/*
 * Wait until the controller drops busy.  Returns the status of the finished
 * command, or a negative errno.  Wall clock, not a poll count: a type 1
 * command takes the drive's step time per cylinder.
 *
 * The interrupt is the fast path, but the poll is not redundant: the line
 * only reaches the PIC while the drive control register lets it through,
 * and the emulated 8259 latches whatever it saw, so a wait that trusted the
 * interrupt alone could sit on a request that had been raised while the
 * line was masked.  A status read cannot lose anything - it is the same
 * acknowledge the handler does.
 */
static int fmrfd_wait_idle(struct fmrfd *fd)
{
	unsigned long deadline = jiffies + msecs_to_jiffies(FMRFD_TIMEOUT_MS);

	for (;;) {
		u8 status;

		if (wait_for_completion_timeout(&fd->done,
						msecs_to_jiffies(FMRFD_IRQ_SLICE_MS)))
			return fd->irq_status;

		status = fmrfd_status();
		if (!(status & FMRFD_ST_BUSY))
			return status;
		if (time_after_eq(jiffies, deadline))
			return -ETIMEDOUT;
	}
}

static void fmrfd_select(void)
{
	/* Drive 0 at the 2HD data rate. */
	outb(FMRFD_SEL_DRIVE0 | FMRFD_SEL_2HD, FMRFD_SELECT);
}

static void fmrfd_head(int side)
{
	outb(FMRFD_CTL_IRQ | FMRFD_CTL_MFM | (side ? FMRFD_CTL_SIDE : 0) |
	     FMRFD_CTL_MOTOR, FMRFD_CONTROL);
}

static bool fmrfd_disk_present(void)
{
	/* Bit 1 answers for the drive the select register points at. */
	return inb(FMRFD_CONTROL) & 0x02;
}

static int fmrfd_seek(struct fmrfd *fd, unsigned int track)
{
	int status;

	if (fd->cylinder == track)
		return 0;

	/*
	 * SEEK takes its destination from the data register, and the track
	 * register is the controller's own idea of where the head is: it
	 * steps and then writes the track register from that.  A sector
	 * search compares the cylinder in the sector header against the
	 * track register, so it has to be the controller's, not ours.
	 */
	reinit_completion(&fd->done);
	outb(track, FMRFD_DATA);
	outb(FMRFD_CMD_SEEK, FMRFD_CMD);

	status = fmrfd_wait_idle(fd);
	if (status < 0) {
		fd->cylinder = -1;
		return status;
	}
	if (status & FMRFD_ST_SEEK_ERROR) {
		fd->cylinder = -1;
		return -EIO;
	}

	if (inb(FMRFD_TRACK) != track) {
		fd->cylinder = -1;
		return -EIO;
	}

	fd->cylinder = track;

	return 0;
}

/*
 * Move one 1024 byte block between @buf and the disk.  The caller holds
 * fmrfd_mutex and has selected the drive.
 */
static int fmrfd_block(struct fmrfd *fd, unsigned int block, bool write)
{
	unsigned int track = block / (FMRFD_HEADS * FMRFD_SECTORS);
	unsigned int head = (block / FMRFD_SECTORS) % FMRFD_HEADS;
	unsigned int sector = block % FMRFD_SECTORS + 1;
	unsigned int terminal;
	int status, err;

	if (block >= FMRFD_BLOCKS)
		return -EIO;

	err = fmrfd_seek(fd, track);
	if (err)
		return err;

	fmrfd_head(head);

	/*
	 * Program the channel before the command.  The controller presents
	 * DRQ as soon as it has found the sector header, and a request that
	 * arrives while the channel is still masked is latched and serviced
	 * when it is unmasked, but one that arrives with no transfer set up
	 * at all would be lost.
	 */
	err = fmr_dma_start(FMRFD_DMA_CHANNEL, fd->bounce_phys,
			    FMRFD_BLOCK_SIZE, !write);
	if (err)
		return err;

	reinit_completion(&fd->done);
	outb(sector, FMRFD_SECTOR);
	outb(write ? FMRFD_CMD_WRITE : FMRFD_CMD_READ, FMRFD_CMD);

	/* The controller clears busy once the sector is over, either way. */
	status = fmrfd_wait_idle(fd);

	/*
	 * The terminal count is what says every byte made it: it counts the
	 * bytes the controller moved, so a byte the controller had to give up
	 * on leaves the count short.  The controller's own lost-data flag is
	 * not usable for this - it is armed by a byte-time timer, and a
	 * transfer that is serviced inside that window still ends up flagged -
	 * so it is only reported.
	 */
	terminal = inb(FMR_DMA_BASE + FMR_DMA_STATUS) & 0x01;
	fmr_dma_stop(FMRFD_DMA_CHANNEL);

	if (status < 0) {
		pr_err("fmrfd: block %u timed out\n", block);
		return status;
	}

	if (status & FMRFD_ST_LOST)
		pr_debug("fmrfd: block %u reported lost data, terminal count %u\n",
			 block, terminal);

	if (!terminal) {
		pr_err("fmrfd: block %u (track %u head %u sector %u) moved short, status %02x\n",
		       block, track, head, sector, status);
		return -EIO;
	}

	if (status & (FMRFD_ST_RNF | FMRFD_ST_CRC |
		      FMRFD_ST_WRITE_FAULT | FMRFD_ST_NOT_READY)) {
		pr_err("fmrfd: block %u (track %u head %u sector %u) status %02x\n",
		       block, track, head, sector, status);
		return -EIO;
	}

	pr_debug("fmrfd: block %u (track %u head %u sector %u) ok, status %02x\n",
		 block, track, head, sector, status);

	return 0;
}

static void fmrfd_submit_bio(struct bio *bio)
{
	struct fmrfd *fd = bio->bi_bdev->bd_disk->private_data;
	bool write = bio_op(bio) == REQ_OP_WRITE;
	unsigned long long pos = bio->bi_iter.bi_sector * 512ULL;
	blk_status_t err = BLK_STS_OK;
	struct bvec_iter iter;
	struct bio_vec bv;

	if (bio_op(bio) != REQ_OP_READ && !write)
		err = BLK_STS_NOTSUPP;

	mutex_lock(&fmrfd_mutex);
	if (err == BLK_STS_OK && !fmrfd_disk_present())
		err = BLK_STS_MEDIUM;

	if (err == BLK_STS_OK) {
		fmrfd_select();
		bio_for_each_segment(bv, bio, iter) {
			char *page = kmap_local_page(bv.bv_page);
			unsigned int off = 0;

			while (off < bv.bv_len) {
				unsigned int block = pos / FMRFD_BLOCK_SIZE;
				unsigned int in_block = pos % FMRFD_BLOCK_SIZE;
				unsigned int chunk = min_t(unsigned int,
							   FMRFD_BLOCK_SIZE - in_block,
							   bv.bv_len - off);
				unsigned int in_page = bv.bv_offset + off;

				/*
				 * A partial block has to be read before it can
				 * be patched, and a read always lands in the
				 * bounce buffer first.
				 */
				if (write && (in_block || chunk != FMRFD_BLOCK_SIZE)) {
					if (fmrfd_block(fd, block, false)) {
						err = BLK_STS_IOERR;
						break;
					}
				}
				if (write)
					memcpy(fd->bounce + in_block,
					       page + in_page, chunk);

				if (fmrfd_block(fd, block, write)) {
					err = BLK_STS_IOERR;
					break;
				}

				if (!write)
					memcpy(page + in_page,
					       fd->bounce + in_block, chunk);

				pos += chunk;
				off += chunk;
			}

			kunmap_local(page);
			if (err != BLK_STS_OK)
				break;
		}
	}

	mutex_unlock(&fmrfd_mutex);

	bio->bi_status = err;
	bio_endio(bio);
}

static const struct block_device_operations fmrfd_fops = {
	.owner		= THIS_MODULE,
	.submit_bio	= fmrfd_submit_bio,
};

static int __init fmrfd_init(void)
{
	struct queue_limits lim = { };
	struct fmrfd *fd = &fmrfd;
	struct gendisk *disk;
	size_t size = FMRFD_BLOCK_SIZE;
	int err;

	if (!request_region(FMRFD_CMD, 4, "fmrfd")) {
		pr_err("fmrfd: ports 0x%x-0x%x are busy\n",
		       FMRFD_CMD, FMRFD_CMD + 3);
		return -EBUSY;
	}
	if (!request_region(FMRFD_CONTROL, 1, "fmrfd") ||
	    !request_region(FMRFD_SELECT, 1, "fmrfd")) {
		pr_err("fmrfd: control ports are busy\n");
		err = -EBUSY;
		goto err_region;
	}

	fd->cylinder = -1;
	init_completion(&fd->done);
	fd->bounce = fmr_dma_alloc(&size, &fd->bounce_phys);
	if (!fd->bounce || size < FMRFD_BLOCK_SIZE) {
		pr_err("fmrfd: no DMA buffer below 16 MiB\n");
		err = -ENOMEM;
		goto err_region;
	}

	err = request_irq(FMRFD_IRQ, fmrfd_irq, IRQF_SHARED, "fmrfd", fd);
	if (err) {
		pr_err("fmrfd: IRQ %d is busy\n", FMRFD_IRQ);
		goto err_buf;
	}

	lim.logical_block_size = FMRFD_BLOCK_SIZE;
	lim.physical_block_size = FMRFD_BLOCK_SIZE;
	lim.io_min = FMRFD_BLOCK_SIZE;
	lim.io_opt = FMRFD_BLOCK_SIZE;

	disk = blk_alloc_disk(&lim, NUMA_NO_NODE);
	if (IS_ERR(disk)) {
		err = PTR_ERR(disk);
		goto err_irq;
	}

	/*
	 * Leave major and minors at zero: the disk then takes an extended
	 * dev_t from add_disk(), and asking for minors without a major is
	 * an error there.
	 */
	disk->fops = &fmrfd_fops;
	disk->private_data = fd;
	strscpy(disk->disk_name, "fd0", DISK_NAME_LEN);
	set_capacity(disk, FMRFD_BLOCKS * (FMRFD_BLOCK_SIZE / 512));

	fmrfd_select();
	fmrfd_head(0);

	err = add_disk(disk);
	if (err)
		goto err_disk;

	pr_info("fmrfd: %d tracks, %d heads, %d sectors of %d bytes%s\n",
		FMRFD_TRACKS, FMRFD_HEADS, FMRFD_SECTORS, FMRFD_BLOCK_SIZE,
		fmrfd_disk_present() ? "" : ", no disk");

	return 0;

err_disk:
	put_disk(disk);
err_irq:
	free_irq(FMRFD_IRQ, fd);
err_buf:
	fmr_dma_free(fd->bounce, size);
err_region:
	release_region(FMRFD_SELECT, 1);
	release_region(FMRFD_CONTROL, 1);
	release_region(FMRFD_CMD, 4);
	return err;
}

module_init(fmrfd_init);

MODULE_DESCRIPTION("Fujitsu FMR floppy disk");
MODULE_LICENSE("GPL");
