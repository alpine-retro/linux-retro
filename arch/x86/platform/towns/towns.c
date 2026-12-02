// SPDX-License-Identifier: GPL-2.0-only
#include <linux/platform_device.h>
#include <linux/init.h>
#include <linux/err.h>

static int __init towns_init(void)
{
	struct platform_device *pdev;

	pdev = platform_device_register_simple("townskbd", -1, NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);

	return 0;
}

postcore_initcall(towns_init);
