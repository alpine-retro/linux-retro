// SPDX-License-Identifier: GPL-2.0
/*
 * Printer port driver for ancient PC-9800s with no bidirectional port
 * support.
 *
 * Copyright (C) 1998, 1999 Kousuke Takai <tak@kmc.kyoto-u.ac.jp>,
 *			  Kyoto University Microcomputer Club
 *
 * This driver is based on and has compatibility with `lp.c', the generic
 * PC printer port driver.  It is a port of the lp_old98.c driver from the
 * Linux/98 2.4.7 patch set.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/major.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/ioport.h>
#include <linux/fcntl.h>
#include <linux/delay.h>
#include <linux/console.h>
#include <linux/mutex.h>
#include <linux/uaccess.h>
#include <asm/io.h>

#include <linux/lp.h>

/*
 * I/O port numbers.  The old-style port has no data-direction control;
 * the control port only drives the strobe.
 */
#define LP_PORT_DATA	0x40
#define LP_PORT_STATUS	(LP_PORT_DATA + 2)
#define LP_PORT_CONTROL	(LP_PORT_DATA + 6)

#define LP_PORT_EXTMODE	0x0149
#define LP_PORT_WAIT	0x5f	/* the machine's own I/O delay port */

#define LP_MASK_nBUSY	(1 << 2)
#define LP_MASK_nSTROBE	(1 << 7)

#define LP_CONTROL_ASSERT_STROBE	0x0e
#define LP_CONTROL_NEGATE_STROBE	0x0f

#define DC1	'\x11'

struct lp_old98_state {
	unsigned int flags;
	unsigned int chars;
	unsigned int time;
	unsigned int wait;
	unsigned char *buffer;
};

/* PC-9800s have at least and at most one old-style printer port. */
static struct lp_old98_state lp = {
	.flags	= LP_EXIST | LP_ABORTOPEN,
	.chars	= LP_INIT_CHAR,
	.time	= LP_INIT_TIME,
	.wait	= LP_INIT_WAIT,
};

static DEFINE_MUTEX(lp_old98_mutex);
static int dc1_check = 1000;

#ifdef CONFIG_PC9800_OLDLP_CONSOLE
static struct console lp_old98_console;
static short saved_console_flags;
#endif

static inline void lp_old98_io_delay(void)
{
	outb(0, LP_PORT_WAIT);
}

static inline int lp_old98_char(char lpchar)
{
	unsigned long count = 0;

	while (!(inb(LP_PORT_STATUS) & LP_MASK_nBUSY)) {
		count++;
		if (count >= lp.chars)
			return 0;
	}

	outb(lpchar, LP_PORT_DATA);
	ndelay(lp.wait);

	/* Negate PSTB# (activate strobe). */
	outb(LP_CONTROL_ASSERT_STROBE, LP_PORT_CONTROL);

	ndelay(lp.wait);

	/* Assert PSTB# (deactivate strobe). */
	outb(LP_CONTROL_NEGATE_STROBE, LP_PORT_CONTROL);

	return 1;
}

static int lp_old98_wait_ready(void)
{
	while (!(inb(LP_PORT_STATUS) & LP_MASK_nBUSY)) {
		if (signal_pending(current))
			return 1;
		schedule_timeout_interruptible(1);
	}

	return 0;
}

static ssize_t lp_old98_write(struct file *file, const char __user *buf,
			      size_t count, loff_t *ppos)
{
	size_t total_bytes_written = 0;

	do {
		size_t bytes_written = 0;
		size_t copy_size = min(count, (size_t)LP_BUFFER_SIZE);

		if (copy_from_user(lp.buffer, buf, copy_size))
			return total_bytes_written ? total_bytes_written
						   : -EFAULT;

		while (bytes_written < copy_size) {
			if (lp_old98_char(lp.buffer[bytes_written])) {
				bytes_written++;
			} else {
				if (lp_old98_wait_ready())
					return (total_bytes_written
						+ bytes_written)
						? total_bytes_written
						  + bytes_written
						: -EINTR;
			}
		}
		total_bytes_written += bytes_written;
		buf += bytes_written;
		count -= bytes_written;
	} while (count > 0);

	return total_bytes_written;
}

static loff_t lp_old98_llseek(struct file *file, loff_t offset, int whence)
{
	return -ESPIPE;	/* cannot seek, like a pipe */
}

static int lp_old98_init_device(void)
{
	unsigned char data;

	data = inb(LP_PORT_EXTMODE);
	if (data != 0xFF && (data & 0x10)) {
		pr_info("lp_old98: shutting down extended parallel port mode\n");
		outb(data & ~0x10, LP_PORT_EXTMODE);
	}

	return 0;
}

