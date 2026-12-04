// SPDX-License-Identifier: GPL-2.0-only
/* at1700.c: A network device driver for  the Allied Telesis AT1700.

	Written 1993-98 by Donald Becker.

	Copyright 1993 United States Government as represented by the
	Director, National Security Agency.

	This software may be used and distributed according to the terms
	of the GNU General Public License, incorporated herein by reference.

	The author may be reached as becker@scyld.com, or C/O
	Scyld Computing Corporation
	410 Severn Ave., Suite 210
	Annapolis MD 21403

	This is a device driver for the Allied Telesis AT1700, and
        Fujitsu FMV-181/182/181A/182A/183/184/183A/184A, which are
	straight-forward Fujitsu MB86965 implementations.

	Modification for Fujitsu FMV-18X cards is done by Yutaka Tamiya
	(tamy@flab.fujitsu.co.jp).

  Sources:
    The Fujitsu MB86965 datasheet.

	After the initial version of this driver was written Gerry Sawkins of
	ATI provided their EEPROM configuration code header file.
    Thanks to NIIBE Yutaka <gniibe@mri.co.jp> for bug fixes.

    MCA bus (AT1720) support (now deleted) by Rene Schmit <rene@bss.lu>

  Bugs:
	The MB86965 has a design flaw that makes all probes unreliable.  Not
	only is it difficult to detect, it also moves around in I/O space in
	response to inb()s from other device probes!
*/
/*
  1996,1.16.  support RATOC REX-3586 by S.Nomura
*/
/*
  1996.2.24.  support FM50L188/9 by Y.Takenaga
*/
/*
 * 1999.3.3   support Allied Telesis RE1000 Plus (PC-9800) by T.Hagawa
 */

#include <linux/errno.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/fcntl.h>
#include <linux/interrupt.h>
#include <linux/ioport.h>
#include <linux/in.h>
#include <linux/skbuff.h>
#include <linux/string.h>
#include <linux/init.h>
#include <linux/crc32.h>
#include <linux/bitops.h>

#include <asm/io.h>
#ifdef CONFIG_X86_PC9800
#include <asm/pc98_cbus.h>
#endif
#include <asm/dma.h>


static char version[] __initdata =
	"at1700.c:v1.16 9/11/06  Donald Becker (becker@cesdis.gsfc.nasa.gov)\n";

#define DRV_NAME "at1700"

#ifdef CONFIG_X86_TOWNS
# define REX_IRQ (10)
static char *model = "rex3586";

static DEFINE_SPINLOCK(at1700_lock);
#endif
/* Tunable parameters. */

/* When to switch from the 64-entry multicast filter to Rx-all-multicast. */
#define MC_FILTERBREAK 64

/* These unusual address orders are used to verify the CONFIG register. */

#if !defined(CONFIG_X86_TOWNS) && !defined(CONFIG_X86_PC9800)
static int fmv18x_probe_list[] __initdata = {
	0x220, 0x240, 0x260, 0x280, 0x2a0, 0x2c0, 0x300, 0x340, 0
};
#endif /* !CONFIG_X86_TOWNS && !CONFIG_X86_PC9800 */

/*
 *	ISA
 */

#ifdef CONFIG_X86_TOWNS
static unsigned at1700_probe_list[] __initdata = 
	{0x7000, 0x7100, 0x10a0, 0x10c0, 0};
#elif defined(CONFIG_X86_PC9800)
/* The RE1000 Plus reports its I/O and IRQ jumpers in IOCONFIG1. */
static unsigned int at1700_probe_list[] __initdata = {
	0x1d6, 0x1d8, 0x1da, 0x1d4, 0xd4, 0xd2, 0xd8, 0xd0, 0
};
#else /* CONFIG_X86_TOWNS */
static unsigned at1700_probe_list[] __initdata = {
	0x260, 0x280, 0x2a0, 0x240, 0x340, 0x320, 0x380, 0x300, 0
};
#endif /* CONFIG_X86_TOWNS */

/* use 0 for production, 1 for verification, >2 for debug */
#ifndef NET_DEBUG
#define NET_DEBUG 1
#endif
static unsigned int net_debug = NET_DEBUG;

typedef unsigned char uchar;

/* Information that need to be kept for each board. */
struct net_local {
	spinlock_t lock;
	unsigned char mc_filter[8];
	uint jumpered:1;			/* Set iff the board has jumper config. */
	uint tx_started:1;			/* Packets are on the Tx queue. */
	uint tx_queue_ready:1;			/* Tx queue is ready to be sent. */
	uint rx_started:1;			/* Packets are Rxing. */
	uchar tx_queue;				/* Number of packet on the Tx queue. */
	ushort tx_queue_len;			/* Current length of the Tx queue. */
};


/* Offsets from the base address. */
#ifdef CONFIG_X86_PC9800
/* The RE1000 Plus decodes sixteen 2-byte windows, one per register
 * pair, at ioaddr + n * 0x200.
 */
