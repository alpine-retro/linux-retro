// SPDX-License-Identifier: GPL-2.0-only
/*
 * PC-98 C-Bus SONIC Ethernet boards (NEC PC-9801-83/84/103/104 and
 * compatible) driver.
 *
 * The boards put a National Semiconductor DP8393X SONIC behind an
 * indirect register window and decode an 8 KiB window into the 128 KiB
 * packet memory of the card.  The SONIC only ever addresses that local
 * memory, so packet data and descriptors are accessed through the
 * banked window rather than by DMA into host memory.
 */

#include <linux/delay.h>
#include <linux/etherdevice.h>
#include <linux/highmem.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/skbuff.h>
#include <linux/spinlock.h>

#include <asm/pc98_cbus.h>

#define SONIC98_PORT_DATA	0
#define SONIC98_PORT_DATA_B	1
#define SONIC98_PORT_ADDR	3

/* SONIC registers, selected through the address port */
#define SONIC98_CR		0x00
#define SONIC98_DCR		0x01
#define SONIC98_RCR		0x02
#define SONIC98_TCR		0x03
#define SONIC98_IMR		0x04
#define SONIC98_ISR		0x05
#define SONIC98_UTDA		0x06
#define SONIC98_CTDA		0x07
#define SONIC98_URDA		0x0d
#define SONIC98_CRDA		0x0e
#define SONIC98_EOBC		0x13
#define SONIC98_URRA		0x14
#define SONIC98_RSA		0x15
#define SONIC98_REA		0x16
#define SONIC98_RRP		0x17
#define SONIC98_RWP		0x18
#define SONIC98_CDP		0x26
#define SONIC98_CDC		0x27
#define SONIC98_RSC		0x2b
#define SONIC98_CRCT		0x2c
#define SONIC98_FAET		0x2d
#define SONIC98_MPT		0x2e
#define SONIC98_DCR2		0x3f

/* NEC-specific registers, byte-wide */
#define SONIC98_MEMBS		0x80
#define SONIC98_MEMSEL		0x82
#define SONIC98_IRQSEL		0x84
#define SONIC98_EEP		0x86
#define SONIC98_IDENT		0x88

/* command register */
#define SONIC98_CR_LCAM		0x0200
#define SONIC98_CR_RRRA		0x0100
#define SONIC98_CR_RST		0x0080
#define SONIC98_CR_STP		0x0010
#define SONIC98_CR_RXEN		0x0008
#define SONIC98_CR_RXDIS	0x0004
#define SONIC98_CR_TXP		0x0002

/* data configuration register */
#define SONIC98_DCR_SYNC	0x0400
#define SONIC98_DCR_DMABLOCK	0x0010
#define SONIC98_DCR_RFT16	0x0008
#define SONIC98_DCR_TFT28	0x0003
#define SONIC98_DCR_DEFAULT	(SONIC98_DCR_SYNC | SONIC98_DCR_DMABLOCK | \
				 SONIC98_DCR_RFT16 | SONIC98_DCR_TFT28)

/* receive control register */
#define SONIC98_RCR_BRD		0x2000
#define SONIC98_RCR_PRO		0x1000
#define SONIC98_RCR_AMC		0x0800
#define SONIC98_RCR_MC		0x0100
#define SONIC98_RCR_BC		0x0080
#define SONIC98_RCR_LPKT	0x0040
#define SONIC98_RCR_CRCR	0x0008
#define SONIC98_RCR_FAER	0x0004
#define SONIC98_RCR_PRX		0x0001

/* transmit control register, as reported after a transmission */
#define SONIC98_TCR_EXD		0x0400
#define SONIC98_TCR_DEF		0x0200
#define SONIC98_TCR_NCRS	0x0100
#define SONIC98_TCR_CRSL	0x0080
#define SONIC98_TCR_EXC		0x0040
#define SONIC98_TCR_OWC		0x0020
#define SONIC98_TCR_PMB		0x0008
#define SONIC98_TCR_FU		0x0004
#define SONIC98_TCR_BCM		0x0002
#define SONIC98_TCR_PTX		0x0001
#define SONIC98_TCR_COLL	0xf000

/* interrupt status (and mask) register */
#define SONIC98_ISR_BR		0x4000
#define SONIC98_ISR_HBL		0x2000
#define SONIC98_ISR_LCD		0x1000
#define SONIC98_ISR_PINT	0x0800
#define SONIC98_ISR_PKTRX	0x0400
#define SONIC98_ISR_TXDN	0x0200
#define SONIC98_ISR_TXER	0x0100
#define SONIC98_ISR_TC		0x0080
#define SONIC98_ISR_RDE		0x0040
#define SONIC98_ISR_RBE		0x0020
#define SONIC98_ISR_RBAE	0x0010
#define SONIC98_ISR_CRC		0x0008
#define SONIC98_ISR_FAE		0x0004
#define SONIC98_ISR_MP		0x0002
#define SONIC98_ISR_RFO		0x0001
#define SONIC98_ISR_ALL		0x7fff
#define SONIC98_IMR_DEFAULT	(SONIC98_ISR_PKTRX | SONIC98_ISR_TXDN | \
				 SONIC98_ISR_TXER | SONIC98_ISR_RBE | \
				 SONIC98_ISR_RDE | SONIC98_ISR_RBAE | \
				 SONIC98_ISR_CRC | SONIC98_ISR_FAE | \
				 SONIC98_ISR_MP | SONIC98_ISR_RFO)

/* memory bank select */
#define SONIC98_MEMBS_ENABLE	0x01