static int lp_old98_open(struct inode *inode, struct file *file)
{
	int ret = 0;

	if (iminor(inode) != 0)
		return -ENXIO;

	mutex_lock(&lp_old98_mutex);
	if (lp.flags & LP_BUSY) {
		ret = -EBUSY;
		goto out_unlock;
	}

	lp.buffer = kmalloc(LP_BUFFER_SIZE, GFP_KERNEL);
	if (!lp.buffer) {
		ret = -ENOMEM;
		goto out_unlock;
	}

	if (dc1_check && (lp.flags & LP_ABORTOPEN)
	    && !(file->f_flags & O_NONBLOCK)) {
		/*
		 * Check whether the printer is on-line.  The old-style port
		 * has only BUSY# as a status input, so it cannot distinguish
		 * "ready" from "off-line or not connected": send DC1 and
		 * watch whether BUSY# is pulled down.  See `PC-9801 Super
		 * Technique' (ASCII, 1992).
		 */
		unsigned long eflags;
		int count;

		local_irq_save(eflags);
		if (!lp_old98_char(DC1)) {
			local_irq_restore(eflags);
			kfree(lp.buffer);
			lp.buffer = NULL;
			ret = -EBUSY;
			goto out_unlock;
		}
		count = dc1_check > 10000 ? 10000 : dc1_check;
		while (inb(LP_PORT_STATUS) & LP_MASK_nBUSY) {
			if (--count == 0) {
				local_irq_restore(eflags);
				kfree(lp.buffer);
				lp.buffer = NULL;
				ret = -ENODEV;
				goto out_unlock;
			}
		}
		local_irq_restore(eflags);
	}

	lp.flags |= LP_BUSY;

#ifdef CONFIG_PC9800_OLDLP_CONSOLE
	console_lock();
	saved_console_flags = lp_old98_console.flags;
	lp_old98_console.flags &= ~CON_ENABLED;
	console_unlock();
#endif

out_unlock:
	mutex_unlock(&lp_old98_mutex);
	return ret;
}

static int lp_old98_release(struct inode *inode, struct file *file)
{
	mutex_lock(&lp_old98_mutex);
	kfree(lp.buffer);
	lp.buffer = NULL;
	lp.flags &= ~LP_BUSY;
#ifdef CONFIG_PC9800_OLDLP_CONSOLE
	console_lock();
	lp_old98_console.flags = saved_console_flags;
	console_unlock();
#endif
	mutex_unlock(&lp_old98_mutex);

	return 0;
}

static long lp_old98_ioctl(struct file *file, unsigned int command,
			   unsigned long arg)
{
	int retval = 0;

	switch (command) {
	case LPTIME:
		lp.time = arg * HZ / 100;
		break;
	case LPCHAR:
		lp.chars = arg;
		break;
	case LPABORT:
		if (arg)
			lp.flags |= LP_ABORT;
		else
			lp.flags &= ~LP_ABORT;
		break;
	case LPABORTOPEN:
		if (arg)
			lp.flags |= LP_ABORTOPEN;
		else
			lp.flags &= ~LP_ABORTOPEN;
		break;
	case LPCAREFUL:
		/* do nothing */
		break;
	case LPWAIT:
		lp.wait = arg;
		break;
	case LPGETIRQ:
		retval = put_user(0, (int __user *)arg);
		break;
	case LPGETSTATUS:
		/*
		 * Convert PC-9800's status to the IBM PC one, so that
		 * tunelp(8) works the same way on this driver.
		 */
		retval = put_user((inb(LP_PORT_STATUS) & LP_MASK_nBUSY)
				  ? (LP_PBUSY | LP_PERRORP)
				  : LP_PERRORP,
				  (int __user *)arg);
		break;
	case LPRESET:
		retval = lp_old98_init_device();
		break;
	case LPGETFLAGS:
		retval = put_user(lp.flags, (int __user *)arg);
		break;
	case LPSETIRQ:
	default:
		retval = -EINVAL;
	}

	return retval;
}

static const struct file_operations lp_old98_fops = {
	.owner		= THIS_MODULE,
	.llseek		= lp_old98_llseek,
	.write		= lp_old98_write,
	.unlocked_ioctl	= lp_old98_ioctl,
	.open		= lp_old98_open,
	.release	= lp_old98_release,
};

/*
 * Support for a console on lp_old98.
 */
#ifdef CONFIG_PC9800_OLDLP_CONSOLE

