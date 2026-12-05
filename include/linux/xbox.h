/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _LINUX_XBOX_H
#define _LINUX_XBOX_H

#include <linux/types.h>
#include <linux/sizes.h>

/*
 * Original Xbox (2001) platform constants.
 *
 * The SMC (System Management Controller) is reached through the MCPX
 * SMBus controller at a fixed I/O port.  It is not a PCI SMBus device
 * with a relocatable BAR, which is why this lives outside i2c-nforce2.
 *
 * Derived from the xbox-linux 2.6.16 patch include/linux/xbox.h.  The
 * original file carried no copyright header; the SMC protocol was
 * developed by the xbox-linux project.
 */
#define XBOX_SMB_IO_BASE		0xc000
#define XBOX_SMB_HOST_STATUS		(XBOX_SMB_IO_BASE + 0x0)
#define XBOX_SMB_GLOBAL_ENABLE		(XBOX_SMB_IO_BASE + 0x2)
#define XBOX_SMB_HOST_ADDRESS		(XBOX_SMB_IO_BASE + 0x4)
#define XBOX_SMB_HOST_DATA		(XBOX_SMB_IO_BASE + 0x6)
#define XBOX_SMB_HOST_COMMAND		(XBOX_SMB_IO_BASE + 0x8)

/* XBOX_SMB_HOST_STATUS bits used by the SMC protocol. */
#define XBOX_SMB_STATUS_DONE		0x10
#define XBOX_SMB_STATUS_ERROR		0x26

#define XBOX_SMC_ADDRESS		0x10
#define XBOX_TV_ADDRESS			0x45

struct i2c_adapter;

#ifdef CONFIG_I2C_XBOX
extern struct i2c_adapter *xbox_smbus_adapter;
#endif
#ifdef CONFIG_X86_XBOX
extern bool xbox_simulate_drive_locked;
#endif

#define SMC_CMD_POWER			0x02
#define SMC_CMD_TRAY_STATE		0x03
#define SMC_CMD_AV_PACK			0x04
#define SMC_CMD_LED_MODE		0x07
#define SMC_CMD_LED_REGISTER		0x08
#define SMC_CMD_EJECT			0x0c
#define SMC_CMD_INTERRUPT_RESPOND	0x0d
#define SMC_CMD_INTERRUPT_REASON	0x11
#define SMC_CMD_RESET_ON_EJECT		0x19
#define SMC_CMD_SCRATCH_REGISTER	0x1b

#define SMC_SUBCMD_POWER_RESET		0x01
#define SMC_SUBCMD_POWER_CYCLE		0x40
#define SMC_SUBCMD_POWER_OFF		0x80
#define SMC_SUBCMD_RESPOND_CONTINUE	0x04

#define SMC_SUBCMD_EJECT_EJECT		0x00
#define SMC_SUBCMD_EJECT_LOAD		0x01
#define SMC_SUBCMD_RESET_ON_EJECT_ENABLE	0x00
#define SMC_SUBCMD_RESET_ON_EJECT_DISABLE	0x01

/*
 * 4 MiB is enough for 480p and 720p at 32 bpp.  1080i at 32 bpp needs
 * about 8 MiB, which is why the first version does not support it.
 */
#define XBOX_FB_SIZE			SZ_4M

#ifdef CONFIG_X86_XBOX
extern u64 xbox_ram_size;
extern u64 xbox_fb_start;

int machine_is_xbox(void);
void xbox_smc_write(u8 command, u8 data);
int xbox_smc_read(u8 command);
#else
/*
 * The PCI config accessors and a few generic helpers include this header
 * on every x86 build.  Keep the calls out of those objects when the Xbox
 * platform is disabled.
 */
static inline int machine_is_xbox(void) { return 0; }
static inline void xbox_smc_write(u8 command, u8 data) { }
static inline int xbox_smc_read(u8 command) { return -1; }
#endif

static inline void xbox_tray_load(void)
{
	xbox_smc_write(SMC_CMD_EJECT, SMC_SUBCMD_EJECT_LOAD);
}

static inline void xbox_tray_eject(void)
{
	xbox_smc_write(SMC_CMD_EJECT, SMC_SUBCMD_EJECT_EJECT);
}

static inline void xbox_reset(void)
{
	xbox_smc_write(SMC_CMD_POWER, SMC_SUBCMD_POWER_RESET);
}

static inline void xbox_powercycle(void)
{
	xbox_smc_write(SMC_CMD_POWER, SMC_SUBCMD_POWER_CYCLE);
}

static inline void xbox_poweroff(void)
{
	xbox_smc_write(SMC_CMD_POWER, SMC_SUBCMD_POWER_OFF);
}

/*
 * The MCPX exposes its own PCI functions on bus 0, device 0: function 1
 * and 2 have no configuration space and must not be probed.  Any device
 * on a bus other than 0/1, or a device other than 0:0.0 on bus 1, is
 * equally bogus.
 */
#define xbox_pci_blacklisted(bus, slot, func)				\
	((bus) > 1 ||							\
	 ((bus) != 0 && ((slot) != 0 || (func) != 0)) ||			\
	 ((bus) == 0 && (slot) == 0 && ((func) == 1 || (func) == 2)))

#endif /* _LINUX_XBOX_H */
