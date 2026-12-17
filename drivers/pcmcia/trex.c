// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Trex PCMCIA socket driver for NuBus PowerBooks.
 *
 * Copyright (C) 2003 Tony Lindgren <tony@@atomide.com>
 *
 * The Trex controller provides two PCMCIA sockets.  Each socket has a
 * static memory window; a bit in the socket configuration register
 * selects attribute memory instead of common memory.
 */

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irqdomain.h>
#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>
#include <pcmcia/ss.h>

#define DRV_NAME		"trex"
#define TREX_NUM_SOCKETS	2
#define TREX_CFG_STRIDE		16

#define TREX_REG_SOCKET_CONFIG	0x01
#define TREX_REG_POWER		0x02
#define TREX_REG_CARD_READY	0x03
#define TREX_REG_UNKNOWN4	0x04
#define TREX_REG_CARD_STATUS	0x05
#define TREX_REG_UNKNOWN7	0x07
#define TREX_REG_INT_STATUS	0x09

#define TREX_U1_ATTR_MEM	BIT(5)
#define TREX_U1_ATTR_MASK	(BIT(4) | BIT(3) | BIT(2) | BIT(0))
#define TREX_U2_PWR_EN		BIT(1)

#define TREX_CARD_STATUS_READY0		BIT(0)
#define TREX_CARD_STATUS_READY1		BIT(1)
#define TREX_CARD_STATUS_INSERTED2	BIT(2)
#define TREX_CARD_STATUS_INSERTED3	BIT(3)
#define TREX_CARD_STATUS_READY4		BIT(4)

#define TREX_INT_DETECT		BIT(2)

struct trex_socket {
	struct pcmcia_socket socket;
	struct trex_device *trex;
	void __iomem *cfg;
	phys_addr_t mem_base;
	spinlock_t lock;
	bool powered;
};

struct trex_device {
	struct device *dev;
	struct trex_socket sockets[TREX_NUM_SOCKETS];
	int irq;
};

static struct trex_socket *to_trex_socket(struct pcmcia_socket *sock)
{
	return container_of(sock, struct trex_socket, socket);
}

static inline bool trex_card_inserted(u8 status)
{
	return !(status & (TREX_CARD_STATUS_INSERTED2 |
			   TREX_CARD_STATUS_INSERTED3));
}

static inline bool trex_card_ready(u8 status)
{
	return ((status & TREX_CARD_STATUS_READY0) &&
		(status & TREX_CARD_STATUS_READY1)) ||
	       (status & TREX_CARD_STATUS_READY4);
}

static u_int trex_status_locked(struct trex_socket *skt)
{
	u8 card_status = readb(skt->cfg + TREX_REG_CARD_STATUS);
	u_int status = 0;

	if (skt->powered)
		status |= SS_POWERON;

	if (trex_card_inserted(card_status)) {
		status |= SS_DETECT;
		if (trex_card_ready(card_status)) {
			status |= SS_READY;
			if (skt->powered) {
				writeb(0xff, skt->cfg + TREX_REG_UNKNOWN7);
				writeb(0xff, skt->cfg + TREX_REG_CARD_READY);
				writeb(0xff, skt->cfg + TREX_REG_UNKNOWN4);
				writeb(0xff, skt->cfg + TREX_REG_CARD_STATUS);
			}
		}
	}

	return status;
}

static void trex_hw_off(struct trex_socket *skt)
{
	unsigned long flags;

	spin_lock_irqsave(&skt->lock, flags);
	/*
	 * Keep the socket controller and card-detect interrupt enabled
	 * while card power is off so hotplug events still reach us.
	 */
	writeb(TREX_U1_ATTR_MASK, skt->cfg + TREX_REG_SOCKET_CONFIG);
	writeb(0, skt->cfg + TREX_REG_POWER);
	skt->powered = false;
	spin_unlock_irqrestore(&skt->lock, flags);
}

static void trex_hw_on(struct trex_socket *skt)
{
	unsigned long flags;

	spin_lock_irqsave(&skt->lock, flags);
	writeb(TREX_U1_ATTR_MASK, skt->cfg + TREX_REG_SOCKET_CONFIG);
	udelay(1000);
	writeb(TREX_U2_PWR_EN, skt->cfg + TREX_REG_POWER);
	skt->powered = true;
	spin_unlock_irqrestore(&skt->lock, flags);

	/* Historical driver waited for card power and modems to settle. */
	msleep(1000);
}

static void trex_hw_disable(struct trex_socket *skt)
{
	writeb(0, skt->cfg + TREX_REG_SOCKET_CONFIG);
	writeb(0, skt->cfg + TREX_REG_POWER);
	writeb(0, skt->cfg + TREX_REG_UNKNOWN7);
	writeb(0, skt->cfg + TREX_REG_INT_STATUS);
	skt->powered = false;
}

