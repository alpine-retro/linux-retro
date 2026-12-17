// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Hitachi HD64465 companion chip support (PERSONA HPW-650PA).
 *
 * Ported from the historical linux-hpc tree (arch/sh/cchips/hd6446x/hd64465/
 * setup.c, io.c, gpio.c): Copyright (C) 2000 PocketPenguins Inc.,
 * author Greg Banks <gbanks@pocketpenguins.com>.
 *
 * The chip multiplexes 16 interrupt sources onto one parent IRQ.  This port
 * uses a linear irqdomain and struct irq_chip instead of the old global
 * irq_desc[] manipulation.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/interrupt.h>
#include <linux/slab.h>
#include <linux/ioport.h>

#include <asm/hd64465/hd64465.h>
#include <asm/hd64465/io.h>
#include <asm/hd64465/gpio.h>

#define DRV_NAME "hd64465"

static void __iomem *hd64465_base;
static struct irq_domain *hd64465_domain;
static int hd64465_virq[HD64465_IRQ_NUM];

struct hd64465_demux {
	int (*fn)(unsigned int irq, void *dev);
	void *dev;
};
static struct hd64465_demux hd64465_demux[HD64465_IRQ_NUM];

void __iomem *hd64465_get_base(void)
{
	return hd64465_base;
}
EXPORT_SYMBOL_GPL(hd64465_get_base);

int hd64465_get_irq(unsigned int hwirq)
{
	if (hwirq >= HD64465_IRQ_NUM)
		return 0;
	return hd64465_virq[hwirq];
}
EXPORT_SYMBOL_GPL(hd64465_get_irq);

void hd64465_register_irq_demux(unsigned int irq,
				int (*demux)(unsigned int irq, void *dev),
				void *dev)
{
	unsigned int hw = irq - HD64465_IRQ_BASE;

	if (hw < HD64465_IRQ_NUM) {
		hd64465_demux[hw].fn = demux;
		hd64465_demux[hw].dev = dev;
	}
}
EXPORT_SYMBOL_GPL(hd64465_register_irq_demux);

void hd64465_unregister_irq_demux(unsigned int irq)
{
	unsigned int hw = irq - HD64465_IRQ_BASE;

	if (hw < HD64465_IRQ_NUM)
		hd64465_demux[hw].fn = NULL;
}
EXPORT_SYMBOL_GPL(hd64465_unregister_irq_demux);

static void hd64465_irq_mask(struct irq_data *d)
{
	u16 nimr = hd64465_readw(HD64465_REG_NIMR);

	nimr |= BIT(irqd_to_hwirq(d));
	hd64465_writew(nimr, HD64465_REG_NIMR);
}

static void hd64465_irq_unmask(struct irq_data *d)
{
	u16 nimr = hd64465_readw(HD64465_REG_NIMR);

	nimr &= ~BIT(irqd_to_hwirq(d));
	hd64465_writew(nimr, HD64465_REG_NIMR);
}

static void hd64465_irq_ack(struct irq_data *d)
{
	/* NIRR is read-only and cleared by the device; nothing to do here. */
}

static struct irq_chip hd64465_irq_chip = {
	.name		= "HD64465",
	.irq_mask	= hd64465_irq_mask,
	.irq_unmask	= hd64465_irq_unmask,
	.irq_ack	= hd64465_irq_ack,
};

static int hd64465_irq_map(struct irq_domain *domain, unsigned int virq,
			   irq_hw_number_t hwirq)
{
	irq_set_chip_and_handler(virq, &hd64465_irq_chip, handle_level_irq);
	return 0;
}

static const struct irq_domain_ops hd64465_irq_domain_ops = {
	.map	= hd64465_irq_map,
};

