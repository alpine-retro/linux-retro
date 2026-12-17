// SPDX-License-Identifier: GPL-2.0+
/*
 * USB Device Controller driver for the StrongARM SA-1100 / SA-1110 on-chip UDC.
 *
 * This is a reimplementation, against the modern usb_gadget API, of the
 * 2.4-era "SA1100 USB client" from the Jornada 720 patch set (usb_ctl.c,
 * usb_ep0.c, usb_recv.c, usb_send.c).  The controller offers three endpoints:
 * EP0 (control), EP1 (bulk OUT / receive) and EP2 (bulk IN / transmit).
 * All data movement is PIO: the old sa1100_request_dma() interface no longer
 * exists in mainline.
 *
 * Register layout/bits are from
 * arch/arm/mach-sa1100/include/mach/SA-1100.h; the driver structure follows
 * pxa25x_udc.c.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/err.h>
#include <linux/mod_devicetable.h>
#include <linux/bitops.h>
#include <linux/usb/ch9.h>
#include <linux/usb/gadget.h>

#define DRIVER_NAME		"sa1100-udc"

/* UDC register offsets (physical base 0x80000000) */
#define UDCCR			0x00
#define UDCAR			0x04
#define UDCOMP			0x08
#define UDCIMP			0x0c
#define UDCCS0			0x10
#define UDCCS1			0x14
#define UDCCS2			0x18
#define UDCD0			0x1c
#define UDCWC			0x20
#define UDCDR			0x28
#define UDCSR			0x30

/* UDCCR */
#define UDCCR_UDD		BIT(0)	/* UDC disable */
#define UDCCR_UDA		BIT(1)	/* UDC active (ro) */
#define UDCCR_EIM		BIT(3)	/* EP0 interrupt mask */
#define UDCCR_RIM		BIT(4)	/* receive interrupt mask */
#define UDCCR_TIM		BIT(5)	/* transmit interrupt mask */
#define UDCCR_SRM		BIT(6)	/* suspend/resume mask */
#define UDCCR_REM		BIT(7)	/* reset interrupt mask */

/* UDCCS0 (EP0) */
#define UDCCS0_OPR		BIT(0)	/* OUT packet ready */
#define UDCCS0_IPR		BIT(1)	/* IN packet ready */
#define UDCCS0_SST		BIT(2)	/* sent STALL */
#define UDCCS0_FST		BIT(3)	/* force STALL */
#define UDCCS0_DE		BIT(4)	/* data end */
#define UDCCS0_SE		BIT(5)	/* setup end (ro) */
#define UDCCS0_SO		BIT(6)	/* serviced OUT packet (wo) */
#define UDCCS0_SSE		BIT(7)	/* serviced setup end (wo) */

/* UDCCS1 (EP1, bulk OUT) */
#define UDCCS1_RFS		BIT(0)	/* receive FIFO service */
#define UDCCS1_RPC		BIT(1)	/* receive packet complete */
#define UDCCS1_RPE		BIT(2)	/* receive packet error */
#define UDCCS1_SST		BIT(3)	/* sent STALL */
#define UDCCS1_FST		BIT(4)	/* force STALL */
#define UDCCS1_RNE		BIT(5)	/* receive FIFO not empty */

/* UDCCS2 (EP2, bulk IN) */
#define UDCCS2_TFS		BIT(0)	/* transmit FIFO service */
#define UDCCS2_TPC		BIT(1)	/* transmit packet complete */
#define UDCCS2_TPE		BIT(2)	/* transmit packet error */
#define UDCCS2_TUR		BIT(3)	/* transmit FIFO underrun */
#define UDCCS2_SST		BIT(4)	/* sent STALL */
#define UDCCS2_FST		BIT(5)	/* force STALL */

/* UDCSR */
#define UDCSR_EIR		BIT(0)	/* EP0 interrupt request */
#define UDCSR_RIR		BIT(1)	/* receive interrupt request */
#define UDCSR_TIR		BIT(2)	/* transmit interrupt request */
#define UDCSR_SUSIR		BIT(3)	/* suspend interrupt request */
#define UDCSR_RESIR		BIT(4)	/* resume interrupt request */
#define UDCSR_RSTIR		BIT(5)	/* reset interrupt request */

