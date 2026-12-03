// SPDX-License-Identifier: GPL-2.0-only
/*
 * NEC PC-9800 C-Bus NE2000-compatible Ethernet driver
 *
 * The C-Bus Ethernet adapters use their own register layouts: the
 * DP8390 register file, the remote-DMA data port and the reset latch
 * are not mapped at the ISA NE2000 offsets.  Each supported board is
 * described by an offset table which EI_SHIFT() feeds to the common
 * 8390 PIO core.
 *
 * Keep the generic ISA NE2000 driver free of PC-98 conditionals and
 * compile the common 8390 core into this driver, in the same way as
 * mac8390 and ax88796 do for their non-ISA register mappings.
 *
 * Based on ne2k_cbus.c from the Linux/98 project:
 *   Copyright (C) 1998, 1999 KITAGAWA Takurou
 *   Copyright (C) 2003 Osamu Tomita
 */

#include <linux/delay.h>
#include <linux/etherdevice.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/string.h>

#include <asm/io.h>

#define DRV_NAME	"ne2k-cbus"

#define NE2K_CBUS_HARDWARE_TYPE_MASK	0xff

/* 0 is reserved for auto-detection. */
#define NE2K_CBUS_HARDWARE_TYPE_ATLA98		1
#define NE2K_CBUS_HARDWARE_TYPE_BDN		2
#define NE2K_CBUS_HARDWARE_TYPE_EGY98		3
#define NE2K_CBUS_HARDWARE_TYPE_LGY98		4
#define NE2K_CBUS_HARDWARE_TYPE_ICM		5
#define NE2K_CBUS_HARDWARE_TYPE_NE2K		7
#define NE2K_CBUS_HARDWARE_TYPE_NEC108		8
#define NE2K_CBUS_HARDWARE_TYPE_IOLA98		9
#define NE2K_CBUS_HARDWARE_TYPE_CNET98EL	11

struct ne2k_cbus_offsetinfo {
	u16 skip;
	u16 offset8;	/* registers 0x8 - 0xf */
	u16 offset10;	/* data port, used as reg_offset[16] */
	u16 offset1f;	/* reset latch, used as reg_offset[17] */
};

struct ne2k_cbus_region {
	u16 start;
	u16 range;
};

struct ne2k_cbus_hwinfo {
	u16 hwtype;
	const char *hwident;
	const u16 *portlist;
	const struct ne2k_cbus_offsetinfo *offsetinfo;
	const struct ne2k_cbus_region *regionlist;
};

static const u16 atla98_portlist[] = {
	0x00d0, 0
};

static const struct ne2k_cbus_offsetinfo ne2k_offsetinfo = {
	0x01, 0x08, 0x10, 0x1f
};

static const struct ne2k_cbus_region ne2k_regionlist[] = {
	{ 0x0000, 32 }, { 0x0000, 0 }
};

static const u16 bdn_portlist[] = {
	0x00d0, 0
};

static const struct ne2k_cbus_offsetinfo bdn_offsetinfo = {
	/* Taken from NetBSD/pc98 if_ne_isa.c. */
	0x1000, 0x8000, 0x100, 0x7f00
};

static const struct ne2k_cbus_region bdn_regionlist[] = {
	{ 0x0000, 1 }, { 0x1000, 1 }, { 0x2000, 1 }, { 0x3000, 1 },
	{ 0x4000, 1 }, { 0x5000, 1 }, { 0x6000, 1 }, { 0x7000, 1 },
	{ 0x8000, 1 }, { 0x9000, 1 }, { 0xa000, 1 }, { 0xb000, 1 },
	{ 0xc000, 1 }, { 0xd000, 1 }, { 0xe000, 1 }, { 0xf000, 1 },
	{ 0x0100, 1 }, { 0x7f00, 1 }, { 0x0000, 0 }
};

static const u16 egy98_portlist[] = {
	0x00d0, 0
};

static const struct ne2k_cbus_offsetinfo egy98_offsetinfo = {
	0x02, 0x100, 0x200, 0x300
};

static const struct ne2k_cbus_region egy98_regionlist[] = {
	{ 0x0000, 1 }, { 0x0002, 1 }, { 0x0004, 1 }, { 0x0006, 1 },
	{ 0x0008, 1 }, { 0x000a, 1 }, { 0x000c, 1 }, { 0x000e, 1 },
	{ 0x0100, 1 }, { 0x0102, 1 }, { 0x0104, 1 }, { 0x0106, 1 },
	{ 0x0108, 1 }, { 0x010a, 1 }, { 0x010c, 1 }, { 0x010e, 1 },
	{ 0x0200, 1 }, { 0x0300, 1 }, { 0x0000, 0 }
};

