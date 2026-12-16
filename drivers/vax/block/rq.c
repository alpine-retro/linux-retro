// SPDX-License-Identifier: GPL-2.0
/*
 * RQDX3 MSCP disk controller.
 *
 * The RQDX3 is a Q-bus controller that speaks MSCP: the host and the
 * controller exchange packets through a pair of rings that live in a
 * "communication region" in host memory.  The region and every buffer
 * the controller touches are addressed with Q-bus addresses, so the
 * driver maps its buffers through the map registers of the bus adapter.
 *
 * The controller is brought up in four steps.  Each of them is a word
 * written to SA whose answer is read back from the same register, and
 * the last one is the "go" that puts the controller on line.  After
 * that a command is a descriptor in the command ring plus a read of the
 * IP register to make the controller look, and the answer arrives in
 * the response ring with an interrupt.
 *
 * The driver keeps one command and one response packet and one data
 * buffer, and serves all units one command at a time.  That is slower
 * than the controller can go, but it keeps the bookkeeping honest.
 */

#include <linux/blk-mq.h>
#include <linux/blkdev.h>
#include <linux/completion.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/slab.h>

#include <asm/bus/qbus.h>

#define RQ_CSR_ADDR	0772150		/* the two registers are at 0o772150 */

/* Register numbers; the Q-bus puts the 16-bit registers two bytes apart */
#define RQ_REG_IP	0		/* interrupt poll */
#define RQ_REG_SA	1		/* status and address */

/* SA, controller to host: what stage of the initialization we are in */
#define SA_ERR		0x8000		/* controller error */
#define SA_S4		0x4000
#define SA_S3		0x2000
#define SA_S2		0x1000
#define SA_S1		0x0800
#define SA_STAGE	0x7800		/* the stage bits */

/* SA, host to controller, step 1: the host tells the controller what it wants */
#define SA_S1H_VALID	0x8000		/* the other bits mean something */
#define SA_S1H_CQ_SHIFT	11		/* command ring length, as a power of two */
#define SA_S1H_RQ_SHIFT	8		/* response ring length, likewise */
#define SA_S1H_IE	0x0080		/* interrupt enable */
#define SA_S1H_VEC	0x007f		/* interrupt vector, in words */

/* SA, host to controller, step 2: the low half of the communication region */
#define SA_S2H_ADDR	0xfffe

/* SA, host to controller, step 3: the high half of the communication region */
#define SA_S3H_ADDR	0x7fff

/* SA, host to controller, step 4: go */
#define SA_S4H_GO	0x0001

/* Ring descriptor */
#define UQ_DESC_OWN	0x80000000	/* the controller owns the entry */
#define UQ_DESC_F	0x40000000	/* set by whoever just used the entry */
#define UQ_ADDR		0x003ffffe	/* the buffer, word aligned */

/*
 * A packet is the four byte UQSSP header followed by the MSCP message.
 * The header sits at the message address minus four, which is why the
 * ring descriptors point at the message and not at the packet.  Words
 * are numbered the way the MSCP specification does it, that is the two
 * header words come first and the message starts at word two.
 */
#define RQ_PACKET_WORDS	32		/* the controller moves 64 bytes */

/* How long a command packet is, header included */
#define RQ_CMD_LEN	(4 + 16)	/* a header and two words of parameters */
#define RQ_RW_LEN	(4 + 32)	/* ... and the ten of a data transfer */

#define P_LNT		0		/* length of the whole packet, in bytes */
#define P_HCTC		1		/* credits, packet type, connection id */
#define P_UNIT		4		/* unit number */
#define P_OPCODE	6

/* Data transfer parameters */
#define P_RW_BCL	8		/* byte count */
#define P_RW_BCH	9
#define P_RW_BAL	10		/* buffer address */
#define P_RW_BAH	11
#define P_RW_LBNL	16		/* logical block number */
#define P_RW_LBNH	17

/* Response parameters */
#define P_RSP_OPCODE	6		/* the opcode and its flags */
#define P_RSP_STATUS	7		/* what happened */

