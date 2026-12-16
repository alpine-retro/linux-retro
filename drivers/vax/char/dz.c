/*
 * dz.c: Serial port driver for DECStations & VAXstations equipped
 *       with the DZ chipset.
 *
 * Copyright (C) 1998 Olivier A. D. Lebaillif
 *
 * Email: olivier.lebaillif@ifrsys.com
 *
 * [31-AUG-98] triemer
 * Changed IRQ to use Harald's dec internals interrupts.h
 * removed base_addr code - moving address assignment to setup.c
 * Changed name of dz_init to rs_init to be consistent with tc code
 * [13-NOV-98] triemer fixed code to receive characters
 *    after patches by harald to irq code.
 * [09-JAN-99] triemer minor fix for schedule - due to removal of timeout
 *            field from "current" - somewhere between 2.1.121 and 2.1.131
 * [27-JUN-2001] Arnaldo Carvalho de Melo <acme@conectiva.com.br> - cleanups
 *
 * Parts (C) 1999 David Airlie, airlied@linux.ie
 * [07-SEP-99] Bugfixes
 */

#include <linux/module.h>

#include <linux/capability.h>
#include <linux/console.h>
#include <linux/device.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/major.h>
#include <linux/serial.h>
#include <linux/slab.h>
#include <linux/tty.h>
#include <linux/tty_driver.h>
#include <linux/tty_flip.h>
#include <linux/uaccess.h>
#include <linux/workqueue.h>

#include <asm/bus/vsbus.h>
#include <asm/bus/qbus.h>
#include <asm/dz11.h>
#include <asm/irq.h>
#include <asm/mv.h>

#include "dz.h"

#ifdef CONFIG_DZ_CONSOLE
#define CONSOLE_LINE	3
#endif

static struct dz_serial multi[DZ_NB_PORT];
static struct dz_serial *lines[DZ_NB_PORT];

static void change_speed(struct dz_serial *info, struct tty_struct *tty);

#ifdef CONFIG_DZ_CONSOLE
static struct dz_serial *dz_console;

static void dz_console_put_char(unsigned char ch);
#endif

/*
 * ------------------------------------------------------------
 * dz_in () and dz_out ()
 *
 * These routines are used to access the registers of the DZ
 * chip, hiding relocation differences between implementation.
 * ------------------------------------------------------------
 */

static inline unsigned short dz_in(struct dz_serial *info, unsigned reg)
{
	volatile u16 *addr = (volatile u16 *)(info->base +
					     (reg << info->reg_shift));

	return *addr;
}

static inline void dz_out(struct dz_serial *info, unsigned reg,
			  unsigned short value)
{
	volatile u16 *addr = (volatile u16 *)(info->base +
					     (reg << info->reg_shift));
	*addr = value;
}

/*
 * ------------------------------------------------------------
 * dz_stop () and dz_start ()
 *
 * These routines are called before setting or resetting
 * tty->flow.stopped. They enable or disable transmitter
 * interrupts, as necessary.
 * ------------------------------------------------------------
 */

static void dz_stop(struct dz_serial *info)
{
	unsigned short mask, tmp;

	mask = 1 << info->line;
	tmp = dz_in(info, DZ_TCR);	/* read the TX flag */
	tmp &= ~mask;			/* clear the TX flag */
	dz_out(info, DZ_TCR, tmp);
}

static void dz_start(struct dz_serial *info)
{
	unsigned short mask, tmp;

	mask = 1 << info->line;
	tmp = dz_in(info, DZ_TCR);	/* read the TX flag */
	tmp |= mask;			/* set the TX flag */
	dz_out(info, DZ_TCR, tmp);
}

/*
 * The tty layer's ->stop and ->start hooks take the tty; the hardware
 * only needs the per line state.
 */
static void dz_stop_tty(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	dz_stop(info);
}

static void dz_start_tty(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	dz_start(info);
}

/*
 * ------------------------------------------------------------
 * dz_sched_event ()
 *
 * This routine is used by the interrupt handler to schedule
 * processing in the software interrupt portion of the driver.
 * ------------------------------------------------------------
 */
static void dz_sched_event(struct dz_serial *info)
{
	schedule_work(&info->tqueue);
}

/*
 * ------------------------------------------------------------
 * receive_chars ()
 *
 * This routine deals with inputs from any lines.
 * ------------------------------------------------------------
 */