#define EP0_FIFO_SIZE		8

enum sa1100_ep0_state {
	EP0_IDLE,
	EP0_IN_DATA,
	EP0_OUT_DATA,
	EP0_STALL,
};

struct sa1100_request {
	struct usb_request	req;
	struct list_head	queue;
};

struct sa1100_ep {
	struct usb_ep		ep;
	struct sa1100_udc	*udc;
	struct list_head	queue;
	u8			num;
	bool			halted;
};

struct sa1100_udc {
	struct usb_gadget		gadget;
	struct usb_gadget_driver	*driver;
	struct sa1100_ep		ep[3];
	spinlock_t			lock;
	void __iomem			*base;
	struct platform_device		*pdev;
	enum sa1100_ep0_state		ep0state;
	unsigned int			vbus:1;
	unsigned int			pullup:1;
	unsigned int			active:1;
	u8				address;
};

static struct sa1100_udc *the_udc;

static inline u32 udc_rd(struct sa1100_udc *u, unsigned int reg)
{
	return readl(u->base + reg);
}

static inline void udc_wr(struct sa1100_udc *u, unsigned int reg, u32 val)
{
	writel(val, u->base + reg);
}

/* The data FIFOs are byte-wide; the registers are 32-bit on SA-1100. */
static inline u8 fifo_rd(struct sa1100_udc *u, unsigned int reg)
{
	return (u8)(udc_rd(u, reg) & 0xff);
}

static inline void fifo_wr(struct sa1100_udc *u, unsigned int reg, u8 val)
{
	udc_wr(u, reg, val);
}

static const char ep0name[] = "ep0";

static struct sa1100_request *to_sa1100_req(struct usb_request *req)
{
	return container_of(req, struct sa1100_request, req);
}

static struct sa1100_ep *to_sa1100_ep(struct usb_ep *ep)
{
	return container_of(ep, struct sa1100_ep, ep);
}

static struct sa1100_udc *to_sa1100_udc(struct usb_gadget *g)
{
	return container_of(g, struct sa1100_udc, gadget);
}

/* -------------------------------------------------------------------------- */
/* request completion							      */
/* -------------------------------------------------------------------------- */

static void sa1100_giveback(struct sa1100_ep *ep, struct sa1100_request *req,
			    int status)
{
	list_del_init(&req->queue);
	if (likely(req->req.status == -EINPROGRESS))
		req->req.status = status;
	usb_gadget_giveback_request(&ep->ep, &req->req);
}

/* -------------------------------------------------------------------------- */
/* endpoint operations							      */
/* -------------------------------------------------------------------------- */

static int sa1100_ep_enable(struct usb_ep *_ep,
			    const struct usb_endpoint_descriptor *desc)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;
	unsigned long flags;
	unsigned int maxp;

	if (!desc || ep->num == 0 || ep->ep.desc)
		return -EINVAL;
	if (usb_endpoint_type(desc) != USB_ENDPOINT_XFER_BULK)
		return -EINVAL;

	maxp = usb_endpoint_maxp(desc);
	if (maxp < 8 || maxp > 256)
		return -EINVAL;

	spin_lock_irqsave(&udc->lock, flags);
	if (ep->num == 1) {
		/* EP1 is the OUT (receive) endpoint */
		udc_wr(udc, UDCOMP, maxp - 1);
		udc_wr(udc, UDCCS1, UDCCS1_SST);
	} else {
		/* EP2 is the IN (transmit) endpoint */
		udc_wr(udc, UDCIMP, maxp - 1);
		udc_wr(udc, UDCCS2, UDCCS2_SST);
	}
	ep->ep.desc = desc;
	ep->halted = false;
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static int sa1100_ep_disable(struct usb_ep *_ep)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;
	struct sa1100_request *req, *tmp;
	unsigned long flags;

	if (!ep->ep.desc || ep->num == 0)
		return -EINVAL;

	spin_lock_irqsave(&udc->lock, flags);
	list_for_each_entry_safe(req, tmp, &ep->queue, queue)
		sa1100_giveback(ep, req, -ESHUTDOWN);
	ep->ep.desc = NULL;
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static struct usb_request *sa1100_ep_alloc_request(struct usb_ep *_ep,
						    gfp_t gfp_flags)
{
	struct sa1100_request *req;

	req = kzalloc(sizeof(*req), gfp_flags);
	if (!req)
		return NULL;
	INIT_LIST_HEAD(&req->queue);
	return &req->req;
}

