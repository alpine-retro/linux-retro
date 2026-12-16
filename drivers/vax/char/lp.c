// SPDX-License-Identifier: GPL-2.0
/*
 * LP11/LPV11 line printer.
 *
 * The controller has two registers: a status register with a done bit and
 * an interrupt enable, and a buffer register that takes one character at a
 * time.  Writing the buffer starts the print cycle and clears done; the
 * controller sets done again when it has taken the character.
 *
 * A printer is not in a hurry, so the driver polls the done bit instead of
 * asking for an interrupt, and the printer is a character device that writes
 * whatever it is given.
 */

#include <linux/fs.h>
#include <linux/io.h>
#include <linux/miscdevice.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#include <asm/bus/qbus.h>

#define LP11_CSR_ADDR	0777514		/* the registers are at 0o777514 */
#define LP11_VECTOR	0200		/* 0o200, as wired on the board */

#define LP11_REG_CSR	0		/* status, word */
#define LP11_REG_BUF	2		/* the character, word */

#define LP11_CSR_ERR	0x8000		/* the printer is not happy */
#define LP11_CSR_DONE	0x0080		/* ready for the next character */
#define LP11_CSR_IE	0x0040		/* interrupt enable */

/* Printing one character takes no time at all unless it moves the paper */
#define LP11_TIMEOUT	HZ

struct lp11 {
	struct device		*parent;
	void __iomem		*regs;
	struct miscdevice	misc;
	bool			open;
};

static inline u16 lp11_in(struct lp11 *lp, unsigned int reg)
{
	return *(volatile u16 *)(lp->regs + reg);
}

static inline void lp11_out(struct lp11 *lp, unsigned int reg, u16 value)
{
	*(volatile u16 *)(lp->regs + reg) = value;
}

/* Wait until the controller has room for another character */
static int lp11_wait_ready(struct lp11 *lp)
{
	unsigned long timeout = jiffies + LP11_TIMEOUT;

	for (;;) {
		u16 csr = lp11_in(lp, LP11_REG_CSR);

		if (csr & LP11_CSR_DONE)
			return 0;
		if (csr & LP11_CSR_ERR)
			return -EIO;
		if (time_after(jiffies, timeout)) {
			dev_err(lp->parent, "the printer never became ready\n");
			return -ETIMEDOUT;
		}
	}
}

static int lp11_open(struct inode *inode, struct file *file)
{
	struct lp11 *lp = container_of(file->private_data, struct lp11, misc);
	int ret;

	if (lp->open)
		return -EBUSY;

	/* Leave interrupts alone: this driver polls */
	lp11_out(lp, LP11_REG_CSR, 0);

	ret = lp11_wait_ready(lp);
	if (ret)
		return ret;

	lp->open = true;
	file->private_data = lp;

	return 0;
}

static int lp11_release(struct inode *inode, struct file *file)
{
	struct lp11 *lp = file->private_data;

	lp->open = false;

	return 0;
}

static ssize_t lp11_write(struct file *file, const char __user *buffer,
			  size_t length, loff_t *offset)
{
	struct lp11 *lp = file->private_data;
	unsigned char buf[64];
	size_t done = 0;
	int ret;

	while (done < length) {
		size_t chunk = min(length - done, sizeof(buf));
		size_t i;

		if (copy_from_user(buf, buffer + done, chunk))
			return done ? done : -EFAULT;

		for (i = 0; i < chunk; i++) {
			ret = lp11_wait_ready(lp);
			if (ret)
				return done ? done : ret;
			lp11_out(lp, LP11_REG_BUF, buf[i]);
		}

		done += chunk;
	}

	return done;
}

static const struct file_operations lp11_fops = {
	.owner		= THIS_MODULE,
	.open		= lp11_open,
	.release	= lp11_release,
	.write		= lp11_write,
	.llseek		= noop_llseek,
};

static int lp11_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	struct lp11 *lp;
	int ret;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != LP11_CSR_ADDR)
		return 1;

	lp = kzalloc(sizeof(*lp), GFP_KERNEL);
	if (lp == NULL)
		return -ENOMEM;

	lp->parent = &qbus_dev->dev;

	lp->regs = qbus_ioremap(parent, qbus_dev->csr, 4);
	if (lp->regs == NULL) {
		ret = -ENOMEM;
		goto out_free;
	}

	/* Reset the controller, then see whether it came back ready */
	lp11_out(lp, LP11_REG_CSR, 0);

	ret = lp11_wait_ready(lp);
	if (ret) {
		dev_info(lp->parent, "the printer is not ready\n");
		goto out_unmap;
	}

	lp->misc.minor = MISC_DYNAMIC_MINOR;
	lp->misc.name = "lp0";
	lp->misc.fops = &lp11_fops;

	ret = misc_register(&lp->misc);
	if (ret) {
		dev_err(lp->parent, "cannot register the printer device\n");
		goto out_unmap;
	}

	dev_info(lp->parent, "printer at %06o, vector 0%03o\n",
		 QBUS_OCTAL_CSR(qbus_dev->csr), qbus_dev->vector);

	return 0;

out_unmap:
	qbus_iounmap(lp->regs);
out_free:
	kfree(lp);

	return ret;
}

static struct qbus_driver lp11_driver = {
	.probe	= lp11_probe,
	.drv	= {
		.name	= "lp11",
	},
};

static int __init lp11_init(void)
{
	return qbus_register_driver(&lp11_driver);
}

module_init(lp11_init);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("LP11 Q-bus line printer");