/* serial EEPROM access */
#define SONIC98_EEP_DI		0x10
#define SONIC98_EEP_CS		0x20
#define SONIC98_EEP_SK		0x40
#define SONIC98_EEP_DO		0x80
#define SONIC98_EEP_DELAY	10

/* bus/mode identification register */
#define SONIC98_IDENT_LEGACY_CBUS	0x05
#define SONIC98_IDENT_PNP_CBUS		0x15

/*
 * Packet memory layout, in bytes of the 128 KiB card SRAM.  The
 * descriptors and the receive buffer area must stay below 64 KiB
 * because the ring pointers are 16 bits wide.
 */
#define SONIC98_MEM_SIZE	0x2000
#define SONIC98_BANK_SIZE	0x2000
#define SONIC98_NBANKS		16
#define SONIC98_NRRA		32
#define SONIC98_NRDA		16
#define SONIC98_NTDA		16

#define SONIC98_RRA_BASE	0x0000
#define SONIC98_CDA_BASE	0x0200
#define SONIC98_TDA_BASE	0x0400
#define SONIC98_RDA_BASE	0x0500
#define SONIC98_RXBUF_BASE	0x2000
#define SONIC98_RXBUF_STRIDE	0x0800
#define SONIC98_RXBUF_SIZE	1520
#define SONIC98_TXBUF_BASE	0xa000
#define SONIC98_TXBUF_STRIDE	0x0600
#define SONIC98_TXBUF_SIZE	1536

#define SONIC98_RRA_WORDS	4
#define SONIC98_RDA_WORDS	7
#define SONIC98_TDA_WORDS	8
#define SONIC98_CAM_ENTRIES	16
#define SONIC98_EOL		0x0001

/* receive descriptor fields */
#define SONIC98_RDA_STATUS	0
#define SONIC98_RDA_BYTECOUNT	1
#define SONIC98_RDA_PTRLO	2
#define SONIC98_RDA_PTRHI	3
#define SONIC98_RDA_SEQNO	4
#define SONIC98_RDA_LINK	5
#define SONIC98_RDA_INUSE	6

/* transmit descriptor fields */
#define SONIC98_TDA_STATUS	0
#define SONIC98_TDA_CONFIG	1
#define SONIC98_TDA_PKTSIZE	2
#define SONIC98_TDA_FRAGCNT	3
#define SONIC98_TDA_FPTRLO	4
#define SONIC98_TDA_FPTRHI	5
#define SONIC98_TDA_FSIZE	6
#define SONIC98_TDA_LINK	7

struct sonic98_priv {
	struct pc98_cbus_io io;
	void __iomem *window;
	unsigned long mem_addr;
	const char *board;
	spinlock_t lock;	/* protects the window and the ring state */
	int bank;
	struct sk_buff *tx_skb[SONIC98_NTDA];
	int tx_eol;
	int tx_clean;
	int rx_next;
	int rx_eol;
	int rra_write;
};

static const unsigned int sonic98_offsets[] = { 0, 1, 2, 3, 4, 5 };

static const s8 sonic98_irq_code[16] = {
	-1, -1, -1, 0, -1, 1, 2, -1, -1, 3, 4, -1, 5, 6, -1, -1
};

static unsigned int sonic98_io = 0x888;
static int sonic98_irq = 6;
static unsigned long sonic98_mem = 0xc0000;

module_param_hw(sonic98_io, uint, ioport, 0444);
module_param_hw(sonic98_irq, int, irq, 0444);
module_param_hw(sonic98_mem, ulong, iomem, 0444);
MODULE_PARM_DESC(sonic98_io, "I/O window base of the C-Bus SONIC board");
MODULE_PARM_DESC(sonic98_irq, "Interrupt line of the C-Bus SONIC board");
MODULE_PARM_DESC(sonic98_mem, "8 KB memory window of the C-Bus SONIC board");

static void sonic98_reg_write(struct sonic98_priv *p, u8 reg, u16 val)
{
	pc98_cbus_outb(&p->io, SONIC98_PORT_ADDR, reg);
	pc98_cbus_outw(&p->io, SONIC98_PORT_DATA, val);
}

static u16 sonic98_reg_read(struct sonic98_priv *p, u8 reg)
{
	pc98_cbus_outb(&p->io, SONIC98_PORT_ADDR, reg);
	return pc98_cbus_inw(&p->io, SONIC98_PORT_DATA);
}

static void sonic98_reg_write_byte(struct sonic98_priv *p, u8 reg, u8 val)
{
	pc98_cbus_outb(&p->io, SONIC98_PORT_ADDR, reg);
	pc98_cbus_outb(&p->io, SONIC98_PORT_DATA_B, val);
}

static u8 sonic98_reg_read_byte(struct sonic98_priv *p, u8 reg)
{
	pc98_cbus_outb(&p->io, SONIC98_PORT_ADDR, reg);
	return pc98_cbus_inb(&p->io, SONIC98_PORT_DATA_B);
}

static void sonic98_select_bank(struct sonic98_priv *p, unsigned int bank)
{
	if (p->bank != bank) {
		sonic98_reg_write_byte(p, SONIC98_MEMBS,
				       (bank << 2) | SONIC98_MEMBS_ENABLE);
		p->bank = bank;
	}
}

static void sonic98_write16(struct sonic98_priv *p, u32 addr, u16 val)
{
	sonic98_select_bank(p, addr >> 13);
	iowrite16(val, p->window + (addr & (SONIC98_BANK_SIZE - 1)));
}

static u16 sonic98_read16(struct sonic98_priv *p, u32 addr)
{
	sonic98_select_bank(p, addr >> 13);
	return ioread16(p->window + (addr & (SONIC98_BANK_SIZE - 1)));
}