static void sa1100_ep_free_request(struct usb_ep *_ep, struct usb_request *_req)
{
	struct sa1100_request *req = to_sa1100_req(_req);

	WARN_ON(!list_empty(&req->queue));
	kfree(req);
}

/* Feed the next packet of an EP0 IN transfer into the 8-byte FIFO. */
static void ep0_write_packet(struct sa1100_udc *udc, struct sa1100_request *req)
{
	unsigned int count, left, xfer;
	u32 cs;

	left = req->req.length - req->req.actual;
	count = min_t(unsigned int, left, EP0_FIFO_SIZE);
	xfer = count;
	while (count--)
		fifo_wr(udc, UDCD0, *((u8 *)req->req.buf + req->req.actual++));

	cs = UDCCS0_IPR;
	/* A short packet (including a zero-length one) ends the DATA stage. */
	if (xfer < EP0_FIFO_SIZE)
		cs |= UDCCS0_DE;
	udc_wr(udc, UDCCS0, cs);
}

/* Read one OUT packet from the EP0 FIFO into the queued request. */
static int ep0_read_packet(struct sa1100_udc *udc, struct sa1100_request *req)
{
	unsigned int count, space, i;
	u8 byte;

	count = udc_rd(udc, UDCWC) & 0xf;
	space = req->req.length - req->req.actual;
	for (i = 0; i < count; i++) {
		byte = fifo_rd(udc, UDCD0);
		if (space) {
			*((u8 *)req->req.buf + req->req.actual++) = byte;
			space--;
		} else {
			req->req.status = -EOVERFLOW;
		}
	}
	/* ack the OUT packet and the (auto) data-end if present */
	udc_wr(udc, UDCCS0, UDCCS0_SO | UDCCS0_DE);

	if (req->req.actual >= req->req.length || count < EP0_FIFO_SIZE)
		return 1;
	return 0;
}

static void ep2_write_packet(struct sa1100_udc *udc, struct sa1100_request *req,
			     struct sa1100_ep *ep)
{
	unsigned int count, maxp, left;

	maxp = usb_endpoint_maxp(ep->ep.desc);
	left = req->req.length - req->req.actual;
	count = min_t(unsigned int, left, maxp);
	while (count--)
		fifo_wr(udc, UDCDR, *((u8 *)req->req.buf + req->req.actual++));

	/* Setting TPC/DE is handled by the EIR/TIR status below; writing the
	 * FIFO and letting the controller emit the packet is sufficient.
	 */
}

static void ep1_read_packet(struct sa1100_udc *udc, struct sa1100_request *req,
			    struct sa1100_ep *ep)
{
	unsigned int count, space, i;
	u8 byte;

	space = req->req.length - req->req.actual;
	count = min_t(unsigned int, space, usb_endpoint_maxp(ep->ep.desc));
	for (i = 0; i < count; i++) {
		byte = fifo_rd(udc, UDCDR);
		*((u8 *)req->req.buf + req->req.actual++) = byte;
	}
	/* clear the receive-packet-complete condition */
	udc_wr(udc, UDCCS1, UDCCS1_RPC);
}

static int sa1100_ep_queue(struct usb_ep *_ep, struct usb_request *_req,
			   gfp_t gfp_flags)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;
	struct sa1100_request *req = to_sa1100_req(_req);
	unsigned long flags;
	int rc = 0;

	_req->status = -EINPROGRESS;
	_req->actual = 0;

	spin_lock_irqsave(&udc->lock, flags);
	if (ep->num == 0) {
		if (!list_empty(&ep->queue) || udc->ep0state == EP0_STALL) {
			rc = -EL2HLT;
			goto out;
		}
		if (udc->ep0state == EP0_IN_DATA) {
			list_add_tail(&req->queue, &ep->queue);
			ep0_write_packet(udc, req);
		} else if (udc->ep0state == EP0_OUT_DATA) {
			list_add_tail(&req->queue, &ep->queue);
		} else {
			rc = -EINVAL;
			goto out;
		}
	} else {
		if (!ep->ep.desc || ep->halted) {
			rc = -ESHUTDOWN;
			goto out;
		}
		list_add_tail(&req->queue, &ep->queue);
		if (ep->num == 2 && (udc_rd(udc, UDCCS2) & UDCCS2_TFS))
			ep2_write_packet(udc, req, ep);
	}
