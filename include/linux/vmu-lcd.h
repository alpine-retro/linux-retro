/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Registration hooks for the SEGA Dreamcast VMU LCD character device.
 *
 * A VMU is a single maple-bus device that exposes the memory card, LCD and
 * clock functions at once, and the maple bus binds only one driver per
 * device.  vmu-flash (the driver that owns the VMU) calls these to hand the
 * LCD function to the vmu-lcd char-device driver.
 */
#ifndef _LINUX_VMU_LCD_H
#define _LINUX_VMU_LCD_H

struct maple_device;

#if IS_ENABLED(CONFIG_VMU_LCD)
int vmu_lcd_register(struct maple_device *mdev);
void vmu_lcd_unregister(struct maple_device *mdev);
#else
static inline int vmu_lcd_register(struct maple_device *mdev) { return 0; }
static inline void vmu_lcd_unregister(struct maple_device *mdev) { }
#endif

#endif /* _LINUX_VMU_LCD_H */