static void receive_chars(struct dz_serial *info_in)
{
	struct dz_serial *info;
	unsigned short status, mask;
	unsigned char ch, flag;
	unsigned int dirty = 0;
	int budget = 256;
	int i;

	/*
	 * The receive buffer is shared by the four lines, so a single
	 * interrupt can deliver characters for any of them.  Drain the
	 * chip, then push the buffers of the lines that got something.
	 */
	while (budget--) {
		status = dz_in(info_in, DZ_RBUF);

		/* punt so we don't get duplicate characters */
		if (!(status & DZ_DVAL))
			break;

		info = lines[LINE(status)];
		ch = UCHAR(status);		/* grab the char */
		flag = TTY_NORMAL;
		info->icount.rx++;

		/* keep track of the statistics */
		if (status & (DZ_OERR | DZ_FERR | DZ_PERR)) {
			if (status & DZ_PERR)		/* parity error */
				info->icount.parity++;
			else if (status & DZ_FERR)	/* frame error */
				info->icount.frame++;
			if (status & DZ_OERR)		/* overrun error */
				info->icount.overrun++;

			/*
			 * Check to see if we should ignore the character and
			 * mask off conditions that should be ignored
			 */
			if (status & info->ignore_status_mask)
				continue;

			/* mask off the error conditions we want to ignore */
			mask = status & info->read_status_mask;

			if (mask & DZ_PERR)
				flag = TTY_PARITY;
			else if (mask & DZ_FERR)
				flag = TTY_FRAME;

			if (mask & DZ_OERR)
				tty_insert_flip_char(&info->port, 0,
						     TTY_OVERRUN);
		}

		dirty |= 1 << info->line;
		tty_insert_flip_char(&info->port, ch, flag);
	}

	for (i = 0; i < DZ_NB_PORT; i++)
		if (dirty & (1 << i))
			tty_flip_buffer_push(&multi[i].port);
}

/*
 * ------------------------------------------------------------
 * transmit_chars ()
 *
 * This routine deals with outputs to any lines.
 * ------------------------------------------------------------
 */
static void transmit_chars(struct dz_serial *info)
{
	struct tty_struct *tty;
	unsigned short ch;
	unsigned long flags;

	spin_lock_irqsave(&info->lock, flags);

	if (info->x_char) {		/* XON/XOFF chars */
		dz_out(info, DZ_TDR, info->x_char);
		info->icount.tx++;
		info->x_char = 0;
		spin_unlock_irqrestore(&info->lock, flags);
		return;
	}

	/* the flow flags are the only thing we need the tty for */
	tty = info->port.tty;

	/* if nothing to do or stopped or hardware stopped */
	if (info->xmit_cnt <= 0 || !info->port.xmit_buf ||
	    (tty && (tty->flow.stopped || tty->hw_stopped))) {
		dz_stop(info);
		spin_unlock_irqrestore(&info->lock, flags);
		return;
	}

	/*
	 * If something to do ... (remember the dz has no output fifo so we
	 * go one char at a time :-<
	 */
	ch = info->port.xmit_buf[info->xmit_tail++];
	dz_out(info, DZ_TDR, ch);
	info->xmit_tail &= DZ_XMIT_SIZE - 1;
	info->icount.tx++;

	if (--info->xmit_cnt < WAKEUP_CHARS)
		dz_sched_event(info);

	/* Are we done ? */
	if (info->xmit_cnt <= 0)
		dz_stop(info);

	spin_unlock_irqrestore(&info->lock, flags);
}

/*
 * ------------------------------------------------------------
 * dz_interrupt_rx () and dz_interrupt_tx ()
 *
 * These are the main interrupt routines for the DZ chip.  VAX
 * has separate RX and TX interrupts, each of which is shared
 * between the four lines of the chip.
 * ------------------------------------------------------------
 */
static irqreturn_t dz_interrupt_rx(int irq, void *dev)
{
	struct dz_serial *info;
	unsigned short status;

	/* get the reason why we just got an irq */
	status = dz_in((struct dz_serial *)dev, DZ_CSR);
	info = lines[LINE(status)];	/* re-arrange info the proper port */

	if (status & DZ_RDONE)
		receive_chars(info);	/* the receive function */

	return IRQ_HANDLED;
}

static irqreturn_t dz_interrupt_tx(int irq, void *dev)
{
	struct dz_serial *info;
	unsigned short status;

	/* get the reason why we just got an irq */
	status = dz_in((struct dz_serial *)dev, DZ_CSR);
	info = lines[LINE(status)];	/* re-arrange info the proper port */

	if (status & DZ_TRDY)
		transmit_chars(info);

	return IRQ_HANDLED;
}

/*
 * ------------------------------------------------------------
 * do_softint ()
 *
 * Called from the workqueue when the interrupt handler has
 * signalled that room has become available in the transmit
 * ring.  The line discipline cannot be called from interrupt
 * context, hence the detour.
 * ------------------------------------------------------------
 */
static void do_softint(struct work_struct *work)
{
	struct dz_serial *info = container_of(work, struct dz_serial, tqueue);

	tty_port_tty_wakeup(&info->port);
}

/*
 * ------------------------------------------------------------
 * startup ()
 *
 * various initialization tasks
 * ------------------------------------------------------------
 */
static int startup(struct dz_serial *info, struct tty_struct *tty)
{
	unsigned short tmp;

	if (info->is_initialized)
		return 0;

	if (!info->base) {
		set_bit(TTY_IO_ERROR, &tty->flags);
		return -ENODEV;
	}

	if (tty_port_alloc_xmit_buf(&info->port))
		return -ENOMEM;

	clear_bit(TTY_IO_ERROR, &tty->flags);

	/* enable the interrupt and the scanning */
	tmp = dz_in(info, DZ_CSR);
	tmp |= (DZ_RIE | DZ_TIE | DZ_MSE);
	dz_out(info, DZ_CSR, tmp);

	info->xmit_cnt = info->xmit_head = info->xmit_tail = 0;

	change_speed(info, tty);	/* set up the speed */

	info->is_initialized = 1;

	return 0;
}