/* Copy into the card SRAM; addresses and lengths may be odd. */
static void sonic98_copy_to_card(struct sonic98_priv *p, u32 addr,
				 const u8 *src, unsigned int len)
{
	while (len) {
		unsigned int off = addr & (SONIC98_BANK_SIZE - 1);
		unsigned int n = min_t(unsigned int, len,
				       SONIC98_BANK_SIZE - off);
		unsigned int words, i;

		sonic98_select_bank(p, addr >> 13);

		if (off & 1) {
			u16 v = ioread16(p->window + off - 1);

			iowrite16((v & 0xff00) | src[0],
				  p->window + off - 1);
			addr++;
			src++;
			len--;
			continue;
		}

		words = n >> 1;
		for (i = 0; i < words; i++) {
			u16 v = src[0] | (src[1] << 8);

			iowrite16(v, p->window + off);
			off += 2;
			src += 2;
			addr += 2;
		}
		len -= words * 2;
		n -= words * 2;
		if (n) {
			u16 v = ioread16(p->window + off);

			iowrite16((v & 0xff00) | src[0],
				  p->window + off);
			addr++;
			src++;
			len--;
		}
	}
}

static void sonic98_copy_from_card(struct sonic98_priv *p, u8 *dst, u32 addr,
				   unsigned int len)
{
	while (len) {
		unsigned int off = addr & (SONIC98_BANK_SIZE - 1);
		unsigned int n = min_t(unsigned int, len,
				       SONIC98_BANK_SIZE - off);
		unsigned int words, i;

		sonic98_select_bank(p, addr >> 13);

		if (off & 1) {
			u16 v = ioread16(p->window + off - 1);

			*dst++ = v >> 8;
			addr++;
			len--;
			continue;
		}

		words = n >> 1;
		for (i = 0; i < words; i++) {
			u16 v = ioread16(p->window + off);

			dst[0] = v;
			dst[1] = v >> 8;
			dst += 2;
			off += 2;
			addr += 2;
		}
		len -= words * 2;
		n -= words * 2;
		if (n) {
			u16 v = ioread16(p->window + off);

			*dst++ = v;
			addr++;
			len--;
		}
	}
}

static void sonic98_eeprom_write(struct sonic98_priv *p, u8 value)
{
	sonic98_reg_write_byte(p, SONIC98_EEP, value);
	udelay(SONIC98_EEP_DELAY);
}

static u8 sonic98_eeprom_read_reg(struct sonic98_priv *p)
{
	return sonic98_reg_read_byte(p, SONIC98_EEP);
}

static u8 sonic98_eeprom_shift_in(struct sonic98_priv *p)
{
	u8 value = 0;
	unsigned int bit;

	for (bit = 0x80; bit; bit >>= 1) {
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_SK);
		sonic98_eeprom_write(p, SONIC98_EEP_CS);
		if (sonic98_eeprom_read_reg(p) & SONIC98_EEP_DO)
			value |= bit;
	}
	return value;
}

/* Read the 64x16 microwire EEPROM two bytes at a time. */
static void sonic98_eeprom_read(struct sonic98_priv *p, u8 *data)
{
	unsigned int n, bit;

	for (n = 0; n < 16; n++) {
		sonic98_eeprom_write(p, 0);
		sonic98_eeprom_write(p, SONIC98_EEP_CS);
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_SK);
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_DI);
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_SK |
					SONIC98_EEP_DI);
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_DI);
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_SK |
					SONIC98_EEP_DI);
		sonic98_eeprom_write(p, SONIC98_EEP_CS);
		sonic98_eeprom_write(p, SONIC98_EEP_CS | SONIC98_EEP_SK);

		for (bit = 0x20; bit; bit >>= 1) {
			u8 value = SONIC98_EEP_CS | ((n & bit) ?
						     SONIC98_EEP_DI : 0);

			sonic98_eeprom_write(p, value);
			sonic98_eeprom_write(p, value | SONIC98_EEP_SK);
		}

		sonic98_eeprom_write(p, SONIC98_EEP_CS);
		(void)sonic98_eeprom_read_reg(p);
		*data++ = sonic98_eeprom_shift_in(p);
		*data++ = sonic98_eeprom_shift_in(p);
		sonic98_eeprom_write(p, 0);
	}
}

static const char *sonic98_board_name(const u8 *addr)
{
	u32 vendor = (addr[0] << 16) | (addr[1] << 8) | addr[2];
	u8 series = addr[3];
	bool plus = addr[4] & 0x80;

	if (vendor != 0x00004c)
		return "C-Bus SONIC Ethernet";

	switch (series) {
	case 0xa5:
		return plus ? "NEC PC-9801-84" : "NEC PC-9801-83";
	case 0x0d:
	case 0x3d:
		return plus ? "NEC PC-9801-104" : "NEC PC-9801-103";
	case 0xd5:
	case 0x6d:
		return plus ? "NEC PC-9801N-J02R" : "NEC PC-9801N-J02";
	default:
		return "NEC PC-9801 series Ethernet";
	}
}

static bool sonic98_read_mac(struct net_device *dev, u8 *eeprom)
{
	struct sonic98_priv *p = netdev_priv(dev);
	u8 sum = 0;
	unsigned int i;

	sonic98_eeprom_read(p, eeprom);

	for (i = 6; i < 14; i++)
		sum ^= eeprom[i];

	if (sum != eeprom[14]) {
		netdev_err(dev, "station address EEPROM checksum mismatch (0x%02x != 0x%02x)\n",
			   sum, eeprom[14]);
		return false;
	}
	if (!is_valid_ether_addr(&eeprom[8])) {
		netdev_err(dev, "invalid station address %pM in EEPROM\n",
			   &eeprom[8]);
		return false;
	}
	return true;
}