static const u16 lgy98_portlist[] = {
	0x00d0, 0x10d0, 0x20d0, 0x30d0,
	0x40d0, 0x50d0, 0x60d0, 0x70d0, 0
};

static const struct ne2k_cbus_offsetinfo lgy98_offsetinfo = {
	0x01, 0x08, 0x200, 0x300
};

static const struct ne2k_cbus_region lgy98_regionlist[] = {
	{ 0x0000, 16 }, { 0x0200, 1 }, { 0x0300, 1 }, { 0x0000, 0 }
};

static const u16 icm_portlist[] = {
	0x56d0,	/* ICM */
	0x46d0, 0x66d0, 0x76d0, 0x86d0, 0x96d0, 0xa6d0, 0xb6d0, 0xc6d0,
	0
};

static const struct ne2k_cbus_offsetinfo icm_offsetinfo = {
	0x01, 0x08, 0x100, 0x10f
};

static const struct ne2k_cbus_region icm_regionlist[] = {
	{ 0x0000, 16 }, { 0x0100, 16 }, { 0x0000, 0 }
};

static const u16 ne2k_portlist[] = {
	0x00d0, 0x0300, 0x0280, 0x0320, 0x0340, 0x0360, 0x0380, 0
};

static const u16 nec108_portlist[] = {
	0x0770, 0x2770, 0x4770, 0x6770, 0
};

static const struct ne2k_cbus_offsetinfo nec108_offsetinfo = {
	0x02, 0x1000, 0x888, 0x88a
};

static const struct ne2k_cbus_region nec108_regionlist[] = {
	{ 0x0000, 1 }, { 0x0002, 1 }, { 0x0004, 1 }, { 0x0006, 1 },
	{ 0x0008, 1 }, { 0x000a, 1 }, { 0x000c, 1 }, { 0x000e, 1 },
	{ 0x1000, 1 }, { 0x1002, 1 }, { 0x1004, 1 }, { 0x1006, 1 },
	{ 0x1008, 1 }, { 0x100a, 1 }, { 0x100c, 1 }, { 0x100e, 1 },
	{ 0x0888, 1 }, { 0x088a, 1 }, { 0x088c, 1 }, { 0x088e, 1 },
	{ 0x0000, 0 }
};

static const u16 iola98_portlist[] = {
	0x00d0, 0x00d2, 0x00d4, 0x00d6,
	0x00d8, 0x00da, 0x00dc, 0x00de, 0
};

static const struct ne2k_cbus_offsetinfo iola98_offsetinfo = {
	0x1000, 0x8000, 0x100, 0xf100
};

static const struct ne2k_cbus_region iola98_regionlist[] = {
	{ 0x0000, 1 }, { 0x1000, 1 }, { 0x2000, 1 }, { 0x3000, 1 },
	{ 0x4000, 1 }, { 0x5000, 1 }, { 0x6000, 1 }, { 0x7000, 1 },
	{ 0x8000, 1 }, { 0x9000, 1 }, { 0xa000, 1 }, { 0xb000, 1 },
	{ 0xc000, 1 }, { 0xd000, 1 }, { 0xe000, 1 }, { 0xf000, 1 },
	{ 0x0100, 1 }, { 0xf100, 1 }, { 0x0000, 0 }
};

static const u16 cnet98el_portlist[] = {
	0x03d0, 0x13d0, 0x23d0, 0x33d0,
	0x43d0, 0x53d0, 0x60d0, 0x70d0, 0
};

static const struct ne2k_cbus_offsetinfo cnet98el_offsetinfo = {
	0x01, 0x08, 0x40e, 0x400
};

static const struct ne2k_cbus_region cnet98el_regionlist[] = {
	{ 0x0000, 16 }, { 0x0400, 16 }, { 0x0000, 0 }
};

/*
 * LGY98 must be probed before EGY98, otherwise some systems hang.
 */