/*
 * ------------------------------------------------------------
 * shutdown ()
 *
 * This routine will shutdown a serial port; interrupts are
 * disabled, and DTR is dropped if the hangup on close termio
 * flag is on.
 * ------------------------------------------------------------
 */
static void shutdown(struct dz_serial *info)
{
	if (!info->is_initialized)
		return;

	dz_stop(info);

	info->cflags &= ~DZ_CREAD;	/* turn off receive enable flag */
	dz_out(info, DZ_LPR, info->cflags);

	tty_port_free_xmit_buf(&info->port);	/* free Tx buffer */

	if (info->port.tty)
		set_bit(TTY_IO_ERROR, &info->port.tty->flags);

	info->is_initialized = 0;
}

/*
 * ------------------------------------------------------------
 * change_speed ()
 *
 * set the baud rate.
 * ------------------------------------------------------------
 */
static void change_speed(struct dz_serial *info, struct tty_struct *tty)
{
	unsigned long flags;
	unsigned int cflag;
	speed_t baud;

	if (!tty)
		return;

	cflag = tty->termios.c_cflag;

	spin_lock_irqsave(&info->lock, flags);

	info->cflags = info->line;

	switch (cflag & CSIZE) {
	case CS5:
		info->cflags |= DZ_CS5;
		break;
	case CS6:
		info->cflags |= DZ_CS6;
		break;
	case CS7:
		info->cflags |= DZ_CS7;
		break;
	case CS8:
	default:
		info->cflags |= DZ_CS8;
	}

	if (cflag & CSTOPB)
		info->cflags |= DZ_CSTOPB;
	if (cflag & PARENB)
		info->cflags |= DZ_PARENB;
	if (cflag & PARODD)
		info->cflags |= DZ_PARODD;

	baud = tty_get_baud_rate(tty);
	switch (baud) {
	case 50:
		info->cflags |= DZ_B50;
		break;
	case 75:
		info->cflags |= DZ_B75;
		break;
	case 110:
		info->cflags |= DZ_B110;
		break;
	case 134:
		info->cflags |= DZ_B134;
		break;
	case 150:
		info->cflags |= DZ_B150;
		break;
	case 300:
		info->cflags |= DZ_B300;
		break;
	case 600:
		info->cflags |= DZ_B600;
		break;
	case 1200:
		info->cflags |= DZ_B1200;
		break;
	case 1800:
		info->cflags |= DZ_B1800;
		break;
	case 2000:
		info->cflags |= DZ_B2000;
		break;
	case 2400:
		info->cflags |= DZ_B2400;
		break;
	case 3600:
		info->cflags |= DZ_B3600;
		break;
	case 4800:
		info->cflags |= DZ_B4800;
		break;
	case 7200:
		info->cflags |= DZ_B7200;
		break;
	case 9600:
	default:
		info->cflags |= DZ_B9600;
	}

	info->cflags |= DZ_RXENAB;
	dz_out(info, DZ_LPR, info->cflags);

	/* setup accept flag */
	info->read_status_mask = DZ_OERR;
	if (I_INPCK(tty))
		info->read_status_mask |= (DZ_FERR | DZ_PERR);

	/* characters to ignore */
	info->ignore_status_mask = 0;
	if (I_IGNPAR(tty))
		info->ignore_status_mask |= (DZ_FERR | DZ_PERR);

	spin_unlock_irqrestore(&info->lock, flags);
}

/*
 * ------------------------------------------------------------
 * dz_flush_chars ()
 *
 * Flush the buffer.
 * ------------------------------------------------------------
 */
static void dz_flush_chars(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	if (info->xmit_cnt <= 0 || tty->flow.stopped || tty->hw_stopped ||
	    !info->port.xmit_buf)
		return;

	dz_start(info);
}

/*
 * ------------------------------------------------------------
 * dz_write ()
 *
 * main output routine.
 * ------------------------------------------------------------
 */
static ssize_t dz_write(struct tty_struct *tty, const u8 *buf, size_t count)
{
	struct dz_serial *info = tty->driver_data;
	unsigned long flags;
	size_t chunk, space, total = 0;

	if (!info || !info->port.xmit_buf)
		return 0;

	while (count) {
		spin_lock_irqsave(&info->lock, flags);

		space = DZ_XMIT_SIZE - info->xmit_cnt - 1;
		chunk = count < space ? count : space;
		space = DZ_XMIT_SIZE - info->xmit_head;
		if (chunk > space)
			chunk = space;

		if (chunk) {
			memcpy(info->port.xmit_buf + info->xmit_head, buf, chunk);
			info->xmit_head = (info->xmit_head + chunk) &
					  (DZ_XMIT_SIZE - 1);
			info->xmit_cnt += chunk;
		}

		spin_unlock_irqrestore(&info->lock, flags);

		if (!chunk)
			break;

		buf += chunk;
		count -= chunk;
		total += chunk;
	}

	if (info->xmit_cnt && !tty->flow.stopped && !tty->hw_stopped)
		dz_start(info);

	return total;
}