/* The unit status answer: four words of unit name, four of media, and
 * the class and model of the drive in the last one */
#define P_UN_UID		12
#define P_UN_UID_D		15

/* Disk specific parameters */
#define P_ONL_SIZE_L	20		/* how many blocks the unit has */
#define P_ONL_SIZE_H	21

/* The packet type and connection id the controller expects from a host */
#define UQ_TYPE_SEQUENTIAL	(0 << 4)
#define UQ_CID_MSCP		(0 << 8)

/* MSCP operation codes */
#define OP_ABORT	1
#define OP_GETCMD	2
#define OP_GETUNIT	3
#define OP_SETCTL	4
#define OP_AVAILABLE	8
#define OP_ONLINE	9
#define OP_SETUNIT	10
#define OP_READ		33
#define OP_WRITE	34
#define OP_END		0x80		/* the controller has finished the command */

/* MSCP status codes; the low five bits of the status word */
#define ST_SUCCESS	0
#define ST_CMDERROR	1
#define ST_ABORTED	2
#define ST_OFFLINE	3
#define ST_AVAILABLE	4
#define ST_FORMAT	5
#define ST_WRITEPROT	6
#define ST_COMPARE	7
#define ST_DATAERROR	8
#define ST_HOSTERROR	9
#define ST_CTRLERROR	10
#define ST_DRIVEERROR	11
#define ST_STATUS	0x1f

/* Status subcodes */
#define SB_OFFLINE_NOVOLUME	(1 << 5)
#define SB_SUCCESS_ONLINE	(8 << 5)

#define RQ_NUM_UNITS	4

/* The largest transfer the controller accepts, and the buffer we use */
#define RQ_BOUNCE_BYTES		65536

#define RQ_RING_ENTRIES		4
#define RQ_RING_BYTES		(RQ_RING_ENTRIES * sizeof(u32))

struct rq_ctlr;

struct rq_disk {
	struct rq_ctlr		*ctlr;
	unsigned int		unit;
	unsigned int		blocks;
	struct blk_mq_tag_set	tag_set;
	struct gendisk		*gendisk;
};

struct rq_ctlr {
	struct device		*parent;
	unsigned int		csr;
	void __iomem		*regs;
	unsigned int		vector;
	int			irq;

	struct mutex		lock;		/* one command at a time */
	struct completion	done;

	/*
	 * The communication region: four words of interrupt flags in
	 * front of the response ring, and the command ring after it.
	 * The controller knows the address of the response ring only.
	 */
	u16			*comm;
	struct vax_dmamap	*comm_map;
	unsigned int		comm_addr;
	u32			*response_ring;
	u32			*command_ring;

	u16			*packet;	/* the command we are sending */
	struct vax_dmamap	*packet_map;
	unsigned int		packet_addr;	/* address of the message */

	u16			*answer;	/* where the answer lands */
	struct vax_dmamap	*answer_map;
	unsigned int		answer_addr;

	void			*bounce;
	struct vax_dmamap	*bounce_map;

	unsigned int		next_response;
	unsigned int		next_command;
};

static inline unsigned short rq_in(struct rq_ctlr *ctlr, unsigned int reg)
{
	return *(volatile unsigned short *)(ctlr->regs + (reg << 1));
}

static inline void rq_out(struct rq_ctlr *ctlr, unsigned int reg,
			  unsigned short value)
{
	*(volatile unsigned short *)(ctlr->regs + (reg << 1)) = value;
}

/*
 * The controller answers a step of the initialization by changing the
 * stage bits of SA, and it takes a little while to get there.  There is
 * nothing to wait for, so spin.
 */