#define STATUS			(0x0000)
#define TX_STATUS		(0x0000)
#define RX_STATUS		(0x0001)
#define TX_INTR			(0x0200)	/* Bit-mapped interrupt enable registers. */
#define RX_INTR			(0x0201)
#define TX_MODE			(0x0400)
#define RX_MODE			(0x0401)
#define CONFIG_0		(0x0600)	/* Misc. configuration settings. */
#define CONFIG_1		(0x0601)
/* Run-time register bank 2 definitions. */
#define DATAPORT		(0x0800)	/* Word-wide DMA or programmed-I/O dataport. */
#define TX_START		(0x0a00)
#define COL16CNTL		(0x0a01)	/* Control Reg for 16 collisions */
#define MODE13			(0x0c01)
#define RX_CTRL			(0x0e00)
/* Configuration registers only on the '865A/B chips. */
#define EEPROM_Ctrl		(0x1000)
#define EEPROM_Data		(0x1200)
#define IOCONFIG		(0x1400)	/* Either read the jumper, or move the I/O. */
#define IOCONFIG1		(0x1600)
#define MODE24			(0x1800)
#define RESET			(0x1e01)	/* Write to reset some parts of the chip. */
#define PORT_OFFSET(o) ({ int _o_ = (o); (_o_ & ~1) * 0x100 + (_o_ & 1); })
#else /* CONFIG_X86_PC9800 */
#define STATUS			0
#define TX_STATUS		0
#define RX_STATUS		1
#define TX_INTR			2		/* Bit-mapped interrupt enable registers. */
#define RX_INTR			3
#define TX_MODE			4
#define RX_MODE			5
#define CONFIG_0		6		/* Misc. configuration settings. */
#define CONFIG_1		7
/* Run-time register bank 2 definitions. */
#define DATAPORT		8		/* Word-wide DMA or programmed-I/O dataport. */
#define TX_START		10
#define COL16CNTL		11		/* Control Reg for 16 collisions */
#define MODE13			13
#define RX_CTRL			14
#ifdef CONFIG_X86_TOWNS
# define REX_ROM		16
#endif
/* Configuration registers only on the '865A/B chips. */
#define EEPROM_Ctrl 	16
#define EEPROM_Data 	17
#define CARDSTATUS	16			/* FMV-18x Card Status */
#define CARDSTATUS1	17			/* FMV-18x Card Status */
#define IOCONFIG		18		/* Either read the jumper, or move the I/O. */
#define IOCONFIG1		19
#define	SAPROM			20		/* The station address PROM, if no EEPROM. */
#define MODE24			24
#define RESET			31		/* Write to reset some parts of the chip. */
#define PORT_OFFSET(o) (o)
#endif /* CONFIG_X86_PC9800 */
#define AT1700_IO_EXTENT	32


#define TX_TIMEOUT		(HZ/10)


/* Index to functions, as function prototypes. */

static int at1700_probe1(struct net_device *dev, int ioaddr);
struct net_device * __init at1700_probe(int unit);
#ifndef CONFIG_X86_TOWNS
static int read_eeprom(long ioaddr, int location);
#endif /* CONFIG_X86_TOWNS */
static int net_open(struct net_device *dev);
static netdev_tx_t net_send_packet(struct sk_buff *skb,
				   struct net_device *dev);
static irqreturn_t net_interrupt(int irq, void *dev_id);
static void net_rx(struct net_device *dev);
static int net_close(struct net_device *dev);
static void set_rx_mode(struct net_device *dev);
static void net_tx_timeout (struct net_device *dev, unsigned int txqueue);


/* Check for a network adaptor of this type, and return '0' iff one exists.
   If dev->base_addr == 0, probe all likely locations.
   If dev->base_addr == 1, always return failure.
   If dev->base_addr == 2, allocate space for the device and return success
   (detachable devices only).
   */

#ifdef CONFIG_X86_TOWNS
static int io = 0x7000;
static int irq = REX_IRQ;
#else
#ifdef CONFIG_X86_PC9800
static int io = 0xd0;
#else
static int io = 0x260;
#endif
static int irq;
#endif /* CONFIG_X86_TOWNS */

#ifdef CONFIG_X86_TOWNS
static u_char vendor[][4] __initdata = {
	{ 0x00, 0xc0, 0xd0, 0x00 },
	{ 0x00, 0x00, 0x00, 0x00 }
};
	
static int __init rex_chk_mac(u_char *mac)
{
	u_char (*s)[4];

	for (s = vendor; *(u_long *)s != 0; s++)
	  if (mac[0]==(*s)[0] && mac[1]==(*s)[1] && mac[2]==(*s)[2])
		return (0);
	return (-1);
}

static void __init rex_get_romdata(u_char *rom, int offset, int len, u_char *buf)
{
	rom += offset;
	while (--len >= 0){
	  *buf++ = (*rom << 4) | *(rom-1);
	  rom -= 2;
	}
}

static int __init rex_chk_sign(u_char *rom)
{
	u_char sign[4];

	if (rom[63] != 0x00)
	  return (-1);
	rex_get_romdata(rom, 62, 3, sign);
	sign[3] = '\0';
	if (strcmp(sign, "LAN") != 0)
	  return (-1);
	return (0);
}

static void __init rex_read_rom(int ioaddr, u_char *p)
{
	int rom_addr, i, bit;
	u_char data;
	
	rom_addr = ioaddr + REX_ROM;
	outb(0, rom_addr);
	for (i = 0; i < 64; i++){
	  data = 0;
	  for (bit = 0; bit < 4; bit++){
	    data >>= 1;
	    if (inb(rom_addr) & 1)
	    data |= 0x08;
	  }
	  *p++ = data;
	}
}
#endif /* CONFIG_X86_TOWNS */

#ifndef CONFIG_X86_TOWNS
#ifdef CONFIG_X86_PC9800
/* Both bytes of all sixteen 2-byte windows belong to the card. */
static const unsigned int at1700_cbus_offsets[] = {
	0x0000, 0x0001, 0x0200, 0x0201,
	0x0400, 0x0401, 0x0600, 0x0601,
	0x0800, 0x0801, 0x0a00, 0x0a01,
	0x0c00, 0x0c01, 0x0e00, 0x0e01,
	0x1000, 0x1001, 0x1200, 0x1201,
	0x1400, 0x1401, 0x1600, 0x1601,
	0x1800, 0x1801, 0x1a00, 0x1a01,
	0x1c00, 0x1c01, 0x1e00, 0x1e01,
};
#endif

static int request_io_regions(int ioaddr)
{
#ifdef CONFIG_X86_PC9800
	const struct pc98_cbus_io io = {
		.base = ioaddr,
		.offsets = at1700_cbus_offsets,
		.nr_ports = ARRAY_SIZE(at1700_cbus_offsets),
	};

	return pc98_cbus_request_regions(&io, DRV_NAME);
#else
	if (!request_region(ioaddr, AT1700_IO_EXTENT, DRV_NAME))
		return -EBUSY;
	return 0;
#endif
}
#endif /* !CONFIG_X86_TOWNS */

static void release_io_regions(int ioaddr)
{
#ifdef CONFIG_X86_PC9800
	const struct pc98_cbus_io io = {
		.base = ioaddr,
		.offsets = at1700_cbus_offsets,
		.nr_ports = ARRAY_SIZE(at1700_cbus_offsets),
	};

	pc98_cbus_release_regions(&io);
#else
	release_region(ioaddr, AT1700_IO_EXTENT);
#endif
}

static void cleanup_card(struct net_device *dev)
{
	free_irq(dev->irq, NULL);
	release_io_regions(dev->base_addr);
}

