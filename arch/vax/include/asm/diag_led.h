#ifndef _VAX_ASM_DIAG_LED_H
#define _VAX_ASM_DIAG_LED_H

/*
 * If anybody wants to use this driver, please fix it for your VAX. Should
 * be fairly easy with this help:
 *
 * $ grep DIAGDISP ../../vms-defs/lib.hex
 * literal IO420$AW_DIAGDISP = 0x20080010;  !  DIAGNOSTIC DISPLAY REG WRITE ONLY
 * literal IO43$AW_DIAGDISP = 0x20080010;
 * literal IO4A$AW_DIAGDISP = 0x20080010;
 * literal IO440$AW_DIAGDISP = 0x20080010;
 * literal IO46$AW_DIAGDISP = 0x20080010;
 * literal IO49$AW_DIAGDISP = 0x25800004;
 * literal IO1303$AW_DIAGDISP = 0x25800004;
 *
 * If I don't get feedback that this driver is generally useful, it may be
 * removed after dz11 hacking is finished. --jbglaw
 */

#define DIAG_LED_KA42_BASE	0x20080010
#define DIAG_LED_KA43_BASE	0x20080010
#define DIAG_LED_KA46_BASE	0x20080010
#define DIAG_LED_KA48_BASE	0x20080010
#define DIAG_LED_KA49_BASE	0x25800004
#define DIAG_LED_KA52_BASE	0x20140030
#define DIAG_LED_KA670_BASE	0x20140030
#define DIAG_LED_VXT_BASE	0x200c1000

extern int		diag_led_set_state (unsigned char state);
extern unsigned char	diag_led_get_state (void);
extern int		diag_led_on (int led_num /* 0..7 */);
extern int		diag_led_off (int led_num /* 0..7 */);

#endif /* _VAX_ASM_DIAG_LED_H */