static const struct ne2k_cbus_hwinfo ne2k_cbus_hwinfo_list[] = {
	{
		NE2K_CBUS_HARDWARE_TYPE_ATLA98, "LA-98-T",
		atla98_portlist, &ne2k_offsetinfo, ne2k_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_BDN, "LD-BDN[123]A",
		bdn_portlist, &bdn_offsetinfo, bdn_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_ICM, "IF-27xxET",
		icm_portlist, &icm_offsetinfo, icm_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_NE2K, "NE2000 compat.",
		ne2k_portlist, &ne2k_offsetinfo, ne2k_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_NEC108, "PC-9801-108",
		nec108_portlist, &nec108_offsetinfo, nec108_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_IOLA98, "LA-98",
		iola98_portlist, &iola98_offsetinfo, iola98_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_CNET98EL, "C-NET(98)E/L",
		cnet98el_portlist, &cnet98el_offsetinfo, cnet98el_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_LGY98, "LGY-98",
		lgy98_portlist, &lgy98_offsetinfo, lgy98_regionlist
	},
	{
		NE2K_CBUS_HARDWARE_TYPE_EGY98, "EGY-98",
		egy98_portlist, &egy98_offsetinfo, egy98_regionlist
	},
	{ 0, "unsupported hardware", NULL, NULL, NULL }
};

#define NE_BASE		(dev->base_addr)
#define NE_CMD		EI_SHIFT(0x00)
#define NE_DATAPORT	EI_SHIFT(0x10)
#define NE_RESET	EI_SHIFT(0x11)

#define NESM_START_PG	0x40	/* First page of TX buffer */
#define NESM_STOP_PG	0x80	/* Last page +1 of RX ring */

#define CNET98EL_START_PG	0x00
#define CNET98EL_STOP_PG	0x40

#define ei_inb(_p)		inb(_p)
#define ei_outb(_v, _p)		outb(_v, _p)
#define ei_inb_p(_p)		inb_p(_p)
#define ei_outb_p(_v, _p)	outb_p(_v, _p)

/* Map the DP8390 registers through the per-board offset table. */
#define EI_SHIFT(x)	(ei_local->reg_offset[(x)])

#include "8390.h"

static const char version[] = "ne2k-cbus.c:v1.0";

struct ne2k_cbus_priv {
	struct ei_device ei;
	const struct ne2k_cbus_hwinfo *hw;
	u32 reg_offset[18];
};

static int io = -1;
static int irq = -1;
static int bad;
static int hwtype;
static struct net_device *ne2k_cbus_dev;

module_param_hw(io, int, ioport, 0444);
MODULE_PARM_DESC(io, "I/O base address (default: auto-probe)");
module_param_hw(irq, int, irq, 0444);
MODULE_PARM_DESC(irq, "IRQ number (default: auto-detect)");
module_param(bad, int, 0444);
MODULE_PARM_DESC(bad, "Accept a card with a bad signature (0xbad)");
module_param(hwtype, int, 0444);
MODULE_PARM_DESC(hwtype, "C-Bus board type (default: auto-detect)");

#define ____alloc_ei_netdev ne2k_cbus_alloc_ei_netdev
#include "lib8390.c"

static const struct net_device_ops ne2k_cbus_netdev_ops = {
	.ndo_open		= __ei_open,
	.ndo_stop		= __ei_close,
	.ndo_start_xmit		= __ei_start_xmit,
	.ndo_tx_timeout		= __ei_tx_timeout,
	.ndo_get_stats		= __ei_get_stats,
	.ndo_set_rx_mode	= __ei_set_multicast_list,
	.ndo_validate_addr	= eth_validate_addr,
	.ndo_set_mac_address	= eth_mac_addr,
#ifdef CONFIG_NET_POLL_CONTROLLER
	.ndo_poll_controller	= __ei_poll,
#endif
};

static struct ne2k_cbus_priv *ne2k_priv(struct net_device *dev)
{
	return netdev_priv(dev);
}

static const struct ne2k_cbus_hwinfo *ne2k_cbus_get_hwinfo(int type)
{
	const struct ne2k_cbus_hwinfo *hw;

	for (hw = &ne2k_cbus_hwinfo_list[0]; hw->hwtype; hw++) {
		if (hw->hwtype == type)
			break;
	}
	return hw;
}