/*
 * This structure holds boot-time configured netdevice settings. They
 * are then used in the device probing.
 */
struct netdev_boot_setup {
	char name[IFNAMSIZ];
	struct ifmap map;
};
#define NETDEV_BOOT_SETUP_MAX 8

/******************************************************************************
 *
 *		      Device Boot-time Settings Routines
 *
 ******************************************************************************/

/* Boot time configuration table */
static struct netdev_boot_setup dev_boot_setup[NETDEV_BOOT_SETUP_MAX];

static int at1700_boot_setup_check(struct net_device *dev)
{
	struct netdev_boot_setup *s = dev_boot_setup;
	int i;

	for (i = 0; i < NETDEV_BOOT_SETUP_MAX; i++) {
		if (s[i].name[0] != '\0' && s[i].name[0] != ' ' &&
		    !strcmp(dev->name, s[i].name)) {
			dev->irq = s[i].map.irq;
			dev->base_addr = s[i].map.base_addr;
			dev->mem_start = s[i].map.mem_start;
			dev->mem_end = s[i].map.mem_end;
			return 1;
		}
	}
	return 0;
}

struct net_device * __init at1700_probe(int unit)
{
	struct net_device *dev = alloc_etherdev(sizeof(struct net_local));
	unsigned *port;
	int err = 0;

	if (!dev)
		return ERR_PTR(-ENODEV);