static bool sonic98_memtest(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned int bank, i;

	for (bank = 0; bank < SONIC98_NBANKS; bank++) {
		sonic98_select_bank(p, bank);
		for (i = 0; i < 64; i++)
			iowrite16((bank << 12) | (i << 5),
				  p->window + i * 128);
	}

	for (bank = 0; bank < SONIC98_NBANKS; bank++) {
		sonic98_select_bank(p, bank);
		for (i = 0; i < 64; i++) {
			u16 want = (bank << 12) | (i << 5);
			u16 got = ioread16(p->window + i * 128);

			if (got != want) {
				netdev_err(dev, "packet memory check failed at bank %u offset 0x%x (0x%04x != 0x%04x)\n",
					   bank, i * 128, got, want);
				return false;
			}
		}
	}
	return true;
}

static int sonic98_wait_command(struct sonic98_priv *p, u16 command)
{
	unsigned int i;

	for (i = 0; i < 1000; i++) {
		if (!(sonic98_reg_read(p, SONIC98_CR) & command))
			return 0;
		udelay(10);
	}
	return -ETIMEDOUT;
}

static void sonic98_init_rings(struct sonic98_priv *p)
{
	unsigned int i, j;
	u16 link;

	for (j = 0; j < SONIC98_NRRA; j++) {
		u32 addr = SONIC98_RRA_BASE + j * SONIC98_RRA_WORDS * 2;
		u32 buf = SONIC98_RXBUF_BASE +
			  (j & (SONIC98_NRDA - 1)) * SONIC98_RXBUF_STRIDE;

		sonic98_write16(p, addr + 0, buf & 0xffff);
		sonic98_write16(p, addr + 2, buf >> 16);
		sonic98_write16(p, addr + 4, SONIC98_RXBUF_SIZE >> 1);
		sonic98_write16(p, addr + 6, 0);
	}

	for (i = 0; i < SONIC98_NRDA; i++) {
		u32 addr = SONIC98_RDA_BASE + i * SONIC98_RDA_WORDS * 2;

		sonic98_write16(p, addr + SONIC98_RDA_STATUS * 2, 0);
		sonic98_write16(p, addr + SONIC98_RDA_BYTECOUNT * 2, 0);
		sonic98_write16(p, addr + SONIC98_RDA_PTRLO * 2, 0);
		sonic98_write16(p, addr + SONIC98_RDA_PTRHI * 2, 0);
		sonic98_write16(p, addr + SONIC98_RDA_SEQNO * 2, 0);
		if (i == SONIC98_NRDA - 1)
			link = SONIC98_RDA_BASE | SONIC98_EOL;
		else
			link = addr + SONIC98_RDA_WORDS * 2;
		sonic98_write16(p, addr + SONIC98_RDA_LINK * 2, link);
		sonic98_write16(p, addr + SONIC98_RDA_INUSE * 2, 1);
	}

	for (i = 0; i < SONIC98_NTDA; i++) {
		u32 addr = SONIC98_TDA_BASE + i * SONIC98_TDA_WORDS * 2;

		sonic98_write16(p, addr + SONIC98_TDA_STATUS * 2, 0);
		sonic98_write16(p, addr + SONIC98_TDA_CONFIG * 2, 0);
		sonic98_write16(p, addr + SONIC98_TDA_PKTSIZE * 2, 0);
		sonic98_write16(p, addr + SONIC98_TDA_FRAGCNT * 2, 0);
		sonic98_write16(p, addr + SONIC98_TDA_FPTRLO * 2, 0);
		sonic98_write16(p, addr + SONIC98_TDA_FPTRHI * 2, 0);
		sonic98_write16(p, addr + SONIC98_TDA_FSIZE * 2, 0);
		link = SONIC98_TDA_BASE +
		       ((i + 1) % SONIC98_NTDA) * SONIC98_TDA_WORDS * 2;
		sonic98_write16(p, addr + SONIC98_TDA_LINK * 2, link);
	}
}

static void sonic98_cam_entry(struct sonic98_priv *p, unsigned int entry,
			      const u8 *addr)
{
	u32 base = SONIC98_CDA_BASE + entry * 4 * 2;

	sonic98_write16(p, base + 0, entry);
	sonic98_write16(p, base + 2, (addr[5] << 8) | addr[4]);
	sonic98_write16(p, base + 4, (addr[3] << 8) | addr[2]);
	sonic98_write16(p, base + 6, (addr[1] << 8) | addr[0]);
}

static void sonic98_load_cam(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	struct netdev_hw_addr *ha;
	u16 enable = 1;
	unsigned int entry = 1;
	unsigned int i;

	sonic98_cam_entry(p, 0, dev->dev_addr);

	if (!(dev->flags & IFF_ALLMULTI)) {
		netdev_for_each_mc_addr(ha, dev) {
			if (entry == SONIC98_CAM_ENTRIES)
				break;
			sonic98_cam_entry(p, entry, ha->addr);
			enable |= 1 << entry;
			entry++;
		}
	}

	sonic98_write16(p, SONIC98_CDA_BASE + SONIC98_CAM_ENTRIES * 4 * 2,
			enable);

	sonic98_reg_write(p, SONIC98_CDP, SONIC98_CDA_BASE);
	sonic98_reg_write(p, SONIC98_CDC, SONIC98_CAM_ENTRIES);
	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_LCAM);
	if (sonic98_wait_command(p, SONIC98_CR_LCAM))
		netdev_warn(dev, "CAM load timed out\n");

	for (i = 0; i < 1000; i++) {
		if (sonic98_reg_read(p, SONIC98_ISR) & SONIC98_ISR_LCD)
			break;
		udelay(10);
	}
	sonic98_reg_write(p, SONIC98_ISR, SONIC98_ISR_LCD);
}

