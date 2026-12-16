// SPDX-License-Identifier: GPL-2.0
/*
 * RL11/RLV12 Q-bus cartridge disk controller.
 *
 * An RL02 cartridge holds 10MB in 512 cylinders of two surfaces with 40
 * 256-byte sectors each.  The controller has no scatter/gather: it moves
 * one contiguous run of 16-bit words from a Q-bus address, which has to
 * be mapped through the adapter's map registers first, and it will not
 * cross a track boundary.  The driver therefore keeps a single mapped
 * bounce buffer that holds one track, and pushes the pieces of a request
 * through it.
 *
 * The head position matters: a seek is relative to where the heads are,
 * so the driver remembers the cylinder it last positioned the drive on
 * and seeks before every transfer that needs a different one.
 */

#include <linux/blk-mq.h>
#include <linux/blkdev.h>
#include <linux/completion.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/spinlock.h>

#include <asm/bus/qbus.h>

/* Register numbers; the Q-bus puts the 16-bit registers two bytes apart */
#define RL_CSR		0
#define RL_BA		1
#define RL_DA		2
#define RL_MP		3
#define RL_BAE		4

/* RLCS */
#define RL_CSR_DRDY	0x0001		/* drive ready */
#define RL_CSR_FUNC	0x000e		/* function, bits 1..3 */
#define RL_CSR_IE	0x0040		/* interrupt enable */
#define RL_CSR_DONE	0x0080		/* command done */
#define RL_CSR_DRIVE	0x0300		/* drive select, bits 8..9 */
#define RL_CSR_ERR	0x8000		/* error summary */

#define RL_FUNC_GSTAT	2		/* get status */
#define RL_FUNC_SEEK	3		/* seek */
#define RL_FUNC_WRITE	5
#define RL_FUNC_READ	6

/* RLDA */
#define RL_DA_SECTOR	0x003f
#define RL_DA_SURFACE	0x0040
#define RL_DA_CYLINDER	0xff80
#define RL_DA_GETSTATUS	0x0002		/* get status command */
#define RL_DA_SEEK_OUT	0x0004		/* seek towards higher cylinders */

/* Drive status word, as returned by get status in RLMP */
#define RL_ST_RL02	0x0080

/* The geometry of an RL01 and an RL02 cartridge */
#define RL_SECTOR_SIZE		256
#define RL_SECTORS_PER_TRACK	40
#define RL_SURFACES		2
#define RL01_CYLINDERS		256
#define RL02_CYLINDERS		512

#define RL_TRACK_BYTES		(RL_SECTORS_PER_TRACK * RL_SECTOR_SIZE)
#define RL_BLOCKS_PER_TRACK	(RL_TRACK_BYTES / 512)

/* The controller counts words, in two's complement */
#define RL_MAX_WORDS		(RL_TRACK_BYTES / 2)

#define RL_CSR_ADDR		0774400		/* offset 0x1900 in the I/O page */
#define RL_VECTOR		0000160

struct rl11_disk {
	struct device		*parent;
	void __iomem		*regs;
	unsigned int		vector;
	int			irq;

	struct completion	done;
	struct mutex		lock;		/* one command at a time */
	unsigned short		csr;		/* status of the last command */
	unsigned int		cylinder;	/* where the heads are */
	unsigned int		cylinders;

	void			*bounce;
	struct vax_dmamap	*bounce_map;

	struct blk_mq_tag_set	tag_set;
	struct gendisk		*gendisk;
};

static inline unsigned short rl11_in(struct rl11_disk *disk, unsigned int reg)
{
	return *(volatile unsigned short *)(disk->regs + (reg << 1));
}

static inline void rl11_out(struct rl11_disk *disk, unsigned int reg,
			    unsigned short value)
{
	*(volatile unsigned short *)(disk->regs + (reg << 1)) = value;
}

/*
 * The interrupt handler has nothing to do but remember the status word
 * and wake the command that is waiting for it.
 */
static irqreturn_t rl11_interrupt(int irq, void *dev_id)
{
	struct rl11_disk *disk = dev_id;

	disk->csr = rl11_in(disk, RL_CSR);
	complete(&disk->done);

	return IRQ_HANDLED;
}

/*
 * Issue a command that transfers no data.  Reading the status word and
 * then writing DONE back is how the interrupt is cleared; writing DONE
 * without a function does not start another command.
 */
static int rl11_command(struct rl11_disk *disk, unsigned int function,
			unsigned short da)
{
	unsigned long timeout;

	reinit_completion(&disk->done);

	rl11_out(disk, RL_DA, da);
	rl11_out(disk, RL_CSR, RL_CSR_IE | (function << 1));

	timeout = wait_for_completion_timeout(&disk->done, HZ);
	disk->csr = rl11_in(disk, RL_CSR);
	rl11_out(disk, RL_CSR, RL_CSR_DONE);

	if (timeout == 0) {
		dev_err(disk->parent, "timeout waiting for function %u\n",
			function);
		return -ETIMEDOUT;
	}

	return (disk->csr & RL_CSR_ERR) ? -EIO : 0;
}