	if (unit >= 0) {
		sprintf(dev->name, "eth%d", unit);
		at1700_boot_setup_check(dev);
		io = dev->base_addr;
		irq = dev->irq;
	} else {
#ifdef CONFIG_X86_TOWNS
		strcpy(dev->name, "eth0");
#endif
		dev->base_addr = io;
		dev->irq = irq;
	}

#ifdef CONFIG_X86_PC9800
	if (io) {	/* Check a single specified location. */
		for (port = at1700_probe_list; *port; port++)
			if (*port == io)
				break;
		err = *port ? at1700_probe1(dev, io) : -ENXIO;
	} else {
#else
	if (io > 0x1ff) {	/* Check a single specified location. */
		err = at1700_probe1(dev, io);
	} else if (io != 0) {	/* Don't probe at all. */
		err = -ENXIO;
	} else {
#endif
		for (port = at1700_probe_list; *port; port++) {
			if (at1700_probe1(dev, *port) == 0)
				break;
			dev->irq = irq;
		}
		if (!*port)
			err = -ENODEV;
	}
	if (err)
		goto out;
	err = register_netdev(dev);
	if (err)
		goto out1;
	return dev;
out1:
	cleanup_card(dev);
out:
	free_netdev(dev);
	return ERR_PTR(err);
}

static const struct net_device_ops at1700_netdev_ops = {
	.ndo_open		= net_open,
	.ndo_stop		= net_close,
	.ndo_start_xmit 	= net_send_packet,
	.ndo_set_rx_mode	= set_rx_mode,
	.ndo_tx_timeout 	= net_tx_timeout,
	.ndo_set_mac_address 	= eth_mac_addr,
	.ndo_validate_addr	= eth_validate_addr,
};

/* The Fujitsu datasheet suggests that the NIC be probed for by checking its
   "signature", the default bit pattern after a reset.  This *doesn't* work --
   there is no way to reset the bus interface without a complete power-cycle!

   It turns out that ATI came to the same conclusion I did: the only thing
   that can be done is checking a few bits and then diving right into an
   EEPROM read. */

static int __init at1700_probe1(struct net_device *dev, int ioaddr)
{
#ifdef CONFIG_X86_TOWNS
	static const char irqmap[16] = {0, 0, 0, 0, 0x10, 0x20, 0, 0, 
				0, 0, 0x40, 0, 0, 0, 0x80, 0 };
	static const char irqmap_2[4] = {4, 5, 10, 11}; /* FM50L188/9 */
	u_char rom[64]; /* 4bit x 64 */
	u_char mac_addr[ETH_ALEN];  /* MAC address */
	u_char m;
	unsigned int i, irq, is_fmv18x = 0;
#else /* CONFIG_X86_TOWNS */
#ifdef CONFIG_X86_PC9800
	static const char re1000plus_irqmap[4] = {3, 5, 6, 12};
#else
	static const char fmv_irqmap[4] = {3, 7, 10, 15};
	static const char fmv_irqmap_pnp[8] = {3, 4, 5, 7, 9, 10, 11, 15};
	static const char at1700_irqmap[8] = {3, 4, 5, 9, 10, 11, 14, 15};
#endif
	unsigned int i, irq, is_fmv18x = 0, is_at1700 = 0;
	u8 addr[ETH_ALEN];
#endif /* CONFIG_X86_TOWNS */
	int ret = -ENODEV;
	struct net_local *lp = netdev_priv(dev);

#ifndef CONFIG_X86_TOWNS
	ret = request_io_regions(ioaddr);
	if (ret)
		return ret;
	ret = -ENODEV;
#endif

	/* Resetting the chip doesn't reset the ISA interface, so don't bother.
	   That means we have to be careful with the register values we probe
	   for.
	 */
#ifdef notdef
	printk("at1700 probe at %#x, eeprom is %4.4x %4.4x %4.4x ctrl %4.4x.\n",
		   ioaddr, read_eeprom(ioaddr, 4), read_eeprom(ioaddr, 5),
		   read_eeprom(ioaddr, 6), inw(ioaddr + EEPROM_Ctrl));
#endif
#ifdef CONFIG_X86_TOWNS
	if(ioaddr == 0x7000 || ioaddr == 0x7100){
		rex_read_rom(ioaddr, rom);
		if (rex_chk_sign(rom) < 0)
			goto err_out;
		rex_get_romdata(rom, 16, 6, mac_addr);
		if (rex_chk_mac(mac_addr) < 0)
			goto err_out;
	}else{
		if( inb(ioaddr+0x10) == 0 || inb(ioaddr+0x10) == 0xFF)
			goto err_out;

		if (inb(ioaddr+0x12) != 0x00 && inb(ioaddr+0x12) != 0x40
		    && inb(ioaddr+0x12) != 0x80 && inb(ioaddr+0x12) != 0xc0 )
			goto err_out;
	}
#else /* CONFIG_X86_TOWNS */
	/* We must check for the EEPROM-config boards first, else accessing
	   IOCONFIG0 will move the board! */
	if (at1700_probe_list[inb(ioaddr + IOCONFIG1) & 0x07] == ioaddr &&
	    read_eeprom(ioaddr, 4) == 0x0000 &&
	    (read_eeprom(ioaddr, 5) & 0xff00) == 0xF400)
		is_at1700 = 1;
#ifndef CONFIG_X86_PC9800
	else if (inb(ioaddr + SAPROM    ) == 0x00 &&
		 inb(ioaddr + SAPROM + 1) == 0x00 &&
		 inb(ioaddr + SAPROM + 2) == 0x0e)
		is_fmv18x = 1;
#endif
	else {
		goto err_out;
	}
#endif /* CONFIG_X86_TOWNS */

#ifndef CONFIG_X86_TOWNS
	/* Reset the internal state machines. */
	outb(0, ioaddr + RESET);
#endif /* !CONFIG_X86_TOWNS */

#ifdef CONFIG_X86_TOWNS
	if(ioaddr == 0x7000 || ioaddr == 0x7100){
		irq = dev ? dev->irq : 0;
		if (irq == 0)
			irq = REX_IRQ;
		if (irq < 16  &&  (m = irqmap[irq]) != 0x00)
			outb(m, ioaddr + REX_ROM);
		else {
			printk("%s: illegal IRQ %d\n", model, irq);
			goto err_out;
		}
	}else{
		irq = irqmap_2[inb(ioaddr+0x12) >> 6];
	}
#else /* CONFIG_X86_TOWNS */
	if (is_at1700) {
#ifdef CONFIG_X86_PC9800
		irq = re1000plus_irqmap[inb(ioaddr + IOCONFIG1) >> 6];
#else
		irq = at1700_irqmap[(read_eeprom(ioaddr, 12)&0x04)
						   | (read_eeprom(ioaddr, 0)>>14)];
#endif
	} else {
#ifndef CONFIG_X86_PC9800
		/* Check PnP mode for FMV-183/184/183A/184A. */
		/* This PnP routine is very poor. IO and IRQ should be known. */
		if (inb(ioaddr + CARDSTATUS1) & 0x20) {
			irq = dev->irq;
			for (i = 0; i < 8; i++) {
				if (irq == fmv_irqmap_pnp[i])
					break;
			}
			if (i == 8) {
				goto err_out;
			}
		} else {
			if (fmv18x_probe_list[inb(ioaddr + IOCONFIG) & 0x07] != ioaddr)
				goto err_out;
			irq = fmv_irqmap[(inb(ioaddr + IOCONFIG)>>6) & 0x03];
		}
#else
		goto err_out;
#endif
	}
#endif /* CONFIG_X86_TOWNS */
#ifdef CONFIG_X86_TOWNS
	if(ioaddr == 0x7000 || ioaddr == 0x7100){
		request_region(ioaddr, AT1700_IO_EXTENT, model);

		printk("%s: %s found at %#3x, IRQ %d, address ", dev->name, model,
			ioaddr, irq);
	}else{
		request_region(ioaddr, AT1700_IO_EXTENT, "FM50L188/9");

		printk("%s: FM50L188/9 found at %#3x, IRQ %d, address ", dev->name,
			ioaddr, irq);
	}
#else /* CONFIG_X86_TOWNS */

#ifdef CONFIG_X86_PC9800
	pr_info("%s: RE1000plus found at %#3x, IRQ %d, address ",
		dev->name, ioaddr, irq);
#else
	printk("%s: %s found at %#3x, IRQ %d, address ", dev->name,
		   is_at1700 ? "AT1700" : "FMV-18X", ioaddr, irq);
#endif
#endif /* CONFIG_X86_TOWNS */

	dev->base_addr = ioaddr;
	dev->irq = irq;

#ifdef CONFIG_X86_TOWNS
	if(ioaddr == 0x7000 || ioaddr == 0x7100){
	    //		memcpy(dev->dev_addr, mac_addr, sizeof mac_addr);
	}else{
		for(i = 0; i < 6; i++){
		    mac_addr[i] = inb(ioaddr + 0x14 + i);
		}
	}
	eth_hw_addr_set(dev, mac_addr);
#else /* CONFIG_X86_TOWNS */
	if (is_at1700) {
		for (i = 0; i < 3; i++) {
			unsigned short eeprom_val = read_eeprom(ioaddr, 4 + i);

			addr[2 * i] = eeprom_val >> 8;
			addr[2 * i + 1] = eeprom_val;
		}
#ifndef CONFIG_X86_PC9800
	} else {
		for (i = 0; i < 6; i++)
			addr[i] = inb(ioaddr + SAPROM + i);
#endif
	}
	eth_hw_addr_set(dev, addr);
#endif /* CONFIG_X86_TOWNS */
	printk("%pM", dev->dev_addr);

#ifdef CONFIG_X86_TOWNS
	dev->if_port = 0;
	printk("\n");
#else /* CONFIG_X86_TOWNS */
	/* The EEPROM word 12 bit 0x0400 means use regular 100 ohm 10baseT signals,
	   rather than 150 ohm shielded twisted pair compensation.
	   0x0000 == auto-sense the interface
	   0x0800 == use TP interface
	   0x1800 == use coax interface
	   */
	{
		const char *porttype[] = {"auto-sense", "10baseT", "auto-sense", "10base2"};
		if (is_at1700) {
			ushort setup_value = read_eeprom(ioaddr, 12);
			dev->if_port = setup_value >> 8;
#ifndef CONFIG_X86_PC9800
		} else {
			ushort setup_value = inb(ioaddr + CARDSTATUS);
			switch (setup_value & 0x07) {
			case 0x01: /* 10base5 */
			case 0x02: /* 10base2 */
				dev->if_port = 0x18; break;
			case 0x04: /* 10baseT */
				dev->if_port = 0x08; break;
			default:   /* auto-sense */
				dev->if_port = 0x00; break;
			}
#endif
		}
		printk(" %s interface.\n", porttype[(dev->if_port>>3) & 3]);
	}
#endif /* CONFIG_X86_TOWNS */

	/* Set the configuration register 0 to 32K 100ns. byte-wide memory, 16 bit
	   bus access, two 4K Tx queues, and disabled Tx and Rx. */
	outb(0xda, ioaddr + CONFIG_0);

	/* Set the station address in bank zero. */
	outb(0x00, ioaddr + CONFIG_1);
	for (i = 0; i < 6; i++)
		outb(dev->dev_addr[i], ioaddr + PORT_OFFSET(8 + i));

	/* Switch to bank 1 and set the multicast table to accept none. */
	outb(0x04, ioaddr + CONFIG_1);
	for (i = 0; i < 8; i++)
		outb(0x00, ioaddr + PORT_OFFSET(8 + i));


	/* Switch to bank 2 */
	/* Lock our I/O address, and set manual processing mode for 16 collisions. */
	outb(0x08, ioaddr + CONFIG_1);
#ifdef CONFIG_X86_PC9800
	outb(0, ioaddr + MODE13);
#else
	outb(dev->if_port, ioaddr + MODE13);
#endif
	outb(0x00, ioaddr + COL16CNTL);

	if (net_debug)
		printk(version);

	dev->netdev_ops = &at1700_netdev_ops;
	dev->watchdog_timeo = TX_TIMEOUT;

	spin_lock_init(&lp->lock);

	lp->jumpered = is_fmv18x;
	/* Snarf the interrupt vector now. */
	ret = request_irq(irq, net_interrupt, 0, DRV_NAME, dev);
	if (ret) {
		printk(KERN_ERR "AT1700 at %#3x is unusable due to a "
		       "conflict on IRQ %d.\n",
		       ioaddr, irq);
		goto err_out;
	}

	return 0;

err_out:
	release_io_regions(ioaddr);
	return ret;
}


/*  EEPROM_Ctrl bits. */
#define EE_SHIFT_CLK	0x40	/* EEPROM shift clock, in reg. 16. */
#define EE_CS			0x20	/* EEPROM chip select, in reg. 16. */
#define EE_DATA_WRITE	0x80	/* EEPROM chip data in, in reg. 17. */
#define EE_DATA_READ	0x80	/* EEPROM chip data out, in reg. 17. */

/* Delay between EEPROM clock transitions. */
#ifdef CONFIG_X86_PC9800
#define eeprom_delay()	outb(0, 0x5f)
#else
#define eeprom_delay()	do { } while (0)
#endif

/* The EEPROM commands include the alway-set leading bit. */
#define EE_WRITE_CMD	(5 << 6)
#define EE_READ_CMD		(6 << 6)
#define EE_ERASE_CMD	(7 << 6)

#ifndef CONFIG_X86_TOWNS
static int __init read_eeprom(long ioaddr, int location)
{
	int i;
	unsigned short retval = 0;
	long ee_addr = ioaddr + EEPROM_Ctrl;
	long ee_daddr = ioaddr + EEPROM_Data;
	int read_cmd = location | EE_READ_CMD;

	/* Shift the read command bits out. */
	for (i = 9; i >= 0; i--) {
		short dataval = (read_cmd & (1 << i)) ? EE_DATA_WRITE : 0;
		outb(EE_CS, ee_addr);
		outb(dataval, ee_daddr);
		eeprom_delay();
		outb(EE_CS | EE_SHIFT_CLK, ee_addr);	/* EEPROM clock tick. */
		eeprom_delay();
	}
	outb(EE_DATA_WRITE, ee_daddr);
	for (i = 16; i > 0; i--) {
		outb(EE_CS, ee_addr);
		eeprom_delay();
		outb(EE_CS | EE_SHIFT_CLK, ee_addr);
		eeprom_delay();
		retval = (retval << 1) | ((inb(ee_daddr) & EE_DATA_READ) ? 1 : 0);
	}

	/* Terminate the EEPROM access. */
	outb(EE_CS, ee_addr);
	eeprom_delay();
	outb(EE_SHIFT_CLK, ee_addr);
	outb(0, ee_addr);
	return retval;
}
#endif /* CONFIG_X86_TOWNS */



static int net_open(struct net_device *dev)
{
	struct net_local *lp = netdev_priv(dev);
	int ioaddr = dev->base_addr;

	/* Set the configuration register 0 to 32K 100ns. byte-wide memory, 16 bit
	   bus access, and two 4K Tx queues. */
	outb(0x5a, ioaddr + CONFIG_0);

	/* Powerup, switch to register bank 2, and enable the Rx and Tx. */
	outb(0xe8, ioaddr + CONFIG_1);

	lp->tx_started = 0;
	lp->tx_queue_ready = 1;
	lp->rx_started = 0;
	lp->tx_queue = 0;
	lp->tx_queue_len = 0;

#ifndef CONFIG_X86_TOWNS
	/* Turn on hardware Tx and Rx interrupts. */
	outb(0x82, ioaddr + TX_INTR);
	outb(0x81, ioaddr + RX_INTR);

	/* Enable the IRQ on boards of fmv18x it is feasible. */
	if (lp->jumpered) {
		outb(0x80, ioaddr + IOCONFIG1);
	}
#endif

	netif_start_queue(dev);
#ifdef CONFIG_X86_TOWNS /* refer fmv18x.c */
	/* Clear Tx and Rx Status */
	outw(0xffff, ioaddr + TX_STATUS);
	/* Enable both Tx and Rx interrupts */
	outw(0x8182, ioaddr+TX_INTR);       
#endif
	return 0;
}

static void net_tx_timeout (struct net_device *dev, unsigned int txqueue)
{
	struct net_local *lp = netdev_priv(dev);
	int ioaddr = dev->base_addr;
#ifdef CONFIG_X86_TOWNS
	unsigned long flags;
#endif

	printk ("%s: transmit timed out with status %04x, %s?\n", dev->name,
		inw (ioaddr + STATUS), inb (ioaddr + TX_STATUS) & 0x80
		? "IRQ conflict" : "network cable problem");
	printk ("%s: timeout registers: %04x %04x %04x %04x %04x %04x %04x %04x.\n",
	 dev->name, inw(ioaddr + TX_STATUS), inw(ioaddr + TX_INTR), inw(ioaddr + TX_MODE),
		inw(ioaddr + CONFIG_0), inw(ioaddr + DATAPORT), inw(ioaddr + TX_START),
		inw(ioaddr + MODE13 - 1), inw(ioaddr + RX_CTRL));
	dev->stats.tx_errors++;
	/* ToDo: We should try to restart the adaptor... */
#ifdef CONFIG_X86_TOWNS
	spin_lock_irqsave(&at1700_lock, flags);
#endif
	outw(0xffff, ioaddr + MODE24);
	outw (0xffff, ioaddr + TX_STATUS);
	outb (0x5a, ioaddr + CONFIG_0);
	outb (0xe8, ioaddr + CONFIG_1);
	outw (0x8182, ioaddr + TX_INTR);
#ifndef CONFIG_X86_TOWNS
	outb (0x00, ioaddr + TX_START);
	outb (0x03, ioaddr + COL16CNTL);
#endif

	netif_trans_update(dev); /* prevent tx timeout */

	lp->tx_started = 0;
	lp->tx_queue_ready = 1;
	lp->rx_started = 0;
	lp->tx_queue = 0;
	lp->tx_queue_len = 0;
#ifdef CONFIG_X86_TOWNS
	spin_unlock_irqrestore(&at1700_lock, flags);
#endif

	netif_wake_queue(dev);
}


static netdev_tx_t net_send_packet (struct sk_buff *skb,
				    struct net_device *dev)
{
	struct net_local *lp = netdev_priv(dev);
	int ioaddr = dev->base_addr;
	short length = ETH_ZLEN < skb->len ? skb->len : ETH_ZLEN;
	short len = skb->len;
	unsigned char *buf = skb->data;
	static u8 pad[ETH_ZLEN];
#ifdef CONFIG_X86_TOWNS
	unsigned long flags;
#endif