static u16 sonic98_rx_control(struct net_device *dev)
{
	struct netdev_hw_addr *ha;
	unsigned int count = 0;
	u16 rcr = SONIC98_RCR_BRD;

	if (dev->flags & IFF_PROMISC)
		rcr |= SONIC98_RCR_PRO;
	if (dev->flags & IFF_ALLMULTI) {
		rcr |= SONIC98_RCR_AMC;
	} else {
		netdev_for_each_mc_addr(ha, dev) {
			if (++count == SONIC98_CAM_ENTRIES) {
				rcr |= SONIC98_RCR_AMC;
				break;
			}
		}
	}
	return rcr;
}

static void sonic98_chip_stop(struct sonic98_priv *p)
{
	unsigned int i;

	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_RST);
	sonic98_reg_write(p, SONIC98_IMR, 0);
	sonic98_reg_write(p, SONIC98_ISR, SONIC98_ISR_ALL);

	for (i = 0; i < SONIC98_NTDA; i++) {
		if (p->tx_skb[i]) {
			dev_kfree_skb_any(p->tx_skb[i]);
			p->tx_skb[i] = NULL;
		}
	}
	p->tx_eol = SONIC98_NTDA - 1;
	p->tx_clean = 0;
}

static void sonic98_chip_init(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);

	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_RST);
	udelay(100);

	sonic98_reg_write(p, SONIC98_DCR, SONIC98_DCR_DEFAULT);
	sonic98_reg_write(p, SONIC98_DCR2, 0);
	sonic98_reg_write(p, SONIC98_RCR, sonic98_rx_control(dev));
	sonic98_reg_write(p, SONIC98_TCR, 0);
	sonic98_reg_write(p, SONIC98_IMR, 0);
	sonic98_reg_write(p, SONIC98_ISR, SONIC98_ISR_ALL);
	sonic98_reg_write(p, SONIC98_CRCT, 0xffff);
	sonic98_reg_write(p, SONIC98_FAET, 0xffff);
	sonic98_reg_write(p, SONIC98_MPT, 0xffff);

	sonic98_init_rings(p);

	sonic98_reg_write(p, SONIC98_EOBC, (SONIC98_RXBUF_SIZE >> 1) - 1);
	sonic98_reg_write(p, SONIC98_URRA, 0);
	sonic98_reg_write(p, SONIC98_RSA, SONIC98_RRA_BASE);
	sonic98_reg_write(p, SONIC98_REA,
			  SONIC98_RRA_BASE + SONIC98_NRRA *
			  SONIC98_RRA_WORDS * 2);
	sonic98_reg_write(p, SONIC98_RRP, SONIC98_RRA_BASE);
	sonic98_reg_write(p, SONIC98_RWP,
			  SONIC98_RRA_BASE + SONIC98_NRDA *
			  SONIC98_RRA_WORDS * 2);
	sonic98_reg_write(p, SONIC98_RSC, 0);
	sonic98_reg_write(p, SONIC98_URDA, 0);
	sonic98_reg_write(p, SONIC98_CRDA, SONIC98_RDA_BASE);
	sonic98_reg_write(p, SONIC98_UTDA, 0);
	sonic98_reg_write(p, SONIC98_CTDA, SONIC98_TDA_BASE);
	sonic98_reg_write(p, SONIC98_CDP, SONIC98_CDA_BASE);
	sonic98_reg_write(p, SONIC98_CDC, SONIC98_CAM_ENTRIES);

	sonic98_reg_write(p, SONIC98_CR, 0);
	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_RRRA);
	if (sonic98_wait_command(p, SONIC98_CR_RRRA))
		netdev_warn(dev, "receive resource load timed out\n");

	sonic98_load_cam(dev);

	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_RXEN);
	sonic98_reg_write(p, SONIC98_IMR, SONIC98_IMR_DEFAULT);

	p->tx_eol = SONIC98_NTDA - 1;
	p->tx_clean = 0;
	p->rx_next = 0;
	p->rx_eol = SONIC98_NRDA - 1;
	p->rra_write = SONIC98_NRDA;
}

static void sonic98_tda_write(struct sonic98_priv *p, unsigned int entry,
			      unsigned int field, u16 val)
{
	sonic98_write16(p, SONIC98_TDA_BASE + entry * SONIC98_TDA_WORDS * 2 +
			field * 2, val);
}

static u16 sonic98_tda_read(struct sonic98_priv *p, unsigned int entry,
			    unsigned int field)
{
	return sonic98_read16(p, SONIC98_TDA_BASE +
			      entry * SONIC98_TDA_WORDS * 2 + field * 2);
}

static void sonic98_rda_write(struct sonic98_priv *p, unsigned int entry,
			      unsigned int field, u16 val)
{
	sonic98_write16(p, SONIC98_RDA_BASE + entry * SONIC98_RDA_WORDS * 2 +
			field * 2, val);
}

static u16 sonic98_rda_read(struct sonic98_priv *p, unsigned int entry,
			    unsigned int field)
{
	return sonic98_read16(p, SONIC98_RDA_BASE +
			      entry * SONIC98_RDA_WORDS * 2 + field * 2);
}