static void lp_old98_console_write(struct console *console, const char *s,
				   unsigned int count)
{
	static unsigned int timeout_run;
	int i;

	while (count) {
		/* Wait approximately 1.2 seconds. */
		for (i = 2000000;
		     !(inb(LP_PORT_STATUS) & LP_MASK_nBUSY);
		     lp_old98_io_delay())
			if (!--i) {
				if (++timeout_run >= 10)
					/* Disable forever. */
					console->flags &= ~CON_ENABLED;
				return;
			}

		timeout_run = 0;

		if (*s == '\n') {
			outb('\r', LP_PORT_DATA);
			lp_old98_io_delay();
			lp_old98_io_delay();
			outb(LP_CONTROL_ASSERT_STROBE, LP_PORT_CONTROL);
			lp_old98_io_delay();
			lp_old98_io_delay();
			outb(LP_CONTROL_NEGATE_STROBE, LP_PORT_CONTROL);
			lp_old98_io_delay();
			lp_old98_io_delay();
			for (i = 1000000;
			     !(inb(LP_PORT_STATUS) & LP_MASK_nBUSY);
			     lp_old98_io_delay())
				if (!--i)
					return;
		}

		outb(*s++, LP_PORT_DATA);
		lp_old98_io_delay();
		lp_old98_io_delay();
		outb(LP_CONTROL_ASSERT_STROBE, LP_PORT_CONTROL);
		lp_old98_io_delay();
		lp_old98_io_delay();
		outb(LP_CONTROL_NEGATE_STROBE, LP_PORT_CONTROL);
		lp_old98_io_delay();
		lp_old98_io_delay();

		--count;
	}
}

static struct console lp_old98_console = {
	.name	= "lp_old98",
	.write	= lp_old98_console_write,
	.flags	= CON_PRINTBUFFER,
	.index	= -1,
};

#endif /* CONFIG_PC9800_OLDLP_CONSOLE */

static int __init lp_old98_init(void)
{
	/*
	 * Claim only the printer's own ports.  The I/O map of this region
	 * is sparse: 0x41/0x43 belong to the keyboard USART and 0x45 is
	 * unused (PC-9800 Technical Data Book, printer interface).
	 */
	if (!request_region(LP_PORT_DATA, 1, "lp_old98")) {
		pr_err("lp_old98: printer port 0x%x is busy\n", LP_PORT_DATA);
		return -EBUSY;
	}
	if (!request_region(LP_PORT_STATUS, 1, "lp_old98")) {
		pr_err("lp_old98: status port 0x%x is busy\n", LP_PORT_STATUS);
		release_region(LP_PORT_DATA, 1);
		return -EBUSY;
	}
	if (!request_region(LP_PORT_CONTROL, 1, "lp_old98")) {
		pr_err("lp_old98: control port 0x%x is busy\n", LP_PORT_CONTROL);
		release_region(LP_PORT_STATUS, 1);
		release_region(LP_PORT_DATA, 1);
		return -EBUSY;
	}
	if (!request_region(LP_PORT_EXTMODE, 1, "lp_old98")) {
		pr_err("lp_old98: extended mode port 0x%x is busy\n",
		       LP_PORT_EXTMODE);
		release_region(LP_PORT_CONTROL, 1);
		release_region(LP_PORT_STATUS, 1);
		release_region(LP_PORT_DATA, 1);
		return -EBUSY;
	}
	if (register_chrdev(LP_MAJOR, "lp", &lp_old98_fops)) {
		pr_err("lp_old98: unable to get major %d\n", LP_MAJOR);
		release_region(LP_PORT_EXTMODE, 1);
		release_region(LP_PORT_CONTROL, 1);
		release_region(LP_PORT_STATUS, 1);
		release_region(LP_PORT_DATA, 1);
		return -EBUSY;
	}

#ifdef CONFIG_PC9800_OLDLP_CONSOLE
	register_console(&lp_old98_console);
	pr_info("lp_old98: console ready\n");
#endif

	lp_old98_init_device();

	return 0;
}

static void __exit lp_old98_exit(void)
{
#ifdef CONFIG_PC9800_OLDLP_CONSOLE
	unregister_console(&lp_old98_console);
#endif
	unregister_chrdev(LP_MAJOR, "lp");
	release_region(LP_PORT_EXTMODE, 1);
	release_region(LP_PORT_CONTROL, 1);
	release_region(LP_PORT_STATUS, 1);
	release_region(LP_PORT_DATA, 1);
}

module_init(lp_old98_init);
module_exit(lp_old98_exit);

module_param(dc1_check, int, 0);
MODULE_PARM_DESC(dc1_check, "BUSY# poll limit when probing the printer at open");

MODULE_AUTHOR("Kousuke Takai <tak@kmc.kyoto-u.ac.jp>");
MODULE_DESCRIPTION("NEC PC-9800 old-style printer port driver");
MODULE_LICENSE("GPL");