	netif_stop_queue (dev);

#ifdef CONFIG_X86_TOWNS
	spin_lock_irqsave(&at1700_lock, flags);
#endif /* CONFIG_X86_TOWNS */

	/* We may not start transmitting unless we finish transferring
	   a packet into the Tx queue. During executing the following
	   codes we possibly catch a Tx interrupt. Thus we flag off
	   tx_queue_ready, so that we prevent the interrupt routine
	   (net_interrupt) to start transmitting. */
	lp->tx_queue_ready = 0;
	{
		outw (length, ioaddr + DATAPORT);
		/* Packet data */
		outsw (ioaddr + DATAPORT, buf, len >> 1);
		/* Check for dribble byte */
		if (len & 1) {
			outw(skb->data[skb->len-1], ioaddr + DATAPORT);
			len++;
		}
		/* Check for packet padding */
		if (length != skb->len)
			outsw(ioaddr + DATAPORT, pad, (length - len + 1) >> 1);

		lp->tx_queue++;
		lp->tx_queue_len += length + 2;
	}
	lp->tx_queue_ready = 1;

	if (lp->tx_started == 0) {
		/* If the Tx is idle, always trigger a transmit. */
		outb (0x80 | lp->tx_queue, ioaddr + TX_START);
		lp->tx_queue = 0;
		lp->tx_queue_len = 0;
		lp->tx_started = 1;
		netif_start_queue (dev);
#ifdef CONFIG_X86_TOWNS
	} else if (lp->tx_queue_len < 4096 - 1540)
#else
	} else if (lp->tx_queue_len < 4096 - 1502)
#endif /* CONFIG_X86_TOWNS */
		/* Yes, there is room for one more packet. */
		netif_start_queue (dev);
#ifdef CONFIG_X86_TOWNS
	spin_unlock_irqrestore(&at1700_lock, flags);
#endif /* CONFIG_X86_TOWNS */
	dev_kfree_skb (skb);