static void sonic98_tx_done(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	int entry = p->tx_clean;
	bool freed = false;

	while (p->tx_skb[entry]) {
		u16 status = sonic98_tda_read(p, entry, SONIC98_TDA_STATUS);
		u16 size;

		if (!status)
			break;

		size = sonic98_tda_read(p, entry, SONIC98_TDA_PKTSIZE);

		if (status & SONIC98_TCR_PTX) {
			dev->stats.tx_packets++;
			dev->stats.tx_bytes += size;
		} else {
			dev->stats.tx_errors++;
			if (status & (SONIC98_TCR_EXD | SONIC98_TCR_EXC |
				      SONIC98_TCR_BCM))
				dev->stats.tx_aborted_errors++;
			if (status & (SONIC98_TCR_NCRS | SONIC98_TCR_CRSL))
				dev->stats.tx_carrier_errors++;
			if (status & SONIC98_TCR_OWC)
				dev->stats.tx_window_errors++;
			if (status & SONIC98_TCR_FU)
				dev->stats.tx_fifo_errors++;
		}

		dev->stats.collisions += (status & SONIC98_TCR_COLL) >> 12;
		if (status & SONIC98_TCR_EXC)
			dev->stats.collisions += 16;

		dev_consume_skb_irq(p->tx_skb[entry]);
		p->tx_skb[entry] = NULL;
		freed = true;

		if (sonic98_tda_read(p, entry, SONIC98_TDA_LINK) &
		    SONIC98_EOL) {
			entry = (entry + 1) & (SONIC98_NTDA - 1);
			break;
		}
		entry = (entry + 1) & (SONIC98_NTDA - 1);
	}

	p->tx_clean = entry;
	if (freed)
		netif_wake_queue(dev);
}

static void sonic98_tx_error(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	u16 tcr = sonic98_reg_read(p, SONIC98_TCR);

	if (tcr & (SONIC98_TCR_EXD | SONIC98_TCR_EXC | SONIC98_TCR_FU |
		   SONIC98_TCR_BCM)) {
		netif_stop_queue(dev);
		sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_TXP);
	}
}

static void sonic98_rx(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	int entry = p->rx_next;
	int prev = p->rx_eol;
	bool rbe = false;

	while (!sonic98_rda_read(p, entry, SONIC98_RDA_INUSE)) {
		u16 status = sonic98_rda_read(p, entry, SONIC98_RDA_STATUS);
		u16 bytecount = sonic98_rda_read(p, entry,
						 SONIC98_RDA_BYTECOUNT);
		u16 ptr = sonic98_rda_read(p, entry, SONIC98_RDA_PTRLO);
		u16 seq = sonic98_rda_read(p, entry, SONIC98_RDA_SEQNO);
		u32 addr;

		addr = SONIC98_RXBUF_BASE +
		       ((seq >> 8) & (SONIC98_NRDA - 1)) *
		       SONIC98_RXBUF_STRIDE +
		       (ptr & (SONIC98_RXBUF_STRIDE - 1));

		if ((status & (SONIC98_RCR_PRX | SONIC98_RCR_LPKT)) ==
		    (SONIC98_RCR_PRX | SONIC98_RCR_LPKT)) {
			int len = bytecount - 4;

			if (len < ETH_HLEN || len > SONIC98_RXBUF_SIZE - 4) {
				dev->stats.rx_length_errors++;
				dev->stats.rx_errors++;
			} else {
				struct sk_buff *skb;

				skb = netdev_alloc_skb(dev, len + 2);
				if (!skb) {
					dev->stats.rx_dropped++;
				} else {
					skb_reserve(skb, 2);
					sonic98_copy_from_card(p,
							       skb_put(skb, len),
							       addr, len);
					skb->protocol = eth_type_trans(skb,
								       dev);
					dev->stats.rx_packets++;
					dev->stats.rx_bytes += len;
					netif_rx(skb);
				}
			}
		} else {
			dev->stats.rx_errors++;
			if (status & SONIC98_RCR_CRCR)
				dev->stats.rx_crc_errors++;
			if (status & SONIC98_RCR_FAER)
				dev->stats.rx_frame_errors++;
		}

		sonic98_rda_write(p, entry, SONIC98_RDA_STATUS, 0);
		sonic98_rda_write(p, entry, SONIC98_RDA_INUSE, 1);

		if (status & SONIC98_RCR_LPKT) {
			p->rra_write = (p->rra_write + 1) &
				       (SONIC98_NRRA - 1);
			sonic98_reg_write(p, SONIC98_RWP,
					  SONIC98_RRA_BASE +
					  p->rra_write * SONIC98_RRA_WORDS * 2);
			/* Re-arm the resource engine once a buffer is back. */
			if (sonic98_reg_read(p, SONIC98_ISR) &
			    SONIC98_ISR_RBE)
				rbe = true;
		}

		prev = entry;
		entry = (entry + 1) & (SONIC98_NRDA - 1);
	}

	p->rx_next = entry;

	if (prev != p->rx_eol) {
		sonic98_rda_write(p, prev, SONIC98_RDA_LINK,
				  sonic98_rda_read(p, prev, SONIC98_RDA_LINK) |
				  SONIC98_EOL);
		sonic98_rda_write(p, p->rx_eol, SONIC98_RDA_LINK,
				  sonic98_rda_read(p, p->rx_eol,
						   SONIC98_RDA_LINK) &
				  ~SONIC98_EOL);
		p->rx_eol = prev;
	}

	if (rbe)
		sonic98_reg_write(p, SONIC98_ISR, SONIC98_ISR_RBE);
}