static void ne2k_cbus_set_hwtype(struct net_device *dev,
				 const struct ne2k_cbus_hwinfo *hw,
				 unsigned long ioaddr)
{
	struct ne2k_cbus_priv *priv = ne2k_priv(dev);
	int i;

	priv->hw = hw;
	priv->ei.reg_offset = priv->reg_offset;

	for (i = 0; i < 8; i++)
		priv->reg_offset[i] = hw->offsetinfo->skip * i;
	for (i = 8; i < 16; i++)
		priv->reg_offset[i] = hw->offsetinfo->skip * (i - 8) +
				      hw->offsetinfo->offset8;

	if (hw->hwtype == NE2K_CBUS_HARDWARE_TYPE_NEC108) {
		u32 adj = (ioaddr & 0xf000) / 2;

		priv->reg_offset[16] =
			(hw->offsetinfo->offset10 | adj) - ioaddr;
		priv->reg_offset[17] =
			(hw->offsetinfo->offset1f | adj) - ioaddr;
	} else {
		priv->reg_offset[16] = hw->offsetinfo->offset10;
		priv->reg_offset[17] = hw->offsetinfo->offset1f;
	}
}

static void ne2k_cbus_readmem(struct net_device *dev, unsigned long ioaddr,
			      u16 memaddr, char *buf, u16 len)
{
	struct ei_device *ei_local = netdev_priv(dev);

	outb_p(E8390_NODMA | E8390_START, ioaddr + E8390_CMD);
	outb_p(len & 0xff, ioaddr + EN0_RCNTLO);
	outb_p(len >> 8, ioaddr + EN0_RCNTHI);
	outb_p(memaddr & 0xff, ioaddr + EN0_RSARLO);
	outb_p(memaddr >> 8, ioaddr + EN0_RSARHI);
	outb_p(E8390_RREAD | E8390_START, ioaddr + E8390_CMD);
	insw(ioaddr + NE_DATAPORT, buf, len >> 1);
}

static void ne2k_cbus_writemem(struct net_device *dev, unsigned long ioaddr,
			       u16 memaddr, const char *buf, u16 len)
{
	struct ei_device *ei_local = netdev_priv(dev);

	outb_p(E8390_NODMA | E8390_START, ioaddr + E8390_CMD);
	outb_p(ENISR_RDC, ioaddr + EN0_ISR);
	outb_p(len & 0xff, ioaddr + EN0_RCNTLO);
	outb_p(len >> 8, ioaddr + EN0_RCNTHI);
	outb_p(memaddr & 0xff, ioaddr + EN0_RSARLO);
	outb_p(memaddr >> 8, ioaddr + EN0_RSARHI);
	outb_p(E8390_RWRITE | E8390_START, ioaddr + E8390_CMD);
	outsw(ioaddr + NE_DATAPORT, buf, len >> 1);
}

static void ne2k_cbus_reset_8390(struct net_device *dev)
{
	struct ei_device *ei_local = netdev_priv(dev);
	unsigned long reset_start_time = jiffies;

	netif_dbg(ei_local, hw, dev, "resetting the 8390\n");

	/* Derived from the C-NET(98)E/L patch for bad clones. */
	outb_p(E8390_NODMA | E8390_STOP, dev->base_addr + E8390_CMD);

	/* Both need to stay non-delayed, or the reset fails on clones. */
	outb(inb(dev->base_addr + NE_RESET), dev->base_addr + NE_RESET);

	ei_status.txing = 0;
	ei_status.dmaing = 0;

	while (!(inb_p(dev->base_addr + EN0_ISR) & ENISR_RESET)) {
		if (time_after(jiffies, reset_start_time + 2 * HZ / 100)) {
			netdev_warn(dev, "reset did not complete\n");
			break;
		}
		cpu_relax();
	}
	outb_p(ENISR_RESET, dev->base_addr + EN0_ISR);
}

static void ne2k_cbus_get_8390_hdr(struct net_device *dev,
				   struct e8390_pkt_hdr *hdr, int ring_page)
{
	unsigned long nic_base = dev->base_addr;
	struct ei_device *ei_local = netdev_priv(dev);

	if (ei_status.dmaing) {
		netdev_err(dev, "DMA conflict while reading packet header\n");
		return;
	}

	ei_status.dmaing = 1;
	outb_p(E8390_NODMA | E8390_PAGE0 | E8390_START, nic_base + NE_CMD);
	outb_p(sizeof(*hdr), nic_base + EN0_RCNTLO);
	outb_p(0, nic_base + EN0_RCNTHI);
	outb_p(0, nic_base + EN0_RSARLO);
	outb_p(ring_page, nic_base + EN0_RSARHI);
	outb_p(E8390_RREAD | E8390_START, nic_base + NE_CMD);

