
#ifndef __VAX_BUS_VSBUS_H
#define __VAX_BUS_VSBUS_H

#include <linux/interrupt.h>
#include <asm/dma.h>
#include <linux/device.h>

struct vsbus_registers {
	unsigned long vs_hltcod;
	unsigned long vc_410msr;
	unsigned long vc_410cear;       /* VS2K */
	unsigned char vc_intmsk;        /* Interrupt mask register */
	unsigned char vc_vdcorg;        /* Mono display origin */
	unsigned char vc_vdcsel;        /* Video interrupt select */
	unsigned char vc_intreq;        /* Interrupt request register */
#define vc_intclr vc_intreq
	unsigned short vc_diagdsp;
	unsigned short pad4;
	unsigned long vc_parctl;
#define vc_bwf0 vc_parctl
	unsigned short pad5;
	unsigned short pad6;
	unsigned short vc_diagtimu;
	unsigned short vc_diagtme;
#define vc_diagtimm vc_diagtme
};

#define VSA_CLOCK_BASE		0x200b0000
#define VSA_BASE_REGS		0x20080000
#define VSA_KA55_BASE_REGS	0x25c00000

/* Driver model support */
extern struct bus_type vsbus_bus_type;

struct vsbus_device {
	unsigned int	phys_base;
	unsigned int	vsbus_irq;
	struct device	dev;
};

struct vsbus_driver {
	int			(*probe)(struct vsbus_device *vsbus_dev);
	void			(*remove)(struct vsbus_device *vsbus_dev);
	struct device_driver	drv;
};

#define VSBUS_DEV(_d)	container_of((_d), struct vsbus_device, dev)
#define VSBUS_DRV(_d)	container_of((_d), struct vsbus_driver, drv)

int vsbus_register_device(struct vsbus_device *);
int vsbus_register_driver(struct vsbus_driver *);
void vsbus_unregister_driver(struct vsbus_driver *);

/* End of device model support */

#define VSBUS_NR_IRQS 8

unsigned int vsbus_irqindex_to_irq(unsigned int);

int vsbus_request_irq(unsigned int vsbus_irqindex,
        irqreturn_t (*handler)(int, void *, struct pt_regs *),
        unsigned long irqflags, const char *devname, void *dev_id);
void vsbus_free_irq(unsigned int vsbus_irqindex);

/* Used at boot time to create device structs for the devices that are
   always there */
void vsbus_add_fixed_device(struct device *parent, char *name, 
	unsigned int phys_base, unsigned int irqindex);

/* To keep things a bit simpler, and because all the machines fit this
   requirement, we only allow one VSBUS adapter to exist in the system,
   so this function can only be called once.  The hardware-specific
   VSBUS adapter drivers call this at init time.  */

int init_vsbus_adapter(unsigned int *vectors, unsigned long registers);

#endif /* __VAX_BUS_VSBUS_H */