static irqreturn_t sonic98_interrupt(int irq, void *dev_id)
{
	struct net_device *dev = dev_id;
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned long flags;
	u16 status;

	spin_lock_irqsave(&p->lock, flags);

	status = sonic98_reg_read(p, SONIC98_ISR) & SONIC98_IMR_DEFAULT;
	if (!status) {
		spin_unlock_irqrestore(&p->lock, flags);
		return IRQ_NONE;
	}

	do {
		sonic98_reg_write(p, SONIC98_ISR, status);

		if (status & SONIC98_ISR_PKTRX)
			sonic98_rx(dev);
		if (status & SONIC98_ISR_TXDN)
			sonic98_tx_done(dev);
		if (status & SONIC98_ISR_TXER)
			sonic98_tx_error(dev);
		if (status & SONIC98_ISR_CRC)
			dev->stats.rx_crc_errors += 65536;
		if (status & SONIC98_ISR_FAE)
			dev->stats.rx_frame_errors += 65536;
		if (status & SONIC98_ISR_MP)
			dev->stats.rx_missed_errors += 65536;

		status = sonic98_reg_read(p, SONIC98_ISR) &
			 SONIC98_IMR_DEFAULT;
	} while (status);

	spin_unlock_irqrestore(&p->lock, flags);
	return IRQ_HANDLED;
}

static void sonic98_copy_skb(struct sonic98_priv *p, const struct sk_buff *skb,
			     u32 addr)
{
	const skb_frag_t *frag;
	unsigned int i;

	sonic98_copy_to_card(p, addr, skb->data, skb_headlen(skb));
	addr += skb_headlen(skb);

	for (i = 0; i < skb_shinfo(skb)->nr_frags; i++) {
		const void *data;

		frag = &skb_shinfo(skb)->frags[i];
		data = kmap_local_page(skb_frag_page(frag)) +
		       skb_frag_off(frag);
		sonic98_copy_to_card(p, addr, data, skb_frag_size(frag));
		kunmap_local(data);
		addr += skb_frag_size(frag);
	}
}

static netdev_tx_t sonic98_start_xmit(struct sk_buff *skb,
				      struct net_device *dev)
{
	static const u8 zeroes[64];
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned long flags;
	unsigned int len = skb->len;
	unsigned int wire = max_t(unsigned int, len, ETH_ZLEN);
	unsigned int entry;
	u32 addr;

	if (wire > SONIC98_TXBUF_SIZE) {
		dev->stats.tx_dropped++;
		dev_kfree_skb(skb);
		return NETDEV_TX_OK;
	}

	spin_lock_irqsave(&p->lock, flags);

	entry = (p->tx_eol + 1) & (SONIC98_NTDA - 1);
	if (p->tx_skb[entry]) {
		netif_stop_queue(dev);
		spin_unlock_irqrestore(&p->lock, flags);
		return NETDEV_TX_BUSY;
	}

	addr = SONIC98_TXBUF_BASE + entry * SONIC98_TXBUF_STRIDE;
	sonic98_copy_skb(p, skb, addr);
	if (wire > len)
		sonic98_copy_to_card(p, addr + len, zeroes, wire - len);

	sonic98_tda_write(p, entry, SONIC98_TDA_STATUS, 0);
	sonic98_tda_write(p, entry, SONIC98_TDA_CONFIG, 0);
	sonic98_tda_write(p, entry, SONIC98_TDA_PKTSIZE, wire);
	sonic98_tda_write(p, entry, SONIC98_TDA_FRAGCNT, 1);
	sonic98_tda_write(p, entry, SONIC98_TDA_FPTRLO, addr & 0xffff);
	sonic98_tda_write(p, entry, SONIC98_TDA_FPTRHI, addr >> 16);
	sonic98_tda_write(p, entry, SONIC98_TDA_FSIZE, wire);
	sonic98_tda_write(p, entry, SONIC98_TDA_LINK,
			  sonic98_tda_read(p, entry, SONIC98_TDA_LINK) |
			  SONIC98_EOL);
	sonic98_tda_write(p, p->tx_eol, SONIC98_TDA_LINK,
			  sonic98_tda_read(p, p->tx_eol, SONIC98_TDA_LINK) &
			  ~SONIC98_EOL);

	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_TXP);

	p->tx_skb[entry] = skb;
	p->tx_eol = entry;

	if (p->tx_skb[(entry + 1) & (SONIC98_NTDA - 1)])
		netif_stop_queue(dev);

	spin_unlock_irqrestore(&p->lock, flags);
	return NETDEV_TX_OK;
}

static int sonic98_open(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned long flags;

	spin_lock_irqsave(&p->lock, flags);
	sonic98_chip_init(dev);
	netif_start_queue(dev);
	spin_unlock_irqrestore(&p->lock, flags);

	return 0;
}

static int sonic98_stop(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned long flags;

	spin_lock_irqsave(&p->lock, flags);
	sonic98_chip_stop(p);
	spin_unlock_irqrestore(&p->lock, flags);

	return 0;
}

static void sonic98_set_rx_mode(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned long flags;

	if (!netif_running(dev))
		return;

	spin_lock_irqsave(&p->lock, flags);
	sonic98_chip_stop(p);
	sonic98_chip_init(dev);
	netif_wake_queue(dev);
	spin_unlock_irqrestore(&p->lock, flags);
}

static void sonic98_tx_timeout(struct net_device *dev, unsigned int txqueue)
{
	struct sonic98_priv *p = netdev_priv(dev);
	unsigned long flags;

	netdev_err(dev, "transmit timeout, resetting\n");

	spin_lock_irqsave(&p->lock, flags);
	sonic98_chip_stop(p);
	sonic98_chip_init(dev);
	netif_wake_queue(dev);
	spin_unlock_irqrestore(&p->lock, flags);
}