static int rq_wait_stage(struct rq_ctlr *ctlr, unsigned int stage)
{
	unsigned long timeout = jiffies + HZ / 10;
	unsigned short sa;

	do {
		sa = rq_in(ctlr, RQ_REG_SA);

		if (sa & SA_ERR) {
			dev_err(ctlr->parent, "controller error, SA %04x\n",
				sa);
			return -EIO;
		}

		if ((sa & SA_STAGE) == stage)
			return 0;
	} while (time_before(jiffies, timeout));

	dev_err(ctlr->parent, "timeout waiting for stage %04x, SA %04x\n",
		stage, sa);

	return -ETIMEDOUT;
}

/*
 * The four initialization steps.  Step one tells the controller where
 * the interrupt vector is and how long the rings are, steps two and
 * three give it the address of the communication region, and step four
 * puts it on line.
 */
static int rq_init_controller(struct rq_ctlr *ctlr)
{
	unsigned short step1;
	int ret;

	/* A write to IP resets the controller and starts step one */
	rq_out(ctlr, RQ_REG_IP, 0);

	ret = rq_wait_stage(ctlr, SA_S1);
	if (ret)
		return ret;

	step1 = SA_S1H_VALID |
		(2 << SA_S1H_CQ_SHIFT) | (2 << SA_S1H_RQ_SHIFT) |
		SA_S1H_IE | ((ctlr->vector >> 2) & SA_S1H_VEC);

	rq_out(ctlr, RQ_REG_SA, step1);

	ret = rq_wait_stage(ctlr, SA_S2);
	if (ret)
		return ret;

	rq_out(ctlr, RQ_REG_SA, ctlr->comm_addr & SA_S2H_ADDR);

	ret = rq_wait_stage(ctlr, SA_S3);
	if (ret)
		return ret;

	/*
	 * The high half goes in without the purge and poll bit, so the
	 * controller builds the rings and answers with step four at once.
	 * It also clears the whole communication region, which is why the
	 * ring descriptors are only posted afterwards.
	 */
	rq_out(ctlr, RQ_REG_SA, (ctlr->comm_addr >> 16) & SA_S3H_ADDR);

	ret = rq_wait_stage(ctlr, SA_S4);
	if (ret)
		return ret;

	rq_out(ctlr, RQ_REG_SA, SA_S4H_GO);

	ret = rq_wait_stage(ctlr, 0);
	if (ret)
		return ret;

	dev_info(ctlr->parent,
		 "controller on line at %06o, communication region %06x\n",
		 QBUS_OCTAL_CSR(ctlr->csr), ctlr->comm_addr);

	return 0;
}

/*
 * The interrupt means that the controller has put something in the
 * response ring.  Clear the flag it left there and let the command
 * that is waiting for it look at the ring.
 */
static irqreturn_t rq_interrupt(int irq, void *dev_id)
{
	struct rq_ctlr *ctlr = dev_id;

	ctlr->comm[3] = 0;		/* response interrupt flag */
	complete(&ctlr->done);

	return IRQ_HANDLED;
}

/*
 * Hand a packet to the controller and wait for the answer.  The packet
 * the caller passes in has the header words in place, and the answer
 * comes back in the same buffer.
 */
static int rq_command(struct rq_ctlr *ctlr, u16 *pkt, unsigned int length,
		      u16 *status)
{
	unsigned int answer_length;
	unsigned long timeout;

	memcpy(ctlr->packet, pkt, length);
	ctlr->packet[P_LNT] = length;
	ctlr->packet[P_HCTC] = UQ_TYPE_SEQUENTIAL | UQ_CID_MSCP;

	/*
	 * Put the packet in the command ring and tell the controller.
	 * Both rings move on to the next entry after every packet, so
	 * the driver has to keep step with the controller.
	 */
	WRITE_ONCE(ctlr->command_ring[ctlr->next_command],
		   UQ_DESC_OWN | (ctlr->packet_addr & UQ_ADDR));
	reinit_completion(&ctlr->done);
	rq_in(ctlr, RQ_REG_IP);

	timeout = wait_for_completion_timeout(&ctlr->done, 5 * HZ);
	if (timeout == 0) {
		dev_err(ctlr->parent, "timeout on opcode %u\n",
			pkt[P_OPCODE] & 0xff);
		return -ETIMEDOUT;
	}

	if (READ_ONCE(ctlr->response_ring[ctlr->next_response]) &
	    UQ_DESC_OWN) {
		dev_err(ctlr->parent, "interrupt without an answer\n");
		return -EIO;
	}

	answer_length = ctlr->answer[P_LNT] + 4;
	if (answer_length > RQ_PACKET_WORDS * 2)
		answer_length = RQ_PACKET_WORDS * 2;

	memcpy(pkt, ctlr->answer, answer_length);

	/* Give both buffers back so that the controller can use them again */
	WRITE_ONCE(ctlr->response_ring[ctlr->next_response],
		   UQ_DESC_OWN | UQ_DESC_F | (ctlr->answer_addr & UQ_ADDR));

	ctlr->next_response = (ctlr->next_response + 1) & (RQ_RING_ENTRIES - 1);
	ctlr->next_command = (ctlr->next_command + 1) & (RQ_RING_ENTRIES - 1);

	if (status)
		*status = pkt[P_RSP_STATUS];

	return 0;
}