	return NETDEV_TX_OK;
}

/* The typical workload of the driver:
   Handle the network interface interrupts. */
static irqreturn_t net_interrupt(int irq, void *dev_id)
{
	struct net_device *dev = dev_id;
	struct net_local *lp;
	int ioaddr, status;
	int handled = 0;

	if (dev == NULL) {
		printk ("at1700_interrupt(): irq %d for unknown device.\n", irq);
		return IRQ_NONE;
	}

	ioaddr = dev->base_addr;
	lp = netdev_priv(dev);

	spin_lock (&lp->lock);

	status = inw(ioaddr + TX_STATUS);
	outw(status, ioaddr + TX_STATUS);

	if (net_debug > 4)
		printk("%s: Interrupt with status %04x.\n", dev->name, status);
	if (lp->rx_started == 0 &&
	    (status & 0xff00 || (inb(ioaddr + RX_MODE) & 0x40) == 0)) {
		/* Got a packet(s).
		   We cannot execute net_rx more than once at the same time for
		   the same device. During executing net_rx, we possibly catch a
		   Tx interrupt. Thus we flag on rx_started, so that we prevent
		   the interrupt routine (net_interrupt) to dive into net_rx
		   again. */
		handled = 1;
		lp->rx_started = 1;
#ifndef CONFIG_X86_TOWNS
		outb(0x00, ioaddr + RX_INTR);	/* Disable RX intr. */
#endif /* CONFIG_X86_TOWNS */
		net_rx(dev);
		outb(0x81, ioaddr + RX_INTR);	/* Enable  RX intr. */
		lp->rx_started = 0;
	}
	if (status & 0x00ff) {
		handled = 1;
		if (status & 0x02) {
			/* More than 16 collisions occurred */
			if (net_debug > 4)
				printk("%s: 16 Collision occur during Txing.\n", dev->name);
			/* Cancel sending a packet. */
			outb(0x03, ioaddr + COL16CNTL);
			dev->stats.collisions++;
		}
		if (status & 0x82) {
			dev->stats.tx_packets++;
			/* The Tx queue has any packets and is not being
			   transferred a packet from the host, start
			   transmitting. */
			if (lp->tx_queue && lp->tx_queue_ready) {
				outb(0x80 | lp->tx_queue, ioaddr + TX_START);
				lp->tx_queue = 0;
				lp->tx_queue_len = 0;
				netif_trans_update(dev);
				netif_wake_queue (dev);
			} else {
				lp->tx_started = 0;
				netif_wake_queue (dev);
			}
		}
#ifdef CONFIG_X86_TOWNS /* refer fmv18x.c */
		if (status & 0x02) {
			if (net_debug > 4)
				printk("%s: 16 Collision occur during Txing.\n", dev->name);
			/* Retry to send the packet */
			outb(0x02, ioaddr + COL16CNTL);
		}                              
#endif
	}

	spin_unlock (&lp->lock);
	return IRQ_RETVAL(handled);
}