/*
 * Move the heads to a cylinder.  The RL11 only seeks relative to the
 * current position, so the driver has to remember where that is.
 */
static int rl11_seek(struct rl11_disk *disk, unsigned int cylinder)
{
	unsigned int distance;
	unsigned short da;
	int ret;

	if (cylinder == disk->cylinder)
		return 0;

	/* The seek offset lives in the cylinder field of RLDA */
	if (cylinder > disk->cylinder) {
		distance = cylinder - disk->cylinder;
		da = RL_DA_SEEK_OUT | ((distance & 0777) << 7);
	} else {
		distance = disk->cylinder - cylinder;
		da = (distance & 0777) << 7;
	}

	ret = rl11_command(disk, RL_FUNC_SEEK, da);
	if (ret == 0)
		disk->cylinder = cylinder;

	return ret;
}

/*
 * Transfer a number of 512-byte blocks between the bounce buffer and the
 * disk.  The caller makes sure the run stays inside one track.
 */
static int rl11_transfer(struct rl11_disk *disk, unsigned long block,
			 unsigned int blocks, bool write)
{
	unsigned long sector = block * (512 / RL_SECTOR_SIZE);
	unsigned int track = sector / RL_SECTORS_PER_TRACK;
	unsigned int cylinder = track / RL_SURFACES;
	unsigned int surface = track % RL_SURFACES;
	unsigned int first_sector = sector % RL_SECTORS_PER_TRACK;
	unsigned short da;
	unsigned long timeout;
	unsigned int words = (blocks * 512) / 2;
	int ret;

	if (cylinder >= disk->cylinders) {
		dev_err(disk->parent, "block %lu past the end of the disk\n",
			block);
		return -EIO;
	}

	ret = rl11_seek(disk, cylinder);
	if (ret)
		return ret;

	da = (cylinder << 7) | (surface << 6) | first_sector;

	reinit_completion(&disk->done);

	rl11_out(disk, RL_DA, da);
	rl11_out(disk, RL_BAE, 0);
	rl11_out(disk, RL_BA, disk->bounce_map->busaddr);
	rl11_out(disk, RL_MP, (-words) & 0xffff);
	rl11_out(disk, RL_CSR, RL_CSR_IE |
		 ((write ? RL_FUNC_WRITE : RL_FUNC_READ) << 1));

	timeout = wait_for_completion_timeout(&disk->done, HZ);
	disk->csr = rl11_in(disk, RL_CSR);
	rl11_out(disk, RL_CSR, RL_CSR_DONE);

	if (timeout == 0) {
		dev_err(disk->parent, "timeout on block %lu\n", block);
		return -ETIMEDOUT;
	}

	if (disk->csr & RL_CSR_ERR) {
		dev_err(disk->parent, "error %04x on block %lu\n",
			disk->csr, block);
		return -EIO;
	}

	/* The heads end up on the track that was just transferred */
	disk->cylinder = cylinder;

	return 0;
}

static blk_status_t rl11_queue_rq(struct blk_mq_hw_ctx *hctx,
				  const struct blk_mq_queue_data *bd)
{
	struct request *rq = bd->rq;
	struct rl11_disk *disk = rq->q->queuedata;
	bool write = (req_op(rq) == REQ_OP_WRITE);
	unsigned long block = blk_rq_pos(rq);
	struct req_iterator iter;
	struct bio_vec bvec;
	int err = 0;

	if (req_op(rq) != REQ_OP_READ && req_op(rq) != REQ_OP_WRITE)
		return BLK_STS_IOERR;

	blk_mq_start_request(rq);

	mutex_lock(&disk->lock);

	rq_for_each_segment(bvec, rq, iter) {
		void *vaddr = kmap_local_page(bvec.bv_page) + bvec.bv_offset;
		unsigned int blocks = bvec.bv_len / 512;
		unsigned int done = 0;

		while (done < blocks && err == 0) {
			unsigned int in_track = block % RL_BLOCKS_PER_TRACK;
			unsigned int chunk = min(blocks - done,
					RL_BLOCKS_PER_TRACK - in_track);

			if (write)
				memcpy(disk->bounce, vaddr + done * 512,
				       chunk * 512);

			err = rl11_transfer(disk, block, chunk, write);

			if (err == 0 && !write)
				memcpy(vaddr + done * 512, disk->bounce,
				       chunk * 512);

			block += chunk;
			done += chunk;
		}

		kunmap_local(vaddr);

		if (err)
			break;
	}

	mutex_unlock(&disk->lock);

	blk_mq_end_request(rq, err ? BLK_STS_IOERR : BLK_STS_OK);

	return BLK_STS_OK;
}

static const struct blk_mq_ops rl11_mq_ops = {
	.queue_rq	= rl11_queue_rq,
};

static const struct block_device_operations rl11_fops = {
	.owner		= THIS_MODULE,
};