static void rq_packet_init(struct rq_ctlr *ctlr, u16 *pkt, unsigned int unit,
			   unsigned int opcode, unsigned int length)
{
	memset(pkt, 0, RQ_PACKET_WORDS * 2);
	pkt[P_LNT] = length;
	pkt[P_UNIT] = unit;
	pkt[P_OPCODE] = opcode;
}

/*
 * Move blocks between the bounce buffer and the disk.  The controller
 * takes one contiguous run of at most 64KB, addressed by a Q-bus
 * address, so the buffer is one the map registers have made visible.
 */
static int rq_transfer(struct rq_disk *disk, unsigned long block,
		       unsigned int blocks, bool write)
{
	struct rq_ctlr *ctlr = disk->ctlr;
	unsigned int opcode = write ? OP_WRITE : OP_READ;
	unsigned int bytes = blocks * 512;
	unsigned int done;
	unsigned int address = ctlr->bounce_map->busaddr;
	u16 pkt[RQ_PACKET_WORDS];
	u16 status;
	int ret;

	rq_packet_init(ctlr, pkt, disk->unit, opcode, RQ_RW_LEN);
	pkt[P_RW_BCL] = bytes & 0xffff;
	pkt[P_RW_BCH] = bytes >> 16;
	pkt[P_RW_BAL] = address & 0xffff;
	pkt[P_RW_BAH] = address >> 16;
	pkt[P_RW_LBNL] = block & 0xffff;
	pkt[P_RW_LBNH] = block >> 16;

	ret = rq_command(ctlr, pkt, RQ_RW_LEN, &status);
	if (ret)
		return ret;

	if ((status & ST_STATUS) != ST_SUCCESS) {
		dev_err(ctlr->parent, "%s of block %lu failed, status %04x\n",
			write ? "write" : "read", block, status);
		return -EIO;
	}

	/*
	 * The answer says how many bytes the controller moved.  If that
	 * is not all of them the transfer went wrong somewhere.
	 */
	done = pkt[P_RW_BCL] | (pkt[P_RW_BCH] << 16);
	if (done != bytes) {
		dev_err(ctlr->parent, "short transfer of block %lu: %u of %u\n",
			block, done, bytes);
		return -EIO;
	}

	return 0;
}