/*
 * ------------------------------------------------------------
 * dz_write_room ()
 *
 * compute the amount of space available for writing.
 * ------------------------------------------------------------
 */
static unsigned int dz_write_room(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;
	unsigned int ret;

	if (!info->port.xmit_buf)
		return 0;

	ret = DZ_XMIT_SIZE - info->xmit_cnt - 1;
	if ((int)ret < 0)
		ret = 0;

	return ret;
}

/*
 * ------------------------------------------------------------
 * dz_chars_in_buffer ()
 *
 * compute the amount of char left to be transmitted
 * ------------------------------------------------------------
 */
static unsigned int dz_chars_in_buffer(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	if (!info->port.xmit_buf)
		return 0;

	return info->xmit_cnt;
}

/*
 * ------------------------------------------------------------
 * dz_flush_buffer ()
 *
 * Empty the output buffer
 * ------------------------------------------------------------
 */
static void dz_flush_buffer(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;
	unsigned long flags;

	spin_lock_irqsave(&info->lock, flags);
	info->xmit_cnt = info->xmit_head = info->xmit_tail = 0;
	spin_unlock_irqrestore(&info->lock, flags);

	tty_wakeup(tty);
}

/*
 * ------------------------------------------------------------
 * dz_throttle () and dz_unthrottle ()
 *
 * This routine is called by the upper-layer tty layer to
 * signal that incoming characters should be throttled (or
 * not).
 * ------------------------------------------------------------
 */
static void dz_throttle(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	if (I_IXOFF(tty))
		info->x_char = STOP_CHAR(tty);
}

static void dz_unthrottle(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	if (I_IXOFF(tty)) {
		if (info->x_char)
			info->x_char = 0;
		else
			info->x_char = START_CHAR(tty);
	}
}

static void dz_send_xchar(struct tty_struct *tty, u8 ch)
{
	struct dz_serial *info = tty->driver_data;

	info->x_char = ch;

	if (ch)
		dz_start(info);
}

/*
 * ------------------------------------------------------------
 * dz_get_serial (), dz_set_serial () and dz_get_icount ()
 * ------------------------------------------------------------
 */
static int dz_get_serial(struct tty_struct *tty, struct serial_struct *retinfo)
{
	struct dz_serial *info = tty->driver_data;
	struct tty_port *port = &info->port;

	memset(retinfo, 0, sizeof(*retinfo));

	retinfo->type = info->type;
	retinfo->line = info->line;
	retinfo->port = info->base;
	retinfo->irq = 0;
	retinfo->flags = (__force int)info->flags;
	retinfo->baud_base = info->baud_base;
	retinfo->close_delay = jiffies_to_msecs(port->close_delay) / 10;
	retinfo->closing_wait = port->closing_wait == ASYNC_CLOSING_WAIT_NONE ?
				ASYNC_CLOSING_WAIT_NONE :
				jiffies_to_msecs(port->closing_wait) / 10;

	return 0;
}

static int dz_set_serial(struct tty_struct *tty, struct serial_struct *new_info)
{
	struct dz_serial *info = tty->driver_data;
	struct tty_port *port = &info->port;

	if (!capable(CAP_SYS_ADMIN))
		return -EPERM;

	if (tty->count > 1)
		return -EBUSY;

	info->baud_base = new_info->baud_base;
	info->type = new_info->type;
	port->close_delay = msecs_to_jiffies(new_info->close_delay * 10);
	port->closing_wait = new_info->closing_wait == ASYNC_CLOSING_WAIT_NONE ?
			     ASYNC_CLOSING_WAIT_NONE :
			     msecs_to_jiffies(new_info->closing_wait * 10);

	change_speed(info, tty);

	return 0;
}

static int dz_get_icount(struct tty_struct *tty,
			 struct serial_icounter_struct *icount)
{
	struct dz_serial *info = tty->driver_data;
	unsigned long flags;

	spin_lock_irqsave(&info->lock, flags);
	icount->rx	= info->icount.rx;
	icount->tx	= info->icount.tx;
	icount->frame	= info->icount.frame;
	icount->parity	= info->icount.parity;
	icount->overrun	= info->icount.overrun;
	spin_unlock_irqrestore(&info->lock, flags);

	return 0;
}

/*
 * ------------------------------------------------------------
 * dz_set_termios ()
 * ------------------------------------------------------------
 */
static void dz_set_termios(struct tty_struct *tty, const struct ktermios *old)
{
	struct dz_serial *info = tty->driver_data;

	if (old && tty->termios.c_cflag == old->c_cflag)
		return;

	change_speed(info, tty);

	if (old && (old->c_cflag & CRTSCTS) &&
	    !(tty->termios.c_cflag & CRTSCTS)) {
		tty->hw_stopped = false;
		dz_start(info);
	}
}