static void hd64465_irq_handler(struct irq_desc *desc)
{
	unsigned int hw;
	unsigned long nirr;

	nirr = hd64465_readw(HD64465_REG_NIRR) &
	       ~hd64465_readw(HD64465_REG_NIMR);

	for_each_set_bit(hw, &nirr, HD64465_IRQ_NUM) {
		if (hd64465_demux[hw].fn) {
			int virq = hd64465_demux[hw].fn(HD64465_IRQ_BASE + hw,
							hd64465_demux[hw].dev);
			if (virq > 0)
				generic_handle_irq(virq);
		} else {
			generic_handle_irq(hd64465_virq[hw]);
		}
	}
}

/* GPIO support ----------------------------------------------------------- */

#define GPIO_CR(port)	(HD64465_REG_GPACR + ((port) << 1))
#define GPIO_DR(port)	(HD64465_REG_GPADR + ((port) << 1))
#define GPIO_ICR(port)	(HD64465_REG_GPAICR + ((port) << 1))
#define GPIO_ISR(port)	(HD64465_REG_GPAISR + ((port) << 1))
#define GPIO_NPORTS	5

#define PORTOF(portpin)	(((portpin) >> 3) & 0x7)
#define PINOF(portpin)	((portpin) & 0x7)

static struct {
	void (*func)(int portpin, void *dev);
	void *dev;
} hd64465_gpio_handlers[GPIO_NPORTS * 8];

void hd64465_gpio_configure(int portpin, int direction)
{
	unsigned int shift = PINOF(portpin) << 1;
	u16 cr = hd64465_readw(GPIO_CR(PORTOF(portpin)));

	cr &= ~(3 << shift);
	cr |= direction << shift;
	hd64465_writew(cr, GPIO_CR(PORTOF(portpin)));
}
EXPORT_SYMBOL_GPL(hd64465_gpio_configure);

void hd64465_gpio_set_pin(int portpin, unsigned int value)
{
	u16 d = hd64465_readw(GPIO_DR(PORTOF(portpin)));
	u16 mask = BIT(PINOF(portpin));

	if (value)
		d |= mask;
	else
		d &= ~mask;
	hd64465_writew(d, GPIO_DR(PORTOF(portpin)));
}
EXPORT_SYMBOL_GPL(hd64465_gpio_set_pin);

unsigned int hd64465_gpio_get_pin(int portpin)
{
	return hd64465_readw(GPIO_DR(PORTOF(portpin))) & BIT(PINOF(portpin));
}
EXPORT_SYMBOL_GPL(hd64465_gpio_get_pin);

void hd64465_gpio_set_port(int port, unsigned int value)
{
	hd64465_writew(value, GPIO_DR(port));
}
EXPORT_SYMBOL_GPL(hd64465_gpio_set_port);

unsigned int hd64465_gpio_get_port(int port)
{
	return hd64465_readw(GPIO_DR(port));
}
EXPORT_SYMBOL_GPL(hd64465_gpio_get_port);

static irqreturn_t hd64465_gpio_interrupt(int irq, void *dev_id)
{
	unsigned int port, pin;

	for (port = 0; port < GPIO_NPORTS; port++) {
		unsigned long isr = hd64465_readw(GPIO_ISR(port));

		for_each_set_bit(pin, &isr, 8) {
			int portpin = (port << 3) | pin;

			if (hd64465_gpio_handlers[portpin].func)
				hd64465_gpio_handlers[portpin].func(
					portpin, hd64465_gpio_handlers[portpin].dev);
			else
				pr_notice("HD64465 GPIO: unhandled pin %c%d\n",
					  'A' + port, pin);
		}
		/* The hardware clears ISR bits by writing 1s back. */
		hd64465_writew(isr, GPIO_ISR(port));
	}
	return IRQ_HANDLED;
}

void hd64465_gpio_register_irq(int portpin, int mode,
			       void (*handler)(int portpin, void *dev), void *dev)
{
	unsigned int port = PORTOF(portpin), pin = PINOF(portpin);
	u16 icr = hd64465_readw(GPIO_ICR(port));
	u16 mask = BIT(pin);

	hd64465_gpio_handlers[portpin].func = handler;
	hd64465_gpio_handlers[portpin].dev = dev;

	icr &= ~mask;
	if (mode == HD64465_GPIO_RISING)
		icr |= mask;
	hd64465_writew(icr, GPIO_ICR(port));
}
EXPORT_SYMBOL_GPL(hd64465_gpio_register_irq);