out:
	spin_unlock_irqrestore(&udc->lock, flags);
	return rc;
}

static int sa1100_ep_dequeue(struct usb_ep *_ep, struct usb_request *_req)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;
	struct sa1100_request *req;
	unsigned long flags;
	int found = 0;

	spin_lock_irqsave(&udc->lock, flags);
	list_for_each_entry(req, &ep->queue, queue) {
		if (&req->req == _req) {
			found = 1;
			break;
		}
	}
	if (found)
		sa1100_giveback(ep, req, -ECONNRESET);
	spin_unlock_irqrestore(&udc->lock, flags);
	return found ? 0 : -EINVAL;
}

static int sa1100_ep_set_halt(struct usb_ep *_ep, int value)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;
	unsigned long flags;

	if (!ep->ep.desc && ep->num != 0)
		return -EINVAL;

	spin_lock_irqsave(&udc->lock, flags);
	if (ep->num == 0) {
		if (value)
			udc_wr(udc, UDCCS0, UDCCS0_FST);
		ep->halted = !!value;
	} else if (ep->num == 1) {
		if (value)
			udc_wr(udc, UDCCS1, UDCCS1_FST);
		else
			udc_wr(udc, UDCCS1, UDCCS1_SST);
		ep->halted = !!value;
	} else {
		if (value)
			udc_wr(udc, UDCCS2, UDCCS2_FST);
		else
			udc_wr(udc, UDCCS2, UDCCS2_SST);
		ep->halted = !!value;
	}
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static int sa1100_ep_fifo_status(struct usb_ep *_ep)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;

	if (ep->num == 1)
		return (udc_rd(udc, UDCCS1) & UDCCS1_RNE) ? 1 : 0;
	return 0;
}

static void sa1100_ep_fifo_flush(struct usb_ep *_ep)
{
	struct sa1100_ep *ep = to_sa1100_ep(_ep);
	struct sa1100_udc *udc = ep->udc;

	if (ep->num == 1)
		udc_wr(udc, UDCCS1, UDCCS1_RPC);
}

static const struct usb_ep_ops sa1100_ep_ops = {
	.enable		= sa1100_ep_enable,
	.disable	= sa1100_ep_disable,
	.alloc_request	= sa1100_ep_alloc_request,
	.free_request	= sa1100_ep_free_request,
	.queue		= sa1100_ep_queue,
	.dequeue	= sa1100_ep_dequeue,
	.set_halt	= sa1100_ep_set_halt,
	.fifo_status	= sa1100_ep_fifo_status,
	.fifo_flush	= sa1100_ep_fifo_flush,
};

/* -------------------------------------------------------------------------- */
/* device-level operations						      */
/* -------------------------------------------------------------------------- */

static void udc_enable(struct sa1100_udc *udc)
{
	/* clear UDD to enable the controller, unmask all interrupt sources */
	udc_wr(udc, UDCCR, 0);
}

static void udc_disable(struct sa1100_udc *udc)
{
	udc_wr(udc, UDCCR, UDCCR_UDD | UDCCR_EIM | UDCCR_RIM |
			   UDCCR_TIM | UDCCR_SRM | UDCCR_REM);
}

static void stop_activity(struct sa1100_udc *udc, struct usb_gadget_driver *driver)
{
	struct sa1100_ep *ep;
	struct sa1100_request *req, *tmp;
	int i;

	for (i = 0; i < 3; i++) {
		ep = &udc->ep[i];
		list_for_each_entry_safe(req, tmp, &ep->queue, queue)
			sa1100_giveback(ep, req, -ESHUTDOWN);
	}
	udc->ep0state = EP0_IDLE;
	if (driver && driver->disconnect)
		driver->disconnect(&udc->gadget);
	usb_gadget_set_state(&udc->gadget, USB_STATE_NOTATTACHED);
}