/*
 * ------------------------------------------------------------
 * dz_break_ctl ()
 *
 * Send a break on the line.  The DZ asserts a break for as long
 * as the break bit matching the line is set in the transmit data
 * register; writing the register again without it ends the break.
 * ------------------------------------------------------------
 */
static int dz_break_ctl(struct tty_struct *tty, int state)
{
	struct dz_serial *info = tty->driver_data;
	unsigned short brk = DZ_BRK0 << info->line;
	unsigned long flags;

	spin_lock_irqsave(&info->lock, flags);
	dz_out(info, DZ_TDR, state ? brk : 0);
	spin_unlock_irqrestore(&info->lock, flags);

	return 0;
}

/*
 * ------------------------------------------------------------
 * dz_close ()
 *
 * This routine is called when the serial port gets closed.  The
 * generic tty port helper waits for the last remaining data to
 * be sent and then calls our shutdown hook, which turns off the
 * transmit enable and receive enable flags.
 * ------------------------------------------------------------
 */
static void dz_close(struct tty_struct *tty, struct file *filp)
{
	struct dz_serial *info = tty->driver_data;

	tty_port_close(&info->port, tty, filp);
}

/*
 * dz_hangup () --- called by tty_hangup() when a hangup is signaled.
 */
static void dz_hangup(struct tty_struct *tty)
{
	struct dz_serial *info = tty->driver_data;

	dz_flush_buffer(tty);
	tty_port_hangup(&info->port);
}

/*
 * ------------------------------------------------------------
 * dz_open () and friends
 * ------------------------------------------------------------
 */
static int dz_open(struct tty_struct *tty, struct file *filp)
{
	int line = tty->index;

	if (line < 0 || line >= DZ_NB_PORT)
		return -ENODEV;

	tty->driver_data = lines[line];

	return tty_port_open(&lines[line]->port, tty, filp);
}

/*
 * ------------------------------------------------------------
 * The tty port operations.  Port level bookkeeping (open count,
 * blocking opens, close delays) is left to the generic code.
 * ------------------------------------------------------------
 */
static int dz_activate(struct tty_port *port, struct tty_struct *tty)
{
	struct dz_serial *info = container_of(port, struct dz_serial, port);

	return startup(info, tty);
}

static void dz_port_shutdown(struct tty_port *port)
{
	struct dz_serial *info = container_of(port, struct dz_serial, port);

	shutdown(info);
}

static void dz_dtr_rts(struct tty_port *port, bool active)
{
	struct dz_serial *info = container_of(port, struct dz_serial, port);
	unsigned long flags;
	unsigned short tmp;

	/*
	 * Only the modem line has a DTR bit in the transmit control
	 * register; there is nothing to do for the other lines.
	 */
	if (info->line != DZ_MODEM)
		return;

	spin_lock_irqsave(&info->lock, flags);
	tmp = dz_in(info, DZ_TCR);
	if (active)
		tmp |= DZ_MODEM_DTR;
	else
		tmp &= ~DZ_MODEM_DTR;
	dz_out(info, DZ_TCR, tmp);
	spin_unlock_irqrestore(&info->lock, flags);
}

static const struct tty_port_operations dz_port_ops = {
	.dtr_rts	= dz_dtr_rts,
	.shutdown	= dz_port_shutdown,
	.activate	= dz_activate,
};

static void show_serial_version(void)
{
	pr_info("DECstation DZ serial driver version 1.02\n");
}

#ifdef CONFIG_SERIO
static DEFINE_SPINLOCK(dz_serio_lock);

static int dz_serio_write(struct serio *serio, unsigned char one_byte)
{
	struct dz_serial *info = serio->port_data;
	unsigned long flags;

	if (!info->port.tty)
		return -ENODEV;

	spin_lock_irqsave(&dz_serio_lock, flags);
	dz_write(info->port.tty, &one_byte, sizeof(one_byte));
	spin_unlock_irqrestore(&dz_serio_lock, flags);

	return 0;
}

static int dz_serio_open(struct serio *serio)
{
	struct dz_serial *info = serio->port_data;
	unsigned long flags;
	int ret;

	spin_lock_irqsave(&dz_serio_lock, flags);
	if (info->serio_opened == 0) {
		info->serio_opened = 1;
		ret = 0;
	} else
		ret = -EBUSY;
	spin_unlock_irqrestore(&dz_serio_lock, flags);

	return ret;
}

static void dz_serio_close(struct serio *serio)
{
	struct dz_serial *info = serio->port_data;
	unsigned long flags;

	spin_lock_irqsave(&dz_serio_lock, flags);
	info->serio_opened = 0;
	spin_unlock_irqrestore(&dz_serio_lock, flags);
}
#endif /* CONFIG_SERIO */

static struct tty_driver *serial_driver;

