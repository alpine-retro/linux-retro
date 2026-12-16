// SPDX-License-Identifier: GPL-2.0
/*
 * The machine console as a real tty.
 *
 * Up to now the only way to get characters out of the kernel was the early
 * printk console in early_printk.c, which writes through mv->post_vm_putchar
 * but is not a tty, so /dev/console had nothing to bind to and user space
 * writes went to dummycon.  This registers a tty driver plus a console that
 * hands that driver to /dev/console, so both kernel messages and user writes
 * end up on the same hardware.
 */

#include <linux/console.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/tty.h>
#include <linux/tty_driver.h>
#include <linux/tty_port.h>
#include <linux/tty_flip.h>
#include <linux/jiffies.h>

#include <asm/mv.h>
#include <asm/mtpr.h>

/* in early_printk.c */
extern void disable_early_printk(void);

static struct tty_driver *vaxcons_driver;
static struct tty_port vaxcons_port;
static struct timer_list vaxcons_timer;

/*
 * The tty layer has already expanded newlines (OPOST/ONLCR) by the time it
 * reaches vaxcons_write(), so that path writes the bytes as they are.  Only
 * printk() output arrives uncooked and needs a CR of its own.
 */
static void vaxcons_put_raw(const char *s, unsigned int count)
{
	while (count--)
		mv->post_vm_putchar(*s++);
}

static void vaxcons_put_console(const char *s, unsigned int count)
{
	while (count--) {
		if (*s == '\n')
			mv->post_vm_putchar('\r');
		mv->post_vm_putchar(*s++);
	}
}

/* tty side */

static int vaxcons_open(struct tty_struct *tty, struct file *filp)
{
	return tty_port_open(&vaxcons_port, tty, filp);
}

static void vaxcons_close(struct tty_struct *tty, struct file *filp)
{
	tty_port_close(&vaxcons_port, tty, filp);
}

static void vaxcons_hangup(struct tty_struct *tty)
{
	tty_port_hangup(&vaxcons_port);
}

static ssize_t vaxcons_write(struct tty_struct *tty, const u8 *buf,
			     size_t count)
{
	vaxcons_put_raw(buf, count);
	return count;
}

static unsigned int vaxcons_write_room(struct tty_struct *tty)
{
	return 4096;
}

static const struct tty_operations vaxcons_ops = {
	.open		= vaxcons_open,
	.close		= vaxcons_close,
	.hangup		= vaxcons_hangup,
	.write		= vaxcons_write,
	.write_room	= vaxcons_write_room,
};

static bool vaxcons_carrier_raised(struct tty_port *port)
{
	return true;
}

static const struct tty_port_operations vaxcons_port_ops = {
	.carrier_raised	= vaxcons_carrier_raised,
};

/*
 * The console receiver has no interrupt we can use here, so poll it.  The
 * hardware clears the ready bit when RXDB is read, which makes this a
 * straightforward "read one character if there is one" loop.
 */
static void vaxcons_poll(struct timer_list *t)
{
	if (vaxcons_port.tty) {
		unsigned long csr = __mfpr(PR_RXCS);

		if (csr & PR_RXCS_READY) {
			unsigned char ch = __mfpr(PR_RXDB) & 0xff;

			tty_insert_flip_char(&vaxcons_port, ch, TTY_NORMAL);
			tty_flip_buffer_push(&vaxcons_port);
		}
	}

	mod_timer(&vaxcons_timer, jiffies + msecs_to_jiffies(10));
}

/* console side */

static void vaxcons_console_write(struct console *con, const char *s,
				  unsigned int count)
{
	vaxcons_put_console(s, count);
}

static struct tty_driver *vaxcons_console_device(struct console *con,
						 int *index)
{
	*index = 0;
	return vaxcons_driver;
}

static struct console vaxcons_console = {
	.name	= "vaxcons",
	.write	= vaxcons_console_write,
	.device	= vaxcons_console_device,
	.flags	= 0,			/* the early console did the stdout dump */
};

static int __init vaxcons_init(void)
{
	struct tty_driver *driver;
	int ret;

	if (!mv || !mv->post_vm_putchar)
		return -ENODEV;

	/*
	 * The 4xx machines have no console serial line in the CPU: their
	 * console is line 3 of the DZ chip, which the DZ driver registers
	 * from the machine's post_vm_init() when CONFIG_DZ_CONSOLE is set.
	 * Reading RXCS there would be a reserved instruction fault, and a
	 * second console would print everything twice, so leave both the
	 * output and /dev/console to the DZ driver.
	 */
	if (IS_ENABLED(CONFIG_DZ_CONSOLE) && !mv->has_console_uart) {
		disable_early_printk();
		return -ENODEV;
	}

	driver = tty_alloc_driver(1,
			TTY_DRIVER_RESET_TERMIOS | TTY_DRIVER_REAL_RAW |
			TTY_DRIVER_UNNUMBERED_NODE);
	if (IS_ERR(driver))
		return PTR_ERR(driver);

	tty_port_init(&vaxcons_port);
	vaxcons_port.ops = &vaxcons_port_ops;

	driver->driver_name = "vaxcons";
	driver->name = "ttyV";
	driver->type = TTY_DRIVER_TYPE_CONSOLE;
	driver->init_termios = tty_std_termios;
	driver->init_termios.c_oflag = OPOST | ONLCR;
	tty_set_operations(driver, &vaxcons_ops);
	tty_port_link_device(&vaxcons_port, driver, 0);

	ret = tty_register_driver(driver);
	if (ret) {
		tty_driver_kref_put(driver);
		tty_port_destroy(&vaxcons_port);
		return ret;
	}

	vaxcons_driver = driver;

	/* Start looking for keyboard input. */
	timer_setup(&vaxcons_timer, vaxcons_poll, 0);
	mod_timer(&vaxcons_timer, jiffies + msecs_to_jiffies(10));

	/*
	 * One console on the wire is enough: hand stdout over instead of
	 * printing every message twice.
	 */
	disable_early_printk();
	register_console(&vaxcons_console);

	return 0;
}
device_initcall(vaxcons_init);