static int trex_sock_init(struct pcmcia_socket *sock)
{
	return 0;
}

static int trex_sock_suspend(struct pcmcia_socket *sock)
{
	return 0;
}

static int trex_get_status(struct pcmcia_socket *sock, u_int *value)
{
	struct trex_socket *skt = to_trex_socket(sock);
	unsigned long flags;

	spin_lock_irqsave(&skt->lock, flags);
	*value = trex_status_locked(skt);
	spin_unlock_irqrestore(&skt->lock, flags);

	return 0;
}

static int trex_set_socket(struct pcmcia_socket *sock, socket_state_t *state)
{
	struct trex_socket *skt = to_trex_socket(sock);

	if (!state->Vcc) {
		if (skt->powered)
			trex_hw_off(skt);
	} else if (!skt->powered) {
		trex_hw_on(skt);
	}

	return 0;
}

static int trex_set_io_map(struct pcmcia_socket *sock, struct pccard_io_map *map)
{
	struct trex_socket *skt = to_trex_socket(sock);
	unsigned long flags;
	u8 config;

	spin_lock_irqsave(&skt->lock, flags);
	config = readb(skt->cfg + TREX_REG_SOCKET_CONFIG);
	config &= ~TREX_U1_ATTR_MEM;
	writeb(config, skt->cfg + TREX_REG_SOCKET_CONFIG);
	spin_unlock_irqrestore(&skt->lock, flags);

	return 0;
}

static int trex_set_mem_map(struct pcmcia_socket *sock,
			    struct pccard_mem_map *map)
{
	struct trex_socket *skt = to_trex_socket(sock);
	unsigned long flags;
	u8 config;

	spin_lock_irqsave(&skt->lock, flags);
	config = readb(skt->cfg + TREX_REG_SOCKET_CONFIG);
	if (map->flags & MAP_ATTRIB)
		config |= TREX_U1_ATTR_MEM;
	else
		config &= ~TREX_U1_ATTR_MEM;
	writeb(config, skt->cfg + TREX_REG_SOCKET_CONFIG);
	spin_unlock_irqrestore(&skt->lock, flags);

	/* Attribute and common memory share the same socket window. */
	map->static_start = skt->mem_base + map->card_start;

	return 0;
}

static struct pccard_operations trex_ops = {
	.init		= trex_sock_init,
	.suspend	= trex_sock_suspend,
	.get_status	= trex_get_status,
	.set_socket	= trex_set_socket,
	.set_io_map	= trex_set_io_map,
	.set_mem_map	= trex_set_mem_map,
};

static irqreturn_t trex_interrupt(int irq, void *dev_id)
{
	struct trex_device *tr = dev_id;
	irqreturn_t ret = IRQ_NONE;
	int i;

	for (i = 0; i < TREX_NUM_SOCKETS; i++) {
		struct trex_socket *skt = &tr->sockets[i];
		unsigned long flags;
		u8 status;

		spin_lock_irqsave(&skt->lock, flags);
		status = readb(skt->cfg + TREX_REG_INT_STATUS);
		writeb(0, skt->cfg + TREX_REG_INT_STATUS);
		writeb(0, skt->cfg + TREX_REG_UNKNOWN7);

		/* The IRQ is shared with card drivers; ignore their 0x0/0x10. */
		if (status != 0 && status != 0x10) {
			ret = IRQ_HANDLED;
			trex_status_locked(skt);
			if (status & TREX_INT_DETECT) {
				spin_unlock_irqrestore(&skt->lock, flags);
				pcmcia_parse_events(&skt->socket, SS_DETECT);
				continue;
			}
		}
		spin_unlock_irqrestore(&skt->lock, flags);
	}

	return ret;
}