/*
 * Ask the drive what it is.  The status word tells an RL01 from an RL02,
 * which is the only way to know how big the cartridge is.
 */
static int rl11_probe_media(struct rl11_disk *disk)
{
	unsigned short status;
	int ret;

	ret = rl11_command(disk, RL_FUNC_GSTAT, RL_DA_GETSTATUS);
	if (ret)
		return ret;

	status = rl11_in(disk, RL_MP);

	if (status & RL_ST_RL02) {
		disk->cylinders = RL02_CYLINDERS;
		pr_info("rl11: RL02 cartridge, %u cylinders\n",
			disk->cylinders);
	} else {
		disk->cylinders = RL01_CYLINDERS;
		pr_info("rl11: RL01 cartridge, %u cylinders\n",
			disk->cylinders);
	}

	return 0;
}

static int rl11_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	struct rl11_disk *disk;
	struct queue_limits lim;
	int ret;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != RL_CSR_ADDR)
		return 1;

	disk = kzalloc(sizeof(*disk), GFP_KERNEL);
	if (disk == NULL)
		return -ENOMEM;

	disk->parent = &qbus_dev->dev;
	disk->vector = qbus_dev->vector;
	init_completion(&disk->done);
	mutex_init(&disk->lock);

	disk->regs = qbus_ioremap(parent, qbus_dev->csr, 16);
	if (disk->regs == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	disk->bounce = kmalloc(RL_TRACK_BYTES, GFP_KERNEL);
	if (disk->bounce == NULL) {
		ret = -ENOMEM;
		goto out_unmap;
	}

	disk->bounce_map = qbus_alloc_mapregs(parent, disk->bounce,
					      RL_TRACK_BYTES);
	if (disk->bounce_map == NULL) {
		ret = -ENOMEM;
		goto out_free_bounce;
	}

	disk->irq = qbus_vector_to_irq(parent, disk->vector);
	ret = qbus_request_irq(parent, disk->vector, rl11_interrupt, 0,
			       "rl11", disk);
	if (ret) {
		dev_err(disk->parent, "cannot get irq %d\n", disk->irq);
		goto out_unmap_buffer;
	}

	/* The cartridge may not be there yet, so take a guess if it is not */
	if (rl11_probe_media(disk))
		disk->cylinders = RL02_CYLINDERS;

	memset(&disk->tag_set, 0, sizeof(disk->tag_set));
	disk->tag_set.ops = &rl11_mq_ops;
	disk->tag_set.nr_hw_queues = 1;
	disk->tag_set.queue_depth = 1;
	disk->tag_set.numa_node = NUMA_NO_NODE;
	disk->tag_set.flags = BLK_MQ_F_SHOULD_MERGE | BLK_MQ_F_BLOCKING;
	disk->tag_set.driver_data = disk;

	ret = blk_mq_alloc_tag_set(&disk->tag_set);
	if (ret)
		goto out_free_irq;

	memset(&lim, 0, sizeof(lim));
	lim.logical_block_size = 512;
	lim.physical_block_size = 512;
	lim.max_hw_sectors = RL_TRACK_BYTES / 512;

	disk->gendisk = blk_mq_alloc_disk(&disk->tag_set, &lim, disk);
	if (IS_ERR(disk->gendisk)) {
		ret = PTR_ERR(disk->gendisk);
		goto out_free_tag_set;
	}

	/* Let the kernel pick a device number; devtmpfs will name the node */
	disk->gendisk->fops = &rl11_fops;
	strscpy(disk->gendisk->disk_name, "rl0", DISK_NAME_LEN);
	set_capacity(disk->gendisk,
		     (sector_t)disk->cylinders * RL_SURFACES *
			RL_SECTORS_PER_TRACK * RL_SECTOR_SIZE / 512);

	pr_info("rl11: %s at 0%o, vector 0%o, irq %d, %u blocks\n",
		disk->gendisk->disk_name, QBUS_OCTAL_CSR(qbus_dev->csr),
		disk->vector, disk->irq,
		(unsigned int)get_capacity(disk->gendisk));

	ret = add_disk(disk->gendisk);
	if (ret)
		goto out_put_disk;

	return 0;

out_put_disk:
	put_disk(disk->gendisk);
out_free_tag_set:
	blk_mq_free_tag_set(&disk->tag_set);
out_free_irq:
	free_irq(disk->irq, disk);
out_unmap_buffer:
	qbus_unmap(parent, disk->bounce_map);
out_free_bounce:
	kfree(disk->bounce);
out_unmap:
	qbus_iounmap(disk->regs);
out_free:
	kfree(disk);
	return ret;
}

static struct qbus_driver rl11_driver = {
	.probe	= rl11_probe,
	.drv	= {
		.name	= "rl11",
	},
};

static int __init rl11_init(void)
{
	return qbus_register_driver(&rl11_driver);
}

module_init(rl11_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RL11/RLV12 Q-bus cartridge disk controller");
