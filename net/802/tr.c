/*
 * NET3:	Token ring device handling subroutines
 *
 *		This program is free software; you can redistribute it and/or
 *		modify it under the terms of the GNU General Public License
 *		as published by the Free Software Foundation; either version
 *		2 of the License, or (at your option) any later version.
 *
 * Fixes:       3 Feb 97 Paul Norton <pnorton@cts.com> Minor routing fixes.
 *              22 Jun 98 Paul Norton <p.norton@computer.org> Rearranged
 *              tr_header and tr_type_trans to handle passing IPX SNAP and
 *              802.2 through the correct layers. Eliminated tr_reformat.
 *
 * Note: the RIF cache, the source route handling and the /proc/net/tr_rif
 * interface of the original file are not restored yet; what is here is what
 * a token ring device driver needs to queue and receive frames.
 */

#include <linux/module.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/in.h>
#include <linux/netdevice.h>
#include <linux/if_arp.h>
#include <linux/skbuff.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/trdevice.h>

static int tr_header(struct sk_buff *skb, struct net_device *dev,
		     unsigned short type, const void *daddr,
		     const void *saddr, unsigned int len)
{
	struct trh_hdr *trh;
	int hdr_len;

	/*
	 * Add the 802.2 SNAP header if IP as the IPv4/IPv6 code calls
	 * dev->hard_header directly.
	 */
	if (type == ETH_P_IP || type == ETH_P_IPV6 || type == ETH_P_ARP) {
		struct trllc *trllc;

		hdr_len = sizeof(struct trh_hdr) + sizeof(struct trllc);
		trh = skb_push(skb, hdr_len);
		trllc = (struct trllc *)(trh + 1);
		trllc->dsap = trllc->ssap = EXTENDED_SAP;
		trllc->llc = UI_CMD;
		trllc->protid[0] = trllc->protid[1] = trllc->protid[2] = 0x00;
		trllc->ethertype = htons(type);
	} else {
		hdr_len = sizeof(struct trh_hdr);
		trh = skb_push(skb, hdr_len);
	}

	trh->ac = AC;
	trh->fc = LLC_FRAME;

	if (saddr)
		memcpy(trh->saddr, saddr, dev->addr_len);
	else
		memcpy(trh->saddr, dev->dev_addr, dev->addr_len);

	/*
	 * Build the destination; source routing is not restored yet.
	 */
	if (daddr) {
		memcpy(trh->daddr, daddr, dev->addr_len);
		return hdr_len;
	}

	return -hdr_len;
}

static const struct header_ops tr_header_ops = {
	.create	= tr_header,
};

static void tr_setup(struct net_device *dev)
{
	/*
	 * Configure and register
	 */

	dev->header_ops		= &tr_header_ops;

	dev->type		= ARPHRD_IEEE802_TR;
	dev->hard_header_len	= TR_HLEN;
	dev->mtu		= 2000;
	dev->min_mtu		= 0;
	dev->max_mtu		= 2000;
	dev->addr_len		= TR_ALEN;
	dev->tx_queue_len	= 100;	/* Long queues on tr */

	memset(dev->broadcast, 0xFF, TR_ALEN);

	/* New-style flags. */
	dev->flags		= IFF_BROADCAST | IFF_MULTICAST;
}

/**
 * alloc_trdev - Register token ring device
 * @sizeof_priv: Size of additional driver-private structure to be allocated
 *	for this token ring device
 *
 * Fill in the fields of the device structure with token ring-generic values.
 *
 * Constructs a new net device, complete with a private data area of
 * size @sizeof_priv.  A 32-byte (not bit) alignment is enforced for
 * this private data area.
 */
struct net_device *alloc_trdev(int sizeof_priv)
{
	return alloc_netdev(sizeof_priv, "tr%d", NET_NAME_UNKNOWN, tr_setup);
}
EXPORT_SYMBOL(alloc_trdev);

__be16 tr_type_trans(struct sk_buff *skb, struct net_device *dev)
{
	struct trh_hdr *trh;
	struct trllc *trllc;
	unsigned int riflen = 0;

	skb->dev = dev;
	skb_reset_mac_header(skb);
	trh = tr_hdr(skb);

	if (trh->saddr[0] & TR_RII)
		riflen = (ntohs(trh->rcf) & TR_RCF_LEN_MASK) >> 8;

	trllc = (struct trllc *)(skb->data + sizeof(struct trh_hdr) - TR_MAXRIFLEN + riflen);

	skb_pull(skb, sizeof(struct trh_hdr) - TR_MAXRIFLEN + riflen);

	if (*trh->daddr & 0x80) {
		if (!memcmp(trh->daddr, dev->broadcast, TR_ALEN))
			skb->pkt_type = PACKET_BROADCAST;
		else
			skb->pkt_type = PACKET_MULTICAST;
	} else if ((trh->daddr[0] & 0x01) && (trh->daddr[1] & 0x00) && (trh->daddr[2] & 0x5E)) {
		skb->pkt_type = PACKET_MULTICAST;
	} else if (dev->flags & IFF_PROMISC) {
		if (memcmp(trh->daddr, dev->dev_addr, TR_ALEN))
			skb->pkt_type = PACKET_OTHERHOST;
	}

	/*
	 * Strip the SNAP header from ARP packets since we don't
	 * pass them through to the 802.2/SNAP layers.
	 */

	if (trllc->dsap == EXTENDED_SAP &&
	    (trllc->ethertype == htons(ETH_P_IP) ||
	     trllc->ethertype == htons(ETH_P_IPV6) ||
	     trllc->ethertype == htons(ETH_P_ARP))) {
		skb_pull(skb, sizeof(struct trllc));
		return trllc->ethertype;
	}

	return htons(ETH_P_TR_802_2);
}
EXPORT_SYMBOL(tr_type_trans);

MODULE_LICENSE("GPL");