	if (ei_status.word16)
		insw(NE_BASE + NE_DATAPORT, hdr, sizeof(*hdr) >> 1);
	else
		insb(NE_BASE + NE_DATAPORT, hdr, sizeof(*hdr));

	outb_p(ENISR_RDC, nic_base + EN0_ISR);
	ei_status.dmaing = 0;

	le16_to_cpus(&hdr->count);
}

static void ne2k_cbus_block_input(struct net_device *dev, int count,
				  struct sk_buff *skb, int ring_offset)
{
	unsigned long nic_base = dev->base_addr;
	struct ei_device *ei_local = netdev_priv(dev);
	u16 dma_count;
	u8 *buf = skb->data;

	if (ei_status.dmaing) {
		netdev_err(dev, "DMA conflict while receiving packet\n");
		return;
	}

	ei_status.dmaing = 1;

	/* Round up to a word (derived from the ICM patch). */
	dma_count = (count + 1) & ~1;

	outb_p(E8390_NODMA | E8390_PAGE0 | E8390_START, nic_base + NE_CMD);
	outb_p(dma_count & 0xff, nic_base + EN0_RCNTLO);
	outb_p(dma_count >> 8, nic_base + EN0_RCNTHI);
	outb_p(ring_offset & 0xff, nic_base + EN0_RSARLO);
	outb_p(ring_offset >> 8, nic_base + EN0_RSARHI);
	outb_p(E8390_RREAD | E8390_START, nic_base + NE_CMD);

	if (ei_status.word16 && (count & 1)) {
		u16 tail;

		insw(NE_BASE + NE_DATAPORT, buf, count >> 1);
		insw(NE_BASE + NE_DATAPORT, &tail, 1);
		buf[count - 1] = tail & 0xff;
	} else if (ei_status.word16) {
		insw(NE_BASE + NE_DATAPORT, buf, count >> 1);
	} else {
		insb(NE_BASE + NE_DATAPORT, buf, dma_count);
	}

	outb_p(ENISR_RDC, nic_base + EN0_ISR);
	ei_status.dmaing = 0;
}

static void ne2k_cbus_block_output(struct net_device *dev, int count,
				   const unsigned char *buf, int start_page)
{
	unsigned long nic_base = dev->base_addr;
	struct ei_device *ei_local = netdev_priv(dev);
	unsigned long dma_start;

	if (ei_status.word16 && (count & 1))
		count++;

	if (ei_status.dmaing) {
		netdev_err(dev, "DMA conflict while transmitting packet\n");
		return;
	}

	ei_status.dmaing = 1;
	outb_p(E8390_PAGE0 | E8390_START | E8390_NODMA, nic_base + NE_CMD);
	outb_p(ENISR_RDC, nic_base + EN0_ISR);
	outb_p(count & 0xff, nic_base + EN0_RCNTLO);
	outb_p(count >> 8, nic_base + EN0_RCNTHI);
	outb_p(0, nic_base + EN0_RSARLO);
	outb_p(start_page, nic_base + EN0_RSARHI);
	outb_p(E8390_RWRITE | E8390_START, nic_base + NE_CMD);

	if (ei_status.word16)
		outsw(NE_BASE + NE_DATAPORT, buf, count >> 1);
	else
		outsb(NE_BASE + NE_DATAPORT, buf, count);

	dma_start = jiffies;
	while (!(inb_p(nic_base + EN0_ISR) & ENISR_RDC)) {
		if (time_after(jiffies, dma_start + 2 * HZ / 100)) {
			netdev_warn(dev, "timeout waiting for remote DMA\n");
			ne2k_cbus_reset_8390(dev);
			__NS8390_init(dev, 1);
			break;
		}
		cpu_relax();
	}

	outb_p(ENISR_RDC, nic_base + EN0_ISR);
	ei_status.dmaing = 0;
}

static void ne2k_cbus_release_regions(unsigned long ioaddr,
				      const struct ne2k_cbus_hwinfo *hw)
{
	const struct ne2k_cbus_region *rlist;

	for (rlist = hw->regionlist; rlist->range; rlist++)
		release_region(ioaddr + rlist->start, rlist->range);
}