static int trex_probe(struct platform_device *pdev)
{
	struct trex_device *tr;
	struct resource *res;
	void __iomem *cfg;
	int irq;
	int i, ret;

	tr = devm_kzalloc(&pdev->dev, sizeof(*tr), GFP_KERNEL);
	if (!tr)
		return -ENOMEM;
	tr->dev = &pdev->dev;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -EINVAL;

	cfg = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(cfg))
		return PTR_ERR(cfg);

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;
	tr->irq = irq;

	for (i = 0; i < TREX_NUM_SOCKETS; i++) {
		struct trex_socket *skt = &tr->sockets[i];
		struct resource *mem_res;
		struct resource *io_res;
		void __iomem *io;

		mem_res = platform_get_resource(pdev, IORESOURCE_MEM, 1 + 2 * i);
		io_res = platform_get_resource(pdev, IORESOURCE_MEM, 2 + 2 * i);
		if (!mem_res || !io_res)
			return -EINVAL;

		io = devm_ioremap_resource(&pdev->dev, io_res);
		if (IS_ERR(io))
			return PTR_ERR(io);

		skt->trex = tr;
		skt->cfg = cfg + i * TREX_CFG_STRIDE;
		skt->mem_base = mem_res->start;
		spin_lock_init(&skt->lock);

		writeb(TREX_U1_ATTR_MASK, skt->cfg + TREX_REG_SOCKET_CONFIG);
		writeb(0, skt->cfg + TREX_REG_POWER);
		writeb(0, skt->cfg + TREX_REG_UNKNOWN7);
		writeb(0, skt->cfg + TREX_REG_INT_STATUS);
		skt->powered = false;

		skt->socket.owner = THIS_MODULE;
		skt->socket.dev.parent = &pdev->dev;
		skt->socket.ops = &trex_ops;
		skt->socket.resource_ops = &pccard_static_ops;
		skt->socket.features = SS_CAP_PAGE_REGS | SS_CAP_PCCARD |
					SS_CAP_STATIC_MAP | SS_CAP_MEM_ALIGN;
		skt->socket.map_size = PAGE_SIZE;
		skt->socket.io_offset = (u_int)(unsigned long)io;
		skt->socket.pci_irq = irq;
	}

	ret = request_irq(irq, trex_interrupt, IRQF_SHARED, DRV_NAME, tr);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, tr);

	for (i = 0; i < TREX_NUM_SOCKETS; i++) {
		ret = pcmcia_register_socket(&tr->sockets[i].socket);
		if (ret) {
			free_irq(irq, tr);
			while (--i >= 0)
				pcmcia_unregister_socket(&tr->sockets[i].socket);
			trex_hw_disable(&tr->sockets[0]);
			trex_hw_disable(&tr->sockets[1]);
			return ret;
		}
	}

	dev_info(&pdev->dev, "Trex PCMCIA bridge, %d sockets, IRQ %d\n",
		 TREX_NUM_SOCKETS, irq);

	return 0;
}

static void trex_remove(struct platform_device *pdev)
{
	struct trex_device *tr = platform_get_drvdata(pdev);
	int i;

	free_irq(tr->irq, tr);
	for (i = TREX_NUM_SOCKETS - 1; i >= 0; i--)
		pcmcia_unregister_socket(&tr->sockets[i].socket);
	for (i = 0; i < TREX_NUM_SOCKETS; i++)
		trex_hw_disable(&tr->sockets[i]);
}

static struct platform_driver trex_driver = {
	.probe		= trex_probe,
	.remove		= trex_remove,
	.driver		= {
		.name	= DRV_NAME,
	},
};

static struct platform_device *trex_pdev;

static int __init trex_init(void)
{
	struct platform_device_info pdevinfo = { };
	struct device_node *np;
	struct resource res[6] = { };
	unsigned int nres = 0;
	unsigned int irq;
	int i, ret;

	np = of_find_node_by_name(NULL, "trex");
	if (!np)
		return -ENODEV;

	for (i = 0; i < 5; i++) {
		ret = of_address_to_resource(np, i, &res[nres]);
		if (ret)
			goto err_put;
		nres++;
	}

	if (!irq_get_default_host()) {
		ret = -ENODEV;
		goto err_put;
	}

	irq = irq_of_parse_and_map(np, 0);
	if (!irq) {
		ret = -ENODEV;
		goto err_put;
	}

	res[nres].start = irq;
	res[nres].end = irq;
	res[nres].flags = IORESOURCE_IRQ;
	nres++;

	pdevinfo.name = DRV_NAME;
	pdevinfo.id = PLATFORM_DEVID_NONE;
	pdevinfo.fwnode = of_fwnode_handle(np);
	pdevinfo.res = res;
	pdevinfo.num_res = nres;

	trex_pdev = platform_device_register_full(&pdevinfo);
	if (IS_ERR(trex_pdev)) {
		ret = PTR_ERR(trex_pdev);
		trex_pdev = NULL;
		goto err_put;
	}

	of_node_put(np);

	ret = platform_driver_register(&trex_driver);
	if (ret) {
		platform_device_unregister(trex_pdev);
		trex_pdev = NULL;
	}

	return ret;

err_put:
	of_node_put(np);
	return ret;
}

static void __exit trex_exit(void)
{
	platform_driver_unregister(&trex_driver);
	if (trex_pdev) {
		platform_device_unregister(trex_pdev);
		trex_pdev = NULL;
	}
}

module_init(trex_init);
module_exit(trex_exit);

MODULE_AUTHOR("Tony Lindgren <tony@@atomide.com>");
MODULE_DESCRIPTION("Trex PCMCIA socket driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:" DRV_NAME);