static const struct tty_operations serial_ops = {
	.open		= dz_open,
	.close		= dz_close,
	.write		= dz_write,
	.flush_chars	= dz_flush_chars,
	.write_room	= dz_write_room,
	.chars_in_buffer = dz_chars_in_buffer,
	.flush_buffer	= dz_flush_buffer,
	.throttle	= dz_throttle,
	.unthrottle	= dz_unthrottle,
	.send_xchar	= dz_send_xchar,
	.set_termios	= dz_set_termios,
	.stop		= dz_stop_tty,
	.start		= dz_start_tty,
	.hangup		= dz_hangup,
	.break_ctl	= dz_break_ctl,
	.get_serial	= dz_get_serial,
	.set_serial	= dz_set_serial,
	.get_icount	= dz_get_icount,
};

/*
 * ------------------------------------------------------------
 * dz_register_tty ()
 *
 * Create and register the tty driver.  Both bus front ends need
 * it, but there can only be one.
 * ------------------------------------------------------------
 */
static int dz_register_tty(void)
{
	if (serial_driver)
		return 0;

	/*
	 * The ports are registered one at a time so that each tty device
	 * gets the Q-bus or VSBUS device as its parent; without
	 * TTY_DRIVER_DYNAMIC_DEV the tty core would create them first
	 * and the tty_port registration would then collide.
	 */
	serial_driver = tty_alloc_driver(DZ_NB_PORT,
					 TTY_DRIVER_REAL_RAW |
					 TTY_DRIVER_DYNAMIC_DEV);
	if (IS_ERR(serial_driver))
		return PTR_ERR(serial_driver);

	show_serial_version();

	serial_driver->driver_name = "dz";
	serial_driver->name = "ttyS";
	serial_driver->major = TTY_MAJOR;
	serial_driver->minor_start = 64;
	serial_driver->type = TTY_DRIVER_TYPE_SERIAL;
	serial_driver->subtype = SERIAL_TYPE_NORMAL;
	serial_driver->init_termios = tty_std_termios;
	serial_driver->init_termios.c_cflag = B9600 | CS8 | CREAD | HUPCL |
					      CLOCAL;
	serial_driver->init_termios.c_ispeed = 9600;
	serial_driver->init_termios.c_ospeed = 9600;
	tty_set_operations(serial_driver, &serial_ops);

	if (tty_register_driver(serial_driver)) {
		pr_err("dz: couldn't register the serial driver\n");
		tty_driver_kref_put(serial_driver);
		serial_driver = NULL;
		return -ENODEV;
	}

	return 0;
}

/*
 * ------------------------------------------------------------
 * dz_init_ports ()
 *
 * Set up the four lines of one DZ11 and start the scanner.
 * The registers must have been mapped by the bus code already.
 * ------------------------------------------------------------
 */
static int dz_init_ports(unsigned long base, struct device *parent,
				unsigned int reg_shift)
{
	struct dz_serial *info;
	int i;

	for (i = 0; i < DZ_NB_PORT; i++) {
		info = &multi[i];
		lines[i] = info;
		info->base = base;
		info->reg_shift = reg_shift;
		info->line = i;
		info->x_char = 0;
		info->baud_base = 9600;
		spin_lock_init(&info->lock);
		INIT_WORK(&info->tqueue, do_softint);
		tty_port_init(&info->port);
		info->port.ops = &dz_port_ops;
		info->port.close_delay = msecs_to_jiffies(50);
		info->port.closing_wait = msecs_to_jiffies(3000);

		pr_info("ttyS%d at 0x%08lx\n", info->line, info->base);

		if (IS_ERR(tty_port_register_device(&info->port, serial_driver,
						    info->line, parent))) {
			pr_err("dz: unable to register ttyS%d\n", info->line);
			return -ENODEV;
		}

#ifdef CONFIG_SERIO
		info->serio.port_data = info;
		info->serio.id.type = SERIO_RS232;

		switch (i) {
		case DZ_KEYBOARD:
			info->serio.id.type |= SERIO_LKKBD;
			strscpy(info->serio.name, "dzkbd", sizeof(info->serio.name));
			strscpy(info->serio.phys, "dz/line0", sizeof(info->serio.phys));
			break;
		case DZ_MOUSE:
			info->serio.id.type |= SERIO_VSXXXAA;
			strscpy(info->serio.name, "dzmouse", sizeof(info->serio.name));
			strscpy(info->serio.phys, "dz/line1", sizeof(info->serio.phys));
			break;
		case DZ_MODEM:
			strscpy(info->serio.name, "dz", sizeof(info->serio.name));
			strscpy(info->serio.phys, "dz/line2", sizeof(info->serio.phys));
			break;
		case DZ_PRINTER:
			strscpy(info->serio.name, "dz", sizeof(info->serio.name));
			strscpy(info->serio.phys, "dz/line3", sizeof(info->serio.phys));
			break;
		}

		info->serio.open = dz_serio_open;
		info->serio.close = dz_serio_close;
		info->serio.write = dz_serio_write;

		serio_register_port(&info->serio);
#endif /* CONFIG_SERIO */
	}

#ifndef CONFIG_DZ_CONSOLE
	/* Reset the chip */
	dz_out(&multi[0], DZ_CSR, DZ_CLR);
	while (dz_in(&multi[0], DZ_CSR) & DZ_CLR)
		;

	/* Enable scanning */
	dz_out(&multi[0], DZ_CSR, DZ_MSE);
#endif /* !CONFIG_DZ_CONSOLE */

	return 0;
}