static int ne2k_cbus_probe1(struct net_device *dev,
			    const struct ne2k_cbus_hwinfo *hw,
			    unsigned long ioaddr)
{
	static const struct {
		const char *name8;
		const char *name16;
		unsigned char sa_prefix[3];
	} bad_clone_list[] = {
		{ "LA/T-98?", "LA/T-98", { 0x00, 0xa0, 0xb0 } },
		{ "EGY-98?", "EGY-98", { 0x00, 0x40, 0x26 } },
		{ "ICM?", "ICM-27xx-ET", { 0x00, 0x80, 0xc8 } },
		{ "CNET-98/EL?", "CNET(98)E/L", { 0x00, 0x80, 0x4c } },
		{ }
	};
	static const char pat[32] = "AbcdeFghijKlmnoPqrstUvwxyZ78901";
	struct ne2k_cbus_priv *priv = ne2k_priv(dev);
	struct ei_device *ei_local = &priv->ei;
	const struct ne2k_cbus_region *rlist;
	unsigned long reset_start_time;
	unsigned char SA_prom[32];
	const char *name = NULL;
	bool bad_card;
	int start_page, stop_page;
	int ne2k_compat, reg0, i, ret;

	dev->base_addr = ioaddr;
	ne2k_cbus_set_hwtype(dev, hw, ioaddr);

	if (hw->hwtype == NE2K_CBUS_HARDWARE_TYPE_CNET98EL) {
		outb_p(0, CONFIG_NE2K_CBUS_CNET98EL_IO_BASE);
		outb_p(1, CONFIG_NE2K_CBUS_CNET98EL_IO_BASE);
		outb_p(((ioaddr & 0xf000) >> 8) | 0x08 | 0x01,
		       CONFIG_NE2K_CBUS_CNET98EL_IO_BASE + 2);
	}

	rlist = hw->regionlist;
	for (; rlist->range; rlist++) {
		if (!request_region(ioaddr + rlist->start, rlist->range,
				    DRV_NAME)) {
			ret = -EBUSY;
			goto err_release;
		}
	}

	reg0 = inb_p(ioaddr + EI_SHIFT(0));
	if (reg0 == 0xff) {
		ret = -ENODEV;
		goto err_release;
	}

	/* Preliminary verification that an 8390 is present. */
	if (hw->hwtype != NE2K_CBUS_HARDWARE_TYPE_CNET98EL) {
		int regd;

		outb_p(E8390_NODMA | E8390_PAGE1 | E8390_STOP,
		       ioaddr + E8390_CMD);
		regd = inb_p(ioaddr + EI_SHIFT(0x0d));
		outb_p(0xff, ioaddr + EI_SHIFT(0x0d));
		outb_p(E8390_NODMA | E8390_PAGE0, ioaddr + E8390_CMD);
		inb_p(ioaddr + EN0_COUNTER0);
		if (inb_p(ioaddr + EN0_COUNTER0) != 0) {
			outb_p(reg0, ioaddr);
			outb_p(regd, ioaddr + EI_SHIFT(0x0d));
			ret = -ENODEV;
			goto err_release;
		}
	}

	bad_card = (dev->mem_end == 0xbad);

	/* Reset the card - it may have been left in a random state. */
	reset_start_time = jiffies;
	outb_p(E8390_NODMA | E8390_STOP, ioaddr + E8390_CMD);
	outb(inb(ioaddr + NE_RESET), ioaddr + NE_RESET);
	while (!(inb_p(ioaddr + EN0_ISR) & ENISR_RESET)) {
		if (time_after(jiffies, reset_start_time + 2 * HZ / 100)) {
			if (bad_card) {
				netdev_warn(dev, "no reset ack\n");
				break;
			}
			netdev_err(dev, "not found (no reset ack)\n");
			ret = -ENODEV;
			goto err_release;
		}
		cpu_relax();
	}
	outb_p(0xff, ioaddr + EN0_ISR);

	if (hw->hwtype == NE2K_CBUS_HARDWARE_TYPE_CNET98EL) {
		char buf[sizeof(pat)];
		int maxwait = 200;

		outb_p(E8390_NODMA | E8390_STOP, ioaddr + E8390_CMD);
		i = inb(ioaddr);
		if ((i & ~0x2) != (0x20 | 0x01))
			goto err_nocard;
		if ((inb(ioaddr + 0x7) & 0x80) != 0x80)
			goto err_nocard;
		outb_p(E8390_RXOFF, ioaddr + EN0_RXCR);
		outb_p(ENDCFG_WTS | 0x48, ioaddr + EN0_DCFG);
		outb_p(CNET98EL_START_PG, ioaddr + EN0_STARTPG);
		outb_p(CNET98EL_STOP_PG, ioaddr + EN0_STOPPG);

		/* Only 16 KiB of packet memory is decoded; the first
		 * out-of-range access must fail.
		 */
		for (i = 0; i < 65536; i += 1024) {
			ne2k_cbus_writemem(dev, ioaddr, i, pat, sizeof(pat));
			while (!(inb(ioaddr + EN0_ISR) & ENISR_RDC) &&
			       --maxwait)
				;
			ne2k_cbus_readmem(dev, ioaddr, i, buf, sizeof(pat));
			if (memcmp(pat, buf, sizeof(pat)))
				break;
		}
		if (i != 16384) {
			netdev_err(dev, "memory failure at %#x\n", i);
			goto err_nocard;
		}
		if (dev->irq < 2) {
			netdev_err(dev, "IRQ must be specified for C-NET(98)E/L\n");
			goto err_nocard;
		}
		outb(dev->irq > 5 ? (dev->irq & 4) : (dev->irq >> 1),
		     ioaddr + 0x402);
		outb(0x7e, ioaddr + 0x404);
		ne2k_cbus_readmem(dev, ioaddr, 16384, SA_prom, sizeof(SA_prom));
		outb(0xff, ioaddr + EN0_ISR);
		start_page = CNET98EL_START_PG;
		stop_page = CNET98EL_STOP_PG;
	} else {
		struct {
			unsigned char value;
			unsigned short offset;
		} program_seq[] = {
			{ E8390_NODMA | E8390_PAGE0 | E8390_STOP, E8390_CMD },
			/* Some boards only decode word-wide access. */
			{ 0x48 | ENDCFG_WTS, EN0_DCFG },
			{ 16384 / 256, EN0_STARTPG },
			{ 32768 / 256, EN0_STOPPG },
			{ 0x00, EN0_RCNTLO },
			{ 0x00, EN0_RCNTHI },
			{ 0x00, EN0_IMR },
			{ 0xff, EN0_ISR },
			{ E8390_RXOFF, EN0_RXCR },
			{ E8390_TXOFF, EN0_TXCR },
			{ 32, EN0_RCNTLO },
			{ 0x00, EN0_RCNTHI },
			{ 0x00, EN0_RSARLO },
			{ 0x00, EN0_RSARHI },
			{ E8390_RREAD | E8390_START, E8390_CMD },
		};

		for (i = 0; i < ARRAY_SIZE(program_seq); i++)
			outb_p(program_seq[i].value,
			       ioaddr + program_seq[i].offset);
		insw(ioaddr + NE_DATAPORT, SA_prom, sizeof(SA_prom) >> 1);

		start_page = NESM_START_PG;
		stop_page = NESM_STOP_PG;
	}

	/* The boards are word-wide; the PROM returns every byte twice. */
	for (i = 0; i < 16; i++)
		SA_prom[i] = SA_prom[2 * i];

	ne2k_compat = (SA_prom[14] == 0x57 && SA_prom[15] == 0x57);
	if (ne2k_compat) {
		name = "C-Bus-NE2K-compat";
	} else {
		for (i = 0; i < ARRAY_SIZE(bad_clone_list) - 1; i++) {
			if (SA_prom[0] == bad_clone_list[i].sa_prefix[0] &&
			    SA_prom[1] == bad_clone_list[i].sa_prefix[1] &&
			    SA_prom[2] == bad_clone_list[i].sa_prefix[2]) {
				name = bad_clone_list[i].name16;
				break;
			}
		}
		if (!name) {
			netdev_err(dev, "not found (invalid signature %2.2x %2.2x)\n",
				   SA_prom[14], SA_prom[15]);
			ret = -ENXIO;
			goto err_release;
		}
	}

	if (dev->irq < 2) {
		unsigned long cookie = probe_irq_on();

		outb_p(0x50, ioaddr + EN0_IMR);
		outb_p(0x00, ioaddr + EN0_RCNTLO);
		outb_p(0x00, ioaddr + EN0_RCNTHI);
		outb_p(E8390_RREAD | E8390_START, ioaddr + E8390_CMD);
		mdelay(10);
		outb_p(0x00, ioaddr + EN0_IMR);
		dev->irq = probe_irq_off(cookie);
		netdev_dbg(dev, "autoirq is %d\n", dev->irq);
	} else if (dev->irq == 7) {
		/* IRQ 7 is the cascade, the actual line is IRQ 11. */
		dev->irq = 11;
	}

	if (dev->irq <= 0) {
		netdev_err(dev, "failed to detect IRQ line\n");
		ret = -EAGAIN;
		goto err_release;
	}

	ret = request_irq(dev->irq, __ei_interrupt, 0, DRV_NAME, dev);
	if (ret) {
		netdev_err(dev, "unable to get IRQ %d (errno=%d)\n",
			   dev->irq, ret);
		goto err_release;
	}

	eth_hw_addr_set(dev, SA_prom);
	netdev_info(dev, "%s at %#lx, board type %d (%s), IRQ %d\n",
		    name, ioaddr, hw->hwtype, hw->hwident, dev->irq);

	ei_local->name = name;
	ei_local->tx_start_page = start_page;
	ei_local->rx_start_page = start_page + TX_PAGES;
	ei_local->stop_page = stop_page;
	ei_local->word16 = 1;
	ei_local->reset_8390 = ne2k_cbus_reset_8390;
	ei_local->get_8390_hdr = ne2k_cbus_get_8390_hdr;
	ei_local->block_input = ne2k_cbus_block_input;
	ei_local->block_output = ne2k_cbus_block_output;

	dev->netdev_ops = &ne2k_cbus_netdev_ops;
	__NS8390_init(dev, 0);
	return 0;

err_nocard:
	netdev_err(dev, "board check failed\n");
	ret = -ENODEV;
err_release:
	while (rlist > hw->regionlist) {
		rlist--;
		release_region(ioaddr + rlist->start, rlist->range);
	}
	return ret;
}