static int sa1100_udc_pullup(struct usb_gadget *g, int is_on)
{
	struct sa1100_udc *udc = to_sa1100_udc(g);
	unsigned long flags;

	spin_lock_irqsave(&udc->lock, flags);
	udc->pullup = is_on;
	if (udc->pullup && udc->vbus) {
		if (!udc->active) {
			udc->active = 1;
			udc_enable(udc);
			usb_gadget_set_state(&udc->gadget, USB_STATE_POWERED);
		}
	} else if (udc->active) {
		stop_activity(udc, udc->driver);
		udc_disable(udc);
		udc->active = 0;
	}
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static int sa1100_udc_vbus_session(struct usb_gadget *g, int is_active)
{
	struct sa1100_udc *udc = to_sa1100_udc(g);
	unsigned long flags;

	spin_lock_irqsave(&udc->lock, flags);
	udc->vbus = is_active;
	spin_unlock_irqrestore(&udc->lock, flags);
	return sa1100_udc_pullup(g, udc->pullup);
}

static int sa1100_udc_get_frame(struct usb_gadget *g)
{
	/* The SA-1100 UDC has no frame-number register; report a stable value. */
	return 0;
}

static int sa1100_udc_start(struct usb_gadget *g,
			    struct usb_gadget_driver *driver)
{
	struct sa1100_udc *udc = to_sa1100_udc(g);

	if (!driver || !driver->setup || !driver->reset)
		return -EINVAL;
	if (udc->driver)
		return -EBUSY;

	udc->driver = driver;
	udc->gadget.dev.of_node = udc->pdev->dev.of_node;
	sa1100_udc_vbus_session(g, 1);
	return 0;
}

static int sa1100_udc_stop(struct usb_gadget *g)
{
	struct sa1100_udc *udc = to_sa1100_udc(g);
	unsigned long flags;

	spin_lock_irqsave(&udc->lock, flags);
	stop_activity(udc, udc->driver);
	udc_disable(udc);
	udc->active = 0;
	udc->driver = NULL;
	spin_unlock_irqrestore(&udc->lock, flags);
	return 0;
}

static const struct usb_gadget_ops sa1100_udc_ops = {
	.get_frame	= sa1100_udc_get_frame,
	.pullup		= sa1100_udc_pullup,
	.vbus_session	= sa1100_udc_vbus_session,
	.udc_start	= sa1100_udc_start,
	.udc_stop	= sa1100_udc_stop,
};

/* -------------------------------------------------------------------------- */
/* interrupt handling							      */
/* -------------------------------------------------------------------------- */

static void sa1100_ep0_irq(struct sa1100_udc *udc)
{
	struct sa1100_ep *ep = &udc->ep[0];
	struct sa1100_request *req;
	struct usb_ctrlrequest ctrl;
	unsigned int count, i;
	u32 cs = udc_rd(udc, UDCCS0);
	int rc;

	if (cs & UDCCS0_SST) {
		udc_wr(udc, UDCCS0, UDCCS0_SST);
		udc->ep0state = EP0_IDLE;
	}

	switch (udc->ep0state) {
	case EP0_IDLE:
		if (!(cs & UDCCS0_SE))
			break;
		count = udc_rd(udc, UDCWC) & 0xf;
		if (count > sizeof(ctrl))
			count = sizeof(ctrl);
		for (i = 0; i < count; i++)
			((u8 *)&ctrl)[i] = fifo_rd(udc, UDCD0);
		udc_wr(udc, UDCCS0, UDCCS0_SSE | UDCCS0_SO);

		/* SET_ADDRESS is handled entirely here: the gadget core does
		 * not process it, and the hardware needs the new address in
		 * UDCAR.  The status ZLP is sent below.
		 */
		if (ctrl.bRequest == USB_REQ_SET_ADDRESS &&
		    (ctrl.bRequestType & USB_RECIP_MASK) == USB_RECIP_DEVICE) {
			udc->address = ctrl.wValue & 0x7f;
			udc_wr(udc, UDCAR, udc->address);
			udc_wr(udc, UDCCS0, UDCCS0_IPR);
			udc->ep0state = EP0_IDLE;
			break;
		}

		if (ctrl.bRequestType & USB_DIR_IN)
			udc->ep0state = EP0_IN_DATA;
		else if (ctrl.wLength)
			udc->ep0state = EP0_OUT_DATA;
		else
			udc->ep0state = EP0_IDLE;

		spin_unlock(&udc->lock);
		rc = udc->driver->setup(&udc->gadget, &ctrl);
		spin_lock(&udc->lock);
		if (rc < 0) {
			udc_wr(udc, UDCCS0, UDCCS0_FST);
			udc->ep0state = EP0_STALL;
		} else if (udc->ep0state == EP0_IDLE && !(ctrl.wLength)) {
			/* zero-length data phase: send status IN */
			udc_wr(udc, UDCCS0, UDCCS0_IPR | UDCCS0_DE);
		}
		break;

	case EP0_IN_DATA:
		if (cs & UDCCS0_IPR)
			break;
		req = list_first_entry_or_null(&ep->queue, struct sa1100_request,
					       queue);
		if (!req) {
			udc->ep0state = EP0_IDLE;
			break;
		}
		if (req->req.actual >= req->req.length) {
			sa1100_giveback(ep, req, 0);
			udc->ep0state = EP0_IDLE;
			break;
		}
		ep0_write_packet(udc, req);
		if (req->req.actual >= req->req.length)
			sa1100_giveback(ep, req, 0);
		break;

	case EP0_OUT_DATA:
		if (!(cs & UDCCS0_OPR))
			break;
		req = list_first_entry_or_null(&ep->queue, struct sa1100_request,
					       queue);
		if (!req) {
			udc_wr(udc, UDCCS0, UDCCS0_SO);
			udc->ep0state = EP0_IDLE;
			break;
		}
		if (ep0_read_packet(udc, req)) {
			sa1100_giveback(ep, req, 0);
			udc->ep0state = EP0_IDLE;
		}
		break;

	case EP0_STALL:
		break;
	}
}

static void sa1100_ep1_irq(struct sa1100_udc *udc)
{
	struct sa1100_ep *ep = &udc->ep[1];
	struct sa1100_request *req;
	u32 cs = udc_rd(udc, UDCCS1);

	if (cs & UDCCS1_SST)
		udc_wr(udc, UDCCS1, UDCCS1_SST);
	if (!(cs & UDCCS1_RPC))
		return;

	req = list_first_entry_or_null(&ep->queue, struct sa1100_request, queue);
	if (!req) {
		udc_wr(udc, UDCCS1, UDCCS1_RPC);
		return;
	}
	ep1_read_packet(udc, req, ep);
	if (req->req.actual >= req->req.length ||
	    (cs & UDCCS1_RPC) == 0)
		sa1100_giveback(ep, req, 0);
}

static void sa1100_ep2_irq(struct sa1100_udc *udc)
{
	struct sa1100_ep *ep = &udc->ep[2];
	struct sa1100_request *req;
	u32 cs = udc_rd(udc, UDCCS2);

	if (cs & UDCCS2_SST)
		udc_wr(udc, UDCCS2, UDCCS2_SST);
	if (!(cs & UDCCS2_TPC))
		return;

	req = list_first_entry_or_null(&ep->queue, struct sa1100_request, queue);
	if (!req)
		return;
	sa1100_giveback(ep, req, 0);
	/* prime the next packet, if any */
	req = list_first_entry_or_null(&ep->queue, struct sa1100_request, queue);
	if (req && (udc_rd(udc, UDCCS2) & UDCCS2_TFS))
		ep2_write_packet(udc, req, ep);
}

static irqreturn_t sa1100_udc_irq(int irq, void *_udc)
{
	struct sa1100_udc *udc = _udc;
	u32 status = udc_rd(udc, UDCSR);
	unsigned long flags;

	if (!status)
		return IRQ_NONE;

	spin_lock_irqsave(&udc->lock, flags);

	if (status & UDCSR_RSTIR) {
		udc->address = 0;
		udc_wr(udc, UDCAR, 0);
		udc->ep0state = EP0_IDLE;
		if (udc->driver)
			usb_gadget_udc_reset(&udc->gadget, udc->driver);
	}
	if (status & UDCSR_EIR)
		sa1100_ep0_irq(udc);
	if (status & UDCSR_RIR)
		sa1100_ep1_irq(udc);
	if (status & UDCSR_TIR)
		sa1100_ep2_irq(udc);
	if (status & UDCSR_SUSIR)
		usb_gadget_set_state(&udc->gadget, USB_STATE_SUSPENDED);

	spin_unlock_irqrestore(&udc->lock, flags);
	return IRQ_HANDLED;
}

/* -------------------------------------------------------------------------- */
/* platform driver							      */
/* -------------------------------------------------------------------------- */

static void sa1100_udc_init_ep(struct sa1100_udc *udc)
{
	static const char *const names[] = { "ep0", "ep1", "ep2" };
	int i;

	memset(udc->ep, 0, sizeof(udc->ep));
	INIT_LIST_HEAD(&udc->gadget.ep_list);

	for (i = 0; i < 3; i++) {
		struct sa1100_ep *ep = &udc->ep[i];

		ep->udc = udc;
		ep->num = i;
		INIT_LIST_HEAD(&ep->queue);
		ep->ep.name = names[i];
		ep->ep.ops = &sa1100_ep_ops;
		usb_ep_set_maxpacket_limit(&ep->ep, EP0_FIFO_SIZE);
		/* EP1 is OUT, EP2 is IN, EP0 is bidirectional control */
		if (i == 0)
			ep->ep.caps.type_control = true;
		else {
			ep->ep.caps.type_bulk = true;
			ep->ep.caps.dir_in = (i == 2);
			ep->ep.caps.dir_out = (i == 1);
		}
		list_add_tail(&ep->ep.ep_list, &udc->gadget.ep_list);
	}

	udc->gadget.ep0 = &udc->ep[0].ep;
	udc->gadget.name = DRIVER_NAME;
	udc->gadget.max_speed = USB_SPEED_FULL;
	udc->gadget.ops = &sa1100_udc_ops;
	udc->gadget.speed = USB_SPEED_UNKNOWN;
}

static int sa1100_udc_probe(struct platform_device *pdev)
{
	struct sa1100_udc *udc;
	int irq, ret;

	udc = devm_kzalloc(&pdev->dev, sizeof(*udc), GFP_KERNEL);
	if (!udc)
		return -ENOMEM;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	udc->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(udc->base))
		return PTR_ERR(udc->base);

	spin_lock_init(&udc->lock);
	udc->pdev = pdev;
	udc->ep0state = EP0_IDLE;
	sa1100_udc_init_ep(udc);

	platform_set_drvdata(pdev, udc);
	udc_disable(udc);

	ret = devm_request_irq(&pdev->dev, irq, sa1100_udc_irq, 0,
			       DRIVER_NAME, udc);
	if (ret) {
		dev_err(&pdev->dev, "failed to request IRQ %d (%d)\n", irq, ret);
		return ret;
	}

	the_udc = udc;
	ret = usb_add_gadget_udc(&pdev->dev, &udc->gadget);
	if (ret) {
		the_udc = NULL;
		dev_err(&pdev->dev, "failed to register UDC (%d)\n", ret);
		return ret;
	}

	dev_info(&pdev->dev, "SA-1100 UDC registered (PIO)\n");
	return 0;
}

static void sa1100_udc_remove(struct platform_device *pdev)
{
	struct sa1100_udc *udc = platform_get_drvdata(pdev);

	usb_del_gadget_udc(&udc->gadget);
	udc_disable(udc);
	the_udc = NULL;
}

static const struct of_device_id sa1100_udc_dt_ids[] = {
	{ .compatible = "thumb,sa1100-udc" },
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(of, sa1100_udc_dt_ids);

static struct platform_driver sa1100_udc_driver = {
	.probe		= sa1100_udc_probe,
	.remove_new	= sa1100_udc_remove,
	.driver		= {
		.name		= DRIVER_NAME,
		.of_match_table	= sa1100_udc_dt_ids,
	},
};
module_platform_driver(sa1100_udc_driver);

MODULE_AUTHOR("HP Jornada 720 community (2.4 original); modern port by CodeBuddy");
MODULE_DESCRIPTION("SA-1100/SA-1110 USB device controller gadget driver");
MODULE_LICENSE("GPL");
