/*
 * $Id$
 *
 * Support for the QBUS bus type.  This represents the common
 * features of all QBUS devices, for the purposes of the driver
 * model.
 *
 * Note that there is no support for actual QBUS bus adapters
 * (such as the CQBIC - the adapter that connects a CVAX chip
 * to a QBUS).  The QBUS bus type is not a driver.  Individual
 * bus adapters have their own fully-fledged drivers
 *
 */

#include <linux/init.h>
#include <linux/device.h>

#include <asm/bus/qbus.h>

#define QBUS_DEBUG 0


/* These functions support the QBUS device type for the driver model */

static ssize_t qbus_show_csr(struct device *dev, char *buf)
{
	struct qbus_device *qbus_dev = QBUS_DEV(dev);
	return sprintf(buf, "0x%04x\n", qbus_dev->csr);
}

static DEVICE_ATTR(csr, S_IRUGO, qbus_show_csr, NULL);

static ssize_t qbus_show_csr_octal(struct device *dev, char *buf)
{
	struct qbus_device *qbus_dev = QBUS_DEV(dev);
	return sprintf(buf, "%o\n", QBUS_OCTAL_CSR(qbus_dev->csr));
}

static DEVICE_ATTR(csr_octal, S_IRUGO, qbus_show_csr_octal, NULL);


/* These functions support the QBUS bus type for the driver model */

int qbus_register_device(struct qbus_device *qbus_dev)
{
	int error = device_register(&qbus_dev->dev);

	if (!error) {
	        device_create_file(&qbus_dev->dev, &dev_attr_csr);
	}

	if (!error) {
	        device_create_file(&qbus_dev->dev, &dev_attr_csr_octal);
	}
	return error;
}

int qbus_register_driver(struct qbus_driver *drv)
{
	drv->drv.bus = &qbus_bus_type;

	return driver_register(&drv->drv);
}

void qbus_unregister_driver(struct qbus_driver *drv)
{
	return driver_unregister(&drv->drv);
}

/* This gets called for each device when a new driver is
   registered */

int qbus_bus_match(struct device *dev, struct device_driver *drv)
{
	struct qbus_device *qbus_dev = QBUS_DEV(dev);
	struct qbus_driver *qbus_drv = QBUS_DRV(drv);

#if QBUS_DEBUG
	printk("qbus_match: called dev %p, CSR %o, drv %p\n", dev, QBUS_OCTAL_CSR(qbus_dev->csr), drv);
#endif

	if (qbus_drv->probe &&
		(qbus_drv->probe(qbus_dev) == 0)) {

		/* Found a driver that is willing to handle this device */
		return 1;
	}

	return 0;
}

struct bus_type qbus_bus_type = {
	.name  = "qbus",
	.match = qbus_bus_match,
};

static int __init qbus_bus_init(void)
{
	return bus_register(&qbus_bus_type);
}

postcore_initcall(qbus_bus_init);


EXPORT_SYMBOL(qbus_register_driver);
EXPORT_SYMBOL(qbus_unregister_driver);
EXPORT_SYMBOL(qbus_bus_type);