static int __init ne2k_cbus_init(void)
{
	const struct ne2k_cbus_hwinfo *hw;
	const u16 *port;
	struct net_device *dev;
	int type = hwtype & NE2K_CBUS_HARDWARE_TYPE_MASK;
	bool found = false;
	int ret = -ENODEV;

	dev = ne2k_cbus_alloc_ei_netdev(sizeof(struct ne2k_cbus_priv) -
					sizeof(struct ei_device));
	if (!dev)
		return -ENOMEM;
	dev->mem_end = bad;

	if (io > 0) {
		if (type) {
			hw = ne2k_cbus_get_hwinfo(type);
			if (hw->hwtype) {
				dev->irq = irq;
				found = !ne2k_cbus_probe1(dev, hw, io);
			}
		} else {
			for (hw = ne2k_cbus_hwinfo_list; hw->hwtype; hw++) {
				dev->irq = irq;
				if (!ne2k_cbus_probe1(dev, hw, io)) {
					found = true;
					break;
				}
			}
		}
	} else if (type) {
		hw = ne2k_cbus_get_hwinfo(type);
		for (port = hw->portlist; hw->hwtype && *port; port++) {
			dev->irq = irq;
			if (!ne2k_cbus_probe1(dev, hw, *port)) {
				found = true;
				break;
			}
		}
	} else {
		for (hw = ne2k_cbus_hwinfo_list; hw->hwtype && !found; hw++) {
			for (port = hw->portlist; *port; port++) {
				dev->irq = irq;
				if (!ne2k_cbus_probe1(dev, hw, *port)) {
					found = true;
					break;
				}
			}
		}
	}

	if (!found) {
		free_netdev(dev);
		return ret;
	}

	ret = register_netdev(dev);
	if (ret) {
		free_irq(dev->irq, dev);
		ne2k_cbus_release_regions(dev->base_addr,
					  ne2k_priv(dev)->hw);
		free_netdev(dev);
		return ret;
	}

	ne2k_cbus_dev = dev;
	return 0;
}
module_init(ne2k_cbus_init);

static void __exit ne2k_cbus_exit(void)
{
	struct net_device *dev = ne2k_cbus_dev;

	unregister_netdev(dev);
	free_irq(dev->irq, dev);
	ne2k_cbus_release_regions(dev->base_addr, ne2k_priv(dev)->hw);
	free_netdev(dev);
}
module_exit(ne2k_cbus_exit);

MODULE_DESCRIPTION("NEC PC-9800 C-Bus NE2000-compatible Ethernet driver");
MODULE_AUTHOR("KITAGAWA Takurou, Osamu Tomita");
MODULE_LICENSE("GPL");