/* We have a good packet(s), get it/them out of the buffers. */
static void
net_rx(struct net_device *dev)
{
	int ioaddr = dev->base_addr;
#ifdef CONFIG_X86_TOWNS /* refer fmv18x.c */
	int boguscount = 10;
#else
	int boguscount = 5;
#endif /* CONFIG_X86_TOWNS */

	while ((inb(ioaddr + RX_MODE) & 0x40) == 0) {
		ushort status = inw(ioaddr + DATAPORT);
#ifndef CONFIG_X86_TOWNS /* refer fmv18x.c */
		ushort pkt_len = inw(ioaddr + DATAPORT);
#endif /* !CONFIG_X86_TOWNS */

		if (net_debug > 4)
			printk("%s: Rxing packet mode %02x status %04x.\n",
				   dev->name, inb(ioaddr + RX_MODE), status);
#ifndef final_version
		if (status == 0) {
			outb(0x05, ioaddr + RX_CTRL);
			break;
		}
#endif

		if ((status & 0xF0) != 0x20) {	/* There was an error. */
			dev->stats.rx_errors++;
			if (status & 0x08) dev->stats.rx_length_errors++;
			if (status & 0x04) dev->stats.rx_frame_errors++;
			if (status & 0x02) dev->stats.rx_crc_errors++;
			if (status & 0x01) dev->stats.rx_over_errors++;
		} else {
			/* Malloc up new buffer. */
			struct sk_buff *skb;
#ifdef CONFIG_X86_TOWNS
			ushort pkt_len = inw(ioaddr + DATAPORT);
#endif /* CONFIG_X86_TOWNS */

			if (pkt_len > 1550) {
				printk("%s: The AT1700 claimed a very large packet, size %d.\n",
					   dev->name, pkt_len);
#ifndef CONFIG_X86_TOWNS /* refer fmv18x.c */
				/* Prime the FIFO and then flush the packet. */
				inw(ioaddr + DATAPORT); inw(ioaddr + DATAPORT);
#endif /* !CONFIG_X86_TOWNS */
				outb(0x05, ioaddr + RX_CTRL);
				dev->stats.rx_errors++;
				break;
			}
			skb = netdev_alloc_skb(dev, pkt_len + 3);
			if (skb == NULL) {
				printk("%s: Memory squeeze, dropping packet (len %d).\n",
					   dev->name, pkt_len);
#ifndef CONFIG_X86_TOWNS /* refer fmv18x.c */
				/* Prime the FIFO and then flush the packet. */
				inw(ioaddr + DATAPORT); inw(ioaddr + DATAPORT);
#endif /* !CONFIG_X86_TOWNS */
				outb(0x05, ioaddr + RX_CTRL);
				dev->stats.rx_dropped++;
				break;
			}
			skb_reserve(skb,2);

			insw(ioaddr + DATAPORT, skb_put(skb,pkt_len), (pkt_len + 1) >> 1);
			skb->protocol=eth_type_trans(skb, dev);
			netif_rx(skb);
			dev->stats.rx_packets++;
			dev->stats.rx_bytes += pkt_len;
		}
		if (--boguscount <= 0)
			break;
	}

	/* If any worth-while packets have been received, dev_rint()
	   has done a mark_bh(NET_BH) for us and will work on them
	   when we get to the bottom-half routine. */
	{
		int i;
		for (i = 0; i < 20; i++) {
			if ((inb(ioaddr + RX_MODE) & 0x40) == 0x40)
				break;
			inw(ioaddr + DATAPORT);				/* dummy status read */
			outb(0x05, ioaddr + RX_CTRL);
		}

#ifdef CONFIG_X86_TOWNS /* refer fmv18x.c */
		if (net_debug > 5  &&  i > 0)
#else /* CONFIG_X86_TOWNS */
		if (net_debug > 5)
#endif /* CONFIG_X86_TOWNS */
			printk("%s: Exint Rx packet with mode %02x after %d ticks.\n",
				   dev->name, inb(ioaddr + RX_MODE), i);
	}
}

/* The inverse routine to net_open(). */
static int net_close(struct net_device *dev)
{
	struct net_local *lp = netdev_priv(dev);
	int ioaddr = dev->base_addr;

	netif_stop_queue(dev);

	/* Set configuration register 0 to disable Tx and Rx. */
	outb(0xda, ioaddr + CONFIG_0);

	/* No statistic counters on the chip to update. */

	/* Disable the IRQ on boards of fmv18x where it is feasible. */
	if (lp->jumpered)
		outb(0x00, ioaddr + IOCONFIG1);

	/* Power-down the chip.  Green, green, green! */
	outb(0x00, ioaddr + CONFIG_1);
	return 0;
}

/*
  Set the multicast/promiscuous mode for this adaptor.
*/

static void
set_rx_mode(struct net_device *dev)
{
	int ioaddr = dev->base_addr;
	struct net_local *lp = netdev_priv(dev);
	unsigned char mc_filter[8];		 /* Multicast hash filter */
	unsigned long flags;

	if (dev->flags & IFF_PROMISC) {
		memset(mc_filter, 0xff, sizeof(mc_filter));
		outb(3, ioaddr + RX_MODE);	/* Enable promiscuous mode */
	} else if (netdev_mc_count(dev) > MC_FILTERBREAK ||
			   (dev->flags & IFF_ALLMULTI)) {
		/* Too many to filter perfectly -- accept all multicasts. */
		memset(mc_filter, 0xff, sizeof(mc_filter));
		outb(2, ioaddr + RX_MODE);	/* Use normal mode. */
	} else if (netdev_mc_empty(dev)) {
		memset(mc_filter, 0x00, sizeof(mc_filter));
		outb(1, ioaddr + RX_MODE);	/* Ignore almost all multicasts. */
	} else {
		struct netdev_hw_addr *ha;

		memset(mc_filter, 0, sizeof(mc_filter));
		netdev_for_each_mc_addr(ha, dev) {
			unsigned int bit =
				ether_crc_le(ETH_ALEN, ha->addr) >> 26;
			mc_filter[bit >> 3] |= (1 << bit);
		}
		outb(0x02, ioaddr + RX_MODE);	/* Use normal mode. */
	}

	spin_lock_irqsave (&lp->lock, flags);
	if (memcmp(mc_filter, lp->mc_filter, sizeof(mc_filter))) {
		int i;
		int saved_bank = inw(ioaddr + CONFIG_0);
		/* Switch to bank 1 and set the multicast table. */
		outw((saved_bank & ~0x0C00) | 0x0480, ioaddr + CONFIG_0);
		for (i = 0; i < 8; i++)
			outb(mc_filter[i], ioaddr + PORT_OFFSET(8 + i));
		memcpy(lp->mc_filter, mc_filter, sizeof(mc_filter));
		outw(saved_bank, ioaddr + CONFIG_0);
	}
	spin_unlock_irqrestore (&lp->lock, flags);
}