static blk_status_t rq_queue_rq(struct blk_mq_hw_ctx *hctx,
			       const struct blk_mq_queue_data *bd)
{
	struct request *rq = bd->rq;
	struct rq_disk *disk = rq->q->queuedata;
	struct rq_ctlr *ctlr = disk->ctlr;
	bool write = (req_op(rq) == REQ_OP_WRITE);
	unsigned long block = blk_rq_pos(rq);
	struct req_iterator iter;
	struct bio_vec bvec;
	int err = 0;

	if (req_op(rq) != REQ_OP_READ && req_op(rq) != REQ_OP_WRITE)
		return BLK_STS_IOERR;

	blk_mq_start_request(rq);

	mutex_lock(&ctlr->lock);

	rq_for_each_segment(bvec, rq, iter) {
		void *vaddr = kmap_local_page(bvec.bv_page) + bvec.bv_offset;
		unsigned int done = 0;

		while (done < bvec.bv_len && err == 0) {
			unsigned int bytes = min(bvec.bv_len - done,
						 (unsigned int)RQ_BOUNCE_BYTES);
			unsigned int blocks = bytes / 512;

			if (blocks == 0) {
				err = -EIO;
				break;
			}

			if (write)
				memcpy(ctlr->bounce, vaddr + done, bytes);

			err = rq_transfer(disk, block, blocks, write);

			if (err == 0 && !write)
				memcpy(vaddr + done, ctlr->bounce, bytes);

			block += blocks;
			done += bytes;
		}

		kunmap_local(vaddr);

		if (err)
			break;
	}

	mutex_unlock(&ctlr->lock);

	blk_mq_end_request(rq, err ? BLK_STS_IOERR : BLK_STS_OK);

	return BLK_STS_OK;
}

static const struct blk_mq_ops rq_mq_ops = {
	.queue_rq	= rq_queue_rq,
};

static const struct block_device_operations rq_fops = {
	.owner		= THIS_MODULE,
};

/*
 * Get the description of a unit, mostly for the name of the drive and
 * to find out whether there is anything there at all.
 */
static int rq_get_unit_status(struct rq_ctlr *ctlr, unsigned int unit,
			      u16 *pkt, u16 *status)
{
	rq_packet_init(ctlr, pkt, unit, OP_GETUNIT, RQ_CMD_LEN);

	return rq_command(ctlr, pkt, RQ_CMD_LEN, status);
}

/*
 * The unit id of a real drive is eight characters of text, but not
 * every controller puts text there.
 */
static bool rq_name_is_text(const char *name)
{
	int i;

	for (i = 0; i < 8; i++)
		if (name[i] < ' ' || name[i] > '~')
			return false;

	return true;
}

/*
 * Bring a unit on line.  The answer tells us how many blocks there are,
 * which is the only place the size of an MSCP unit can be found.
 */
static int rq_online(struct rq_ctlr *ctlr, unsigned int unit, u16 *pkt,
		     u16 *status)
{
	rq_packet_init(ctlr, pkt, unit, OP_ONLINE, RQ_CMD_LEN);

	return rq_command(ctlr, pkt, RQ_CMD_LEN, status);
}

static int rq_add_disk(struct rq_ctlr *ctlr, unsigned int unit,
		       unsigned int blocks)
{
	struct rq_disk *disk;
	struct queue_limits lim;
	int ret;

	disk = kzalloc(sizeof(*disk), GFP_KERNEL);
	if (disk == NULL)
		return -ENOMEM;

	disk->ctlr = ctlr;
	disk->unit = unit;
	disk->blocks = blocks;

	disk->tag_set.ops = &rq_mq_ops;
	disk->tag_set.nr_hw_queues = 1;
	disk->tag_set.queue_depth = 1;
	disk->tag_set.numa_node = NUMA_NO_NODE;
	disk->tag_set.flags = BLK_MQ_F_SHOULD_MERGE | BLK_MQ_F_BLOCKING;
	disk->tag_set.driver_data = disk;

	ret = blk_mq_alloc_tag_set(&disk->tag_set);
	if (ret)
		goto out_free;

	memset(&lim, 0, sizeof(lim));
	lim.logical_block_size = 512;
	lim.physical_block_size = 512;
	lim.max_hw_sectors = RQ_BOUNCE_BYTES / 512;

	disk->gendisk = blk_mq_alloc_disk(&disk->tag_set, &lim, disk);
	if (IS_ERR(disk->gendisk)) {
		ret = PTR_ERR(disk->gendisk);
		goto out_free_tag_set;
	}

	disk->gendisk->fops = &rq_fops;
	snprintf(disk->gendisk->disk_name, DISK_NAME_LEN, "ra%u", unit);
	set_capacity(disk->gendisk, blocks);

	pr_info("rq: %s on unit %u, %u blocks\n", disk->gendisk->disk_name,
		unit, blocks);

	ret = add_disk(disk->gendisk);
	if (ret)
		goto out_put_disk;

	return 0;

out_put_disk:
	put_disk(disk->gendisk);
out_free_tag_set:
	blk_mq_free_tag_set(&disk->tag_set);
out_free:
	kfree(disk);

	return ret;
}