static const struct net_device_ops sonic98_netdev_ops = {
	.ndo_open		= sonic98_open,
	.ndo_stop		= sonic98_stop,
	.ndo_start_xmit		= sonic98_start_xmit,
	.ndo_set_rx_mode	= sonic98_set_rx_mode,
	.ndo_tx_timeout		= sonic98_tx_timeout,
};

static int sonic98_probe(struct net_device *dev)
{
	struct sonic98_priv *p = netdev_priv(dev);
	u8 eeprom[32];
	int ident, err;

	if (sonic98_irq < 0 || sonic98_irq >= 16 ||
	    sonic98_irq_code[sonic98_irq] < 0) {
		netdev_err(dev, "unsupported IRQ %d (use 3, 5, 6, 9, 10, 12 or 13)\n",
			   sonic98_irq);
		return -EINVAL;
	}
	if ((sonic98_mem & ~0x1e000UL) != 0xc0000) {
		netdev_err(dev, "unsupported memory window 0x%lx (use 0xc0000-0xde000)\n",
			   sonic98_mem);
		return -EINVAL;
	}
	if (region_intersects(sonic98_mem, SONIC98_MEM_SIZE,
			      IORESOURCE_SYSTEM_RAM,
			      IORES_DESC_NONE) == REGION_INTERSECTS) {
		netdev_err(dev, "memory window 0x%lx is in use by the kernel\n",
			   sonic98_mem);
		return -EBUSY;
	}

	spin_lock_init(&p->lock);
	p->bank = -1;
	p->io.base = dev->base_addr;
	p->io.offsets = sonic98_offsets;
	p->io.nr_ports = ARRAY_SIZE(sonic98_offsets);

	err = pc98_cbus_request_regions(&p->io, "sonic98");
	if (err)
		return err;

	ident = sonic98_reg_read_byte(p, SONIC98_IDENT);
	if (ident != SONIC98_IDENT_LEGACY_CBUS &&
	    ident != SONIC98_IDENT_PNP_CBUS) {
		err = -ENODEV;
		goto out_release;
	}

	sonic98_reg_write_byte(p, SONIC98_MEMSEL,
			       (sonic98_mem >> 13) & 0x0f);
	p->bank = -1;

	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_RXDIS | SONIC98_CR_STP |
			  SONIC98_CR_RST);
	udelay(100);
	if (sonic98_reg_read(p, SONIC98_CR) != (SONIC98_CR_RXDIS |
						SONIC98_CR_STP |
						SONIC98_CR_RST)) {
		err = -ENODEV;
		goto out_release;
	}

	p->window = ioremap(sonic98_mem, SONIC98_MEM_SIZE);
	if (!p->window) {
		err = -ENOMEM;
		goto out_release;
	}
	p->mem_addr = sonic98_mem;

	if (!sonic98_memtest(dev)) {
		err = -ENODEV;
		goto out_unmap;
	}

	if (!sonic98_read_mac(dev, eeprom)) {
		err = -ENODEV;
		goto out_unmap;
	}
	eth_hw_addr_set(dev, &eeprom[8]);
	p->board = sonic98_board_name(eeprom);

	sonic98_reg_write_byte(p, SONIC98_IRQSEL,
			       sonic98_irq_code[sonic98_irq]);
	sonic98_reg_write(p, SONIC98_CR, SONIC98_CR_RST);
	sonic98_reg_write(p, SONIC98_ISR, SONIC98_ISR_ALL);

	dev->mem_start = sonic98_mem;
	dev->mem_end = sonic98_mem + SONIC98_MEM_SIZE - 1;
	dev->netdev_ops = &sonic98_netdev_ops;
	dev->watchdog_timeo = msecs_to_jiffies(2000);

	err = request_irq(dev->irq, sonic98_interrupt, IRQF_SHARED,
			  dev->name, dev);
	if (err)
		goto out_unmap;

	err = register_netdev(dev);
	if (err) {
		free_irq(dev->irq, dev);
		goto out_unmap;
	}

	netdev_info(dev, "%s at io 0x%lx, IRQ %d, memory 0x%lx, address %pM\n",
		    p->board, dev->base_addr, dev->irq, sonic98_mem,
		    dev->dev_addr);
	return 0;

out_unmap:
	iounmap(p->window);
	p->window = NULL;
out_release:
	pc98_cbus_release_regions(&p->io);
	return err;
}

static struct net_device *sonic98_device;

static int __init sonic98_init(void)
{
	struct net_device *dev;
	int err;

	dev = alloc_etherdev(sizeof(struct sonic98_priv));
	if (!dev)
		return -ENOMEM;

	dev->irq = pc98_cbus_irq(sonic98_irq);
	dev->base_addr = sonic98_io;

	err = sonic98_probe(dev);
	if (err) {
		free_netdev(dev);
		return err;
	}

	sonic98_device = dev;
	return 0;
}

static void __exit sonic98_exit(void)
{
	struct net_device *dev = sonic98_device;
	struct sonic98_priv *p;

	if (!dev)
		return;

	p = netdev_priv(dev);
	unregister_netdev(dev);
	free_irq(dev->irq, dev);
	iounmap(p->window);
	pc98_cbus_release_regions(&p->io);
	free_netdev(dev);
	sonic98_device = NULL;
}

module_init(sonic98_init);
module_exit(sonic98_exit);

MODULE_DESCRIPTION("PC-98 C-Bus SONIC Ethernet driver");
MODULE_LICENSE("GPL");
