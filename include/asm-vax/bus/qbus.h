
#ifndef __VAX_BUS_QBUS_H
#define __VAX_BUS_QBUS_H

#include <linux/interrupt.h>
#include <asm/dma.h>
#include <linux/device.h>

/* Traditionally, CSR addresses for QBUS devices are expressed as
   760000 (octal) + CSR_OFFSET_WITHIN_BUS_IOSPACE */

#define QBUS_OCTAL_CSR(csr_offset) ((csr_offset) + 0760000)

/* Driver model support */
extern struct bus_type qbus_bus_type;

struct qbus_device {
	unsigned int	csr;
	struct device	dev;
};

struct qbus_driver {
	int			(*probe)(struct qbus_device *qbus_dev);
	struct device_driver	drv;
};

#define QBUS_DEV(_d)	container_of((_d), struct qbus_device, dev)
#define QBUS_DRV(_d)	container_of((_d), struct qbus_driver, drv)

int qbus_register_driver(struct qbus_driver *);
void qbus_unregister_driver(struct qbus_driver *);

/* Eventually these functions will be moved to a bus_ops structure */

void qbus_dumpmap(void);
struct vax_dmamap *qbus_alloc_mapregs(void *start, unsigned int len);
void qbus_unmap(struct vax_dmamap *mapping);

int qbus_vector_to_irq(unsigned int vector);

int qbus_request_irq(unsigned int qbus_vector, 
	irqreturn_t (*handler)(int, void *, struct pt_regs *),
	unsigned long irqflags, 
	const char * devname,
	void *dev_id);

void *qbus_ioremap(unsigned int bus_addr, unsigned int size);

#endif /* __VAX_BUS_QBUS_H */