static int rq_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	struct rq_ctlr *ctlr;
	u16 pkt[RQ_PACKET_WORDS];
	unsigned int unit;
	int found = 0;
	int ret;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != RQ_CSR_ADDR)
		return 1;

	ctlr = kzalloc(sizeof(*ctlr), GFP_KERNEL);
	if (ctlr == NULL)
		return -ENOMEM;

	ctlr->parent = &qbus_dev->dev;
	ctlr->csr = qbus_dev->csr;
	mutex_init(&ctlr->lock);
	init_completion(&ctlr->done);

	ctlr->regs = qbus_ioremap(parent, qbus_dev->csr, 4);
	if (ctlr->regs == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	/*
	 * The vector is ours to pick, the controller hears about it in
	 * the first initialization step.
	 */
	ctlr->vector = qbus_alloc_vector(parent);
	if (ctlr->vector == 0) {
		dev_err(ctlr->parent, "no interrupt vector\n");
		ret = -ENODEV;
		goto out_unmap;
	}

	ctlr->irq = qbus_vector_to_irq(parent, ctlr->vector);
	ret = qbus_request_irq(parent, ctlr->vector, rq_interrupt, 0, "rq",
			       ctlr);
	if (ret) {
		dev_err(ctlr->parent, "cannot get irq %d\n", ctlr->irq);
		goto out_free_vector;
	}

	/* The communication region, with room for the interrupt words */
	ctlr->comm = kzalloc(8 + RQ_RING_BYTES * 2, GFP_KERNEL);
	if (ctlr->comm == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ctlr->comm_map = qbus_alloc_mapregs(parent, ctlr->comm,
					    8 + RQ_RING_BYTES * 2);
	if (ctlr->comm_map == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ctlr->comm_addr = ctlr->comm_map->busaddr + 8;
	ctlr->response_ring = (u32 *)&ctlr->comm[4];
	ctlr->command_ring = (u32 *)&ctlr->comm[4 + RQ_RING_BYTES / 2];

	ctlr->packet = kzalloc(RQ_PACKET_WORDS * 2, GFP_KERNEL);
	ctlr->answer = kzalloc(RQ_PACKET_WORDS * 2, GFP_KERNEL);
	if (ctlr->packet == NULL || ctlr->answer == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ctlr->packet_map = qbus_alloc_mapregs(parent, ctlr->packet,
					      RQ_PACKET_WORDS * 2);
	ctlr->answer_map = qbus_alloc_mapregs(parent, ctlr->answer,
					      RQ_PACKET_WORDS * 2);
	if (ctlr->packet_map == NULL || ctlr->answer_map == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ctlr->packet_addr = ctlr->packet_map->busaddr + 4;
	ctlr->answer_addr = ctlr->answer_map->busaddr + 4;

	ctlr->bounce = kmalloc(RQ_BOUNCE_BYTES, GFP_KERNEL);
	if (ctlr->bounce == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ctlr->bounce_map = qbus_alloc_mapregs(parent, ctlr->bounce,
					      RQ_BOUNCE_BYTES);
	if (ctlr->bounce_map == NULL) {
		ret = -ENOMEM;
		goto out_unwind;
	}

	ret = rq_init_controller(ctlr);
	if (ret)
		goto out_unwind;

	/*
	 * Post the response ring.  The controller clears the whole
	 * communication region while it initializes, so this has to
	 * happen afterwards.  The flag bit tells the controller to
	 * interrupt us when it fills an entry in.
	 */
	for (unit = 0; unit < RQ_RING_ENTRIES; unit++)
		WRITE_ONCE(ctlr->response_ring[unit],
			   UQ_DESC_OWN | UQ_DESC_F |
			   (ctlr->answer_addr & UQ_ADDR));

	for (unit = 0; unit < RQ_NUM_UNITS; unit++) {
		char name[9];
		unsigned int blocks;
		u16 status;
		int i;

		ret = rq_get_unit_status(ctlr, unit, pkt, &status);
		if (ret) {
			dev_warn(ctlr->parent, "unit %u does not answer\n",
				 unit);
			continue;
		}

		/*
		 * A unit that is there but not on line answers "available",
		 * one that is not there at all answers "offline".
		 */
		if ((status & ST_STATUS) == ST_OFFLINE) {
			dev_info(ctlr->parent, "unit %u is not there\n", unit);
			continue;
		}

		if ((status & ST_STATUS) != ST_SUCCESS &&
		    (status & ST_STATUS) != ST_AVAILABLE) {
			dev_warn(ctlr->parent, "unit %u, status %04x\n",
				 unit, status);
			continue;
		}

		for (i = 0; i < 4; i++) {
			name[i * 2] = pkt[P_UN_UID + i] & 0xff;
			name[i * 2 + 1] = pkt[P_UN_UID + i] >> 8;
		}
		name[8] = '\0';
		for (i = 7; i >= 0 && name[i] == ' '; i--)
			name[i] = '\0';

		ret = rq_online(ctlr, unit, pkt, &status);
		if (ret) {
			dev_warn(ctlr->parent, "unit %u does not come on line\n",
				 unit);
			continue;
		}

		if ((status & ST_STATUS) != ST_SUCCESS) {
			dev_warn(ctlr->parent, "unit %u, online status %04x\n",
				 unit, status);
			continue;
		}

		blocks = ((unsigned int)pkt[P_ONL_SIZE_H] << 16) |
			 pkt[P_ONL_SIZE_L];

		if (rq_name_is_text(name))
			dev_info(ctlr->parent,
				 "unit %u is a %s with %u blocks\n",
				 unit, name, blocks);
		else
			dev_info(ctlr->parent,
				 "unit %u holds %u blocks, class %u model %u\n",
				 unit, blocks, pkt[P_UN_UID_D] >> 8,
				 pkt[P_UN_UID_D] & 0xff);

		ret = rq_add_disk(ctlr, unit, blocks);
		if (ret)
			dev_err(ctlr->parent, "unit %u: cannot add the disk\n",
				unit);
		else
			found++;
	}

	if (found == 0) {
		dev_err(ctlr->parent, "no online units\n");
		ret = -ENODEV;
		goto out_unwind;
	}

	return 0;

out_unwind:
	free_irq(ctlr->irq, ctlr);
	qbus_free_vector(parent, ctlr->vector);
	if (ctlr->bounce_map)
		qbus_unmap(parent, ctlr->bounce_map);
	kfree(ctlr->bounce);
	if (ctlr->packet_map)
		qbus_unmap(parent, ctlr->packet_map);
	if (ctlr->answer_map)
		qbus_unmap(parent, ctlr->answer_map);
	kfree(ctlr->packet);
	kfree(ctlr->answer);
	if (ctlr->comm_map)
		qbus_unmap(parent, ctlr->comm_map);
	kfree(ctlr->comm);
	qbus_iounmap(ctlr->regs);
	kfree(ctlr);

	return ret;

out_free_vector:
	qbus_free_vector(parent, ctlr->vector);
out_unmap:
	qbus_iounmap(ctlr->regs);
out_free:
	kfree(ctlr);

	return ret;
}

static struct qbus_driver rq_driver = {
	.probe	= rq_probe,
	.drv	= {
		.name	= "rq",
	},
};

static int __init rq_init(void)
{
	return qbus_register_driver(&rq_driver);
}

module_init(rq_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("RQDX3 MSCP Q-bus disk controller");