void hd64465_gpio_unregister_irq(int portpin)
{
	hd64465_gpio_handlers[portpin].func = NULL;
}
EXPORT_SYMBOL_GPL(hd64465_gpio_unregister_irq);

/* Virtual-port mapping helper (kept for API compatibility with the
 * historical hd64465 port; all registers live in the single mapped region).
 */
void hd64465_port_map(unsigned short baseport, unsigned int nports,
		      unsigned long addr, unsigned char shift)
{
	/* All HD64465 register windows live in the single ioremap'd region;
	 * no extra mapping is needed.
	 */
}
EXPORT_SYMBOL_GPL(hd64465_port_map);

void hd64465_port_unmap(unsigned short baseport, unsigned int nports)
{
}
EXPORT_SYMBOL_GPL(hd64465_port_unmap);

static int __init hd64465_init(void)
{
	u16 rev;
	int ret;

	hd64465_base = ioremap(CONFIG_HD64465_IOBASE, 0x4000);
	if (!hd64465_base) {
		pr_err("HD64465: failed to ioremap 0x%x\n",
		       (unsigned int)CONFIG_HD64465_IOBASE);
		return -ENOMEM;
	}

	if (hd64465_readw(HD64465_REG_SDID) != HD64465_SDID) {
		pr_warn("HD64465: SDID mismatch at 0x%x (assuming present)\n",
			(unsigned int)CONFIG_HD64465_IOBASE);
	}

	rev = hd64465_readw(HD64465_REG_SRR);

	/* Disable all sources, release standby for PCMCIA sockets. */
	hd64465_writew(0xffff, HD64465_REG_NIMR);
	hd64465_writew(hd64465_readw(HD64465_REG_SMSCR) &
		       ~(HD64465_SMSCR_PC0ST | HD64465_SMSCR_PC1ST),
		       HD64465_REG_SMSCR);

	hd64465_domain = irq_domain_create_linear(
		irq_domain_alloc_named_fwnode(DRV_NAME), HD64465_IRQ_NUM,
		&hd64465_irq_domain_ops, NULL);
	if (!hd64465_domain) {
		ret = -ENOMEM;
		goto err_iounmap;
	}

	for (ret = 0; ret < HD64465_IRQ_NUM; ret++)
		hd64465_virq[ret] = irq_create_mapping(hd64465_domain, ret);

	irq_set_chained_handler_and_data(CONFIG_HD64465_IRQ,
					 hd64465_irq_handler, NULL);
	irq_set_irq_type(CONFIG_HD64465_IRQ, IRQ_TYPE_LEVEL_LOW);

	ret = request_irq(HD64465_IRQ_GPIO, hd64465_gpio_interrupt,
			  IRQF_SHARED, "hd64465-gpio", hd64465_base);
	if (ret)
		pr_warn("HD64465: GPIO IRQ request failed (%d)\n", ret);

	pr_info("HD64465: rev %04x, %d IRQs on parent %d\n",
		rev, HD64465_IRQ_NUM, CONFIG_HD64465_IRQ);
	return 0;

err_iounmap:
	iounmap(hd64465_base);
	hd64465_base = NULL;
	return ret;
}

static void __exit hd64465_exit(void)
{
	free_irq(HD64465_IRQ_GPIO, hd64465_base);
	irq_set_chained_handler_and_data(CONFIG_HD64465_IRQ, NULL, NULL);
	irq_domain_remove(hd64465_domain);
	iounmap(hd64465_base);
	hd64465_base = NULL;
}

module_init(hd64465_init);
module_exit(hd64465_exit);

MODULE_AUTHOR("Greg Banks (historical); port by CodeBuddy");
MODULE_DESCRIPTION("Hitachi HD64465 companion chip support");
MODULE_LICENSE("GPL");