#ifndef MODULE
/**
 *	netdev_boot_setup_add	- add new setup entry
 *	@name: name of the device
 *	@map: configured settings for the device
 *
 *	Adds new setup entry to the dev_boot_setup list.  The function
 *	returns 0 on error and 1 on success.  This is a generic routine to
 *	all netdevices.
 */
static int netdev_boot_setup_add(char *name, struct ifmap *map)
{
	struct netdev_boot_setup *s;
	int i;

	s = dev_boot_setup;
	for (i = 0; i < NETDEV_BOOT_SETUP_MAX; i++) {
		if (s[i].name[0] == '\0' || s[i].name[0] == ' ') {
			strscpy_pad(s[i].name, name);
			memcpy(&s[i].map, map, sizeof(s[i].map));
			break;
		}
	}

	return i >= NETDEV_BOOT_SETUP_MAX ? 0 : 1;
}

/**
 * netdev_boot_base	- get address from boot time settings
 * @prefix: prefix for network device
 * @unit: id for network device
 *
 * Check boot time settings for the base address of device.
 * The found settings are set for the device to be used
 * later in the device probing.
 * Returns 0 if no settings found.
 */
static unsigned long netdev_boot_base(const char *prefix, int unit)
{
	const struct netdev_boot_setup *s = dev_boot_setup;
	char name[IFNAMSIZ];
	int i;

	sprintf(name, "%s%d", prefix, unit);

	/*
	 * If device already registered then return base of 1
	 * to indicate not to probe for this interface
	 */
	if (__dev_get_by_name(&init_net, name))
		return 1;

	for (i = 0; i < NETDEV_BOOT_SETUP_MAX; i++)
		if (!strcmp(name, s[i].name))
			return s[i].map.base_addr;
	return 0;
}

/*
 * Saves at boot time configured settings for any netdevice.
 */
static int __init netdev_boot_setup(char *str)
{
	int ints[5];
	struct ifmap map;

	str = get_options(str, ARRAY_SIZE(ints), ints);
	if (!str || !*str)
		return 0;

	/* Save settings */
	memset(&map, 0, sizeof(map));
	if (ints[0] > 0)
		map.irq = ints[1];
	if (ints[0] > 1)
		map.base_addr = ints[2];
	if (ints[0] > 2)
		map.mem_start = ints[3];
	if (ints[0] > 3)
		map.mem_end = ints[4];

	/* Add new entry to the list */
	return netdev_boot_setup_add(str, &map);
}

__setup("netdev=", netdev_boot_setup);

static int __init ether_boot_setup(char *str)
{
	return netdev_boot_setup(str);
}
__setup("ether=", ether_boot_setup);

/* A unified ethernet device probe.  This is the easiest way to have every
 * ethernet adaptor have the name "eth[0123...]".
 */

struct devprobe2 {
	struct net_device *(*probe)(int unit);
	int status;	/* non-zero if autoprobe has failed */
};

static int __init probe_list2(int unit, struct devprobe2 *p, int autoprobe)
{
	struct net_device *dev;

	for (; p->probe; p++) {
		if (autoprobe && p->status)
			continue;
		dev = p->probe(unit);
		if (!IS_ERR(dev))
			return 0;
		if (autoprobe)
			p->status = PTR_ERR(dev);
	}
	return -ENODEV;
}

/* ISA probes that touch addresses < 0x400 (including those that also
 * look for EISA/PCI cards in addition to ISA cards).
 */
static struct devprobe2 isa_probes[] __initdata = {
	{at1700_probe, 0},
	{NULL, 0},
};

/* Unified ethernet device probe, segmented per architecture and
 * per bus interface. This drives the legacy devices only for now.
 */

static void __init ethif_probe2(int unit)
{
	unsigned long base_addr = netdev_boot_base("eth", unit);

	if (base_addr == 1)
		return;

	probe_list2(unit, isa_probes, base_addr == 0);
}

/*  Statically configured drivers -- order matters here. */
static int __init net_olddevs_init(void)
{
	int num;

	for (num = 0; num < 8; ++num)
		ethif_probe2(num);

	return 0;
}

static int __init at1700_init(void)
{
	net_olddevs_init();

	return 0;
}
module_init(at1700_init);
#endif


#ifdef MODULE
static struct net_device *dev_at1700;

module_param(io, int, 0);
module_param(irq, int, 0);
module_param(net_debug, int, 0);
MODULE_PARM_DESC(io, "AT1700/FMV18X I/O base address");
MODULE_PARM_DESC(irq, "AT1700/FMV18X IRQ number");
MODULE_PARM_DESC(net_debug, "AT1700/FMV18X debug level (0-6)");
MODULE_DESCRIPTION("A network device driver for  the Allied Telesis AT1700");
MODULE_LICENSE("GPL");

static int __init at1700_module_init(void)
{
	if (io == 0)
		printk("at1700: You should not use auto-probing with insmod!\n");
	dev_at1700 = at1700_probe(-1);
	if (IS_ERR(dev_at1700))
		return PTR_ERR(dev_at1700);
	return 0;
}

static void __exit at1700_module_exit(void)
{
	unregister_netdev(dev_at1700);
	cleanup_card(dev_at1700);
	free_netdev(dev_at1700);
}
module_init(at1700_module_init);
module_exit(at1700_module_exit);
#endif /* MODULE */