/*
 * ------------------------------------------------------------
 * dz_probe ()
 *
 * The chip is memory mapped by the VSBUS and delivers one RX and
 * one TX interrupt shared by all four lines.
 * ------------------------------------------------------------
 */
#ifdef CONFIG_VSBUS
static int dz_probe(struct vsbus_device *vsbus_dev)
{
	unsigned long base;
	int retval;

	pr_info("dz: %s at 0x%08x, irqindex %d\n", dev_name(&vsbus_dev->dev),
		vsbus_dev->phys_base, vsbus_dev->vsbus_irq);

	retval = dz_register_tty();
	if (retval)
		return retval;

	base = (unsigned long)ioremap(vsbus_dev->phys_base, 16);
	if (!base) {
		pr_err("dz: unable to map the registers\n");
		return -ENOMEM;
	}

	retval = dz_init_ports(base, &vsbus_dev->dev, DZ_VSBUS_REG_SHIFT);
	if (retval)
		return retval;

	/*
	 * The bus-specific IRQ we are handed in the vsbus_dev
	 * structure is the TX interrupt.  The RX is always the
	 * next one up.
	 */
	pr_info("dz: using irq rx %d (bus %d), irq tx %d (bus %d)\n",
		vsbus_irqindex_to_irq(vsbus_dev->vsbus_irq + 1),
		vsbus_dev->vsbus_irq + 1,
		vsbus_irqindex_to_irq(vsbus_dev->vsbus_irq),
		vsbus_dev->vsbus_irq);

	if (vsbus_request_irq(vsbus_dev->vsbus_irq, dz_interrupt_tx, 0,
			      "DZ-TX", lines[0]))
		panic("Unable to register DZ TX interrupt\n");
	if (vsbus_request_irq(vsbus_dev->vsbus_irq + 1, dz_interrupt_rx, 0,
			      "DZ-RX", lines[0]))
		panic("Unable to register DZ RX interrupt\n");

	/* enable scanning */
	dz_out(lines[0], DZ_CSR, DZ_MSE);

	return 0;
}

#endif /* CONFIG_VSBUS */

#ifdef CONFIG_QBUS
/*
 * ------------------------------------------------------------
 * dz_qbus_probe ()
 *
 * The same chip on a Q-bus card: the receive vector is the one
 * the card is wired to, the transmit vector is the next one up.
 * ------------------------------------------------------------
 */
static int dz_qbus_probe(struct qbus_device *qbus_dev)
{
	struct device *parent = qbus_dev->dev.parent;
	unsigned long base;
	int retval;

	if (QBUS_OCTAL_CSR(qbus_dev->csr) != DZ_CSR_BUS_ADDR)
		return 1;

	pr_info("dz: %s at 0%o, vector 0%o\n", dev_name(&qbus_dev->dev),
		QBUS_OCTAL_CSR(qbus_dev->csr), qbus_dev->vector);

	retval = dz_register_tty();
	if (retval)
		return retval;

	base = (unsigned long)qbus_ioremap(parent, qbus_dev->csr, 16);
	if (!base) {
		pr_err("dz: unable to map the registers\n");
		return -ENOMEM;
	}

	retval = dz_init_ports(base, &qbus_dev->dev, DZ_QBUS_REG_SHIFT);
	if (retval)
		return retval;

	/* The transmit vector belongs to us too */
	qbus_reserve_vector(parent, qbus_dev->vector + 4);

	pr_info("dz: using irq rx %d, irq tx %d\n",
		qbus_vector_to_irq(parent, qbus_dev->vector),
		qbus_vector_to_irq(parent, qbus_dev->vector + 4));

	if (qbus_request_irq(parent, qbus_dev->vector, dz_interrupt_rx, 0,
			     "DZ-RX", lines[0]))
		panic("Unable to register DZ RX interrupt\n");
	if (qbus_request_irq(parent, qbus_dev->vector + 4, dz_interrupt_tx, 0,
			     "DZ-TX", lines[0]))
		panic("Unable to register DZ TX interrupt\n");

	/* enable scanning */
	dz_out(lines[0], DZ_CSR, DZ_MSE);

	return 0;
}
#endif /* CONFIG_QBUS */

#ifdef CONFIG_DZ_CONSOLE

static void dz_console_put_char(unsigned char ch)
{
	unsigned long flags;
	int loops = 2500;
	unsigned short tmp = ch;
	unsigned short tcr, mask;

	/*
	 * this code sends stuff out to serial device - spinning its wheels
	 * and waiting.
	 */

	/* force the issue - point it at lines[3] */
	dz_console = &multi[CONSOLE_LINE];

	local_irq_save(flags);

	mask = 1 << dz_console->line;
	tcr = dz_in(dz_console, DZ_TCR);	/* read the TX flag */
	dz_out(dz_console, DZ_TCR, mask);

	/* spin our wheels */
	while (((dz_in(dz_console, DZ_CSR) & DZ_TRDY) != DZ_TRDY) && loops--)
		;

	/* Actually transmit the character. */
	dz_out(dz_console, DZ_TDR, tmp);

	/* spin our wheels */
	while (((dz_in(dz_console, DZ_CSR) & DZ_TRDY) != DZ_TRDY) && loops--)
		;
	dz_out(dz_console, DZ_TCR, tcr);

	local_irq_restore(flags);
}

/*
 * -------------------------------------------------------------------
 * dz_console_print ()
 *
 * dz_console_print is registered for printk.
 * The console must be locked when we get here.
 * -------------------------------------------------------------------
 */
static void dz_console_print(struct console *cons, const char *str,
			     unsigned int count)
{
	while (count--) {
		if (*str == '\n')
			dz_console_put_char('\r');
		dz_console_put_char(*str++);
	}
}

static struct tty_driver *dz_console_device(struct console *c, int *index)
{
	*index = c->index;
	return serial_driver;
}

static int __init dz_console_setup(struct console *co, char *options)
{
	int baud = 9600;
	int bits = 8;
	int parity = 'n';
	int cflag = CREAD | HUPCL | CLOCAL;
	char *s;
	unsigned short mask, tmp;

	if (options) {
		baud = simple_strtoul(options, NULL, 10);
		s = options;
		while (*s >= '0' && *s <= '9')
			s++;
		if (*s)
			parity = *s++;
		if (*s)
			bits = *s - '0';
	}

	/*
	 * Now construct a cflag setting.
	 */
	switch (baud) {
	case 1200:
		cflag |= DZ_B1200;
		break;
	case 2400:
		cflag |= DZ_B2400;
		break;
	case 4800:
		cflag |= DZ_B4800;
		break;
	case 9600:
	default:
		cflag |= DZ_B9600;
		break;
	}
	switch (bits) {
	case 7:
		cflag |= DZ_CS7;
		break;
	default:
	case 8:
		cflag |= DZ_CS8;
		break;
	}
	switch (parity) {
	case 'o':
	case 'O':
		cflag |= DZ_PARODD;
		break;
	case 'e':
	case 'E':
		cflag |= DZ_PARENB;
		break;
	}
	co->cflag = cflag;

	/* FIXME: force to console line */
	dz_console = &multi[CONSOLE_LINE];
	dz_console->base = (unsigned long)dz11_addr;
	dz_console->line = CONSOLE_LINE;
	/* Only the VSBUS machines have a DZ console, and there the
	   registers are four bytes apart. */
	dz_console->reg_shift = DZ_VSBUS_REG_SHIFT;
	dz_console->is_console = 1;

	/* This line locks up Dave Airlie's VS3100m38 after HALT */
	/* dz_out(dz_console, DZ_CSR, DZ_CLR); */

	while (dz_in(dz_console, DZ_CSR) & DZ_CLR)
		;

	/* enable scanning */
	dz_out(dz_console, DZ_CSR, DZ_MSE);

	/* Set up flags... */
	dz_console->cflags = DZ_B9600 | DZ_CS8 | DZ_PARENB;
	dz_out(dz_console, DZ_LPR, dz_console->cflags);

	mask = 1 << dz_console->line;
	tmp = dz_in(dz_console, DZ_TCR);	/* read the TX flag */
	if (!(tmp & mask)) {
		tmp |= mask;			/* set the TX flag */
		dz_out(dz_console, DZ_TCR, tmp);
	}

	return 0;
}

static struct console dz_sercons = {
	.name		= "ttyS",
	.write		= dz_console_print,
	.device		= dz_console_device,
	.setup		= dz_console_setup,
	.flags		= CON_CONSDEV,
	.index		= CONSOLE_LINE,
};

void __init dz_serial_console_init(void)
{
	register_console(&dz_sercons);
}

#else /* !CONFIG_DZ_CONSOLE */

void dz_serial_console_init(void)
{
}

#endif /* CONFIG_DZ_CONSOLE */

#ifdef CONFIG_VSBUS
static struct vsbus_driver dz_driver = {
	.probe	= dz_probe,
	.drv	= {
		.name	 = "dz",
	},
};
#endif

#ifdef CONFIG_QBUS
static struct qbus_driver dz_qbus_driver = {
	.probe	= dz_qbus_probe,
	.drv	= {
		.name	 = "dz",
	},
};
#endif

static int __init dz_init_new(void)
{
	int retval = 0;

#ifdef CONFIG_VSBUS
	retval = vsbus_register_driver(&dz_driver);
	if (retval)
		return retval;
#endif

#ifdef CONFIG_QBUS
	/* The same chip sits on Q-bus cards on the MicroVAX family */
	retval = qbus_register_driver(&dz_qbus_driver);
#endif

	return retval;
}

module_init(dz_init_new);

MODULE_LICENSE("GPL");
