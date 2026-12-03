// SPDX-License-Identifier: GPL-2.0-only
/*
 * townsfbres.c --- management for FM-TOWNS frame buffer
 *   Written by Shouhei Nishi
 *
 *  1998/12/9 Initial version based on console driver
 */

#include <linux/module.h>
#include <linux/towns_fb.h>
#include <linux/types.h>
#include <linux/ioport.h>
#include <linux/tty.h>
#include <linux/sysfb.h>
#include <linux/screen_info.h>
#include <linux/spinlock.h>

#include <asm/io.h>

static int initilized=0;

static DEFINE_SPINLOCK(towns_fbres_lock);

#define REG_HDS0 0x09
#define REG_HDE0 0x0a
#define REG_HDE1 0x0c
#define REG_VDS0 0x0d
#define REG_VDE0 0x0e
#define REG_VDE1 0x10

/* current CRTC status */
#define N_CRTC_REG 35
static u_short towns_crtc[N_CRTC_REG];

/* Initial CRTC data.  See arch/i386-TOWNS/boot/video.S */
static u_short towns_crtc_mode[][N_CRTC_REG] = {{
    /* 80x30 */
  0x060, 0x2c0, 0x000, 0x000, 0x31f, 0x000, 0x004, 0x000,
  0x419, 0x08a, 0x30a, 0x08a, 0x30a, 0x046, 0x406, 0x046,
  0x406, 0x000, 0x08a, 0x000, 0x080, 0x000, 0x08a, 0x000,
  0x080, 0x058, 0x001, 0x000,0x800f, 0x002, 0x000, 0x192,
  0x15, 0x08, 0x0f
},{ /* 96x32 */
  0x060, 0x322, 0x000, 0x000, 0x397, 0x000, 0x004, 0x000,
  0x433, 0x08a, 0x38a, 0x08a, 0x38a, 0x034, 0x434, 0x034,
  0x434, 0x000, 0x08a, 0x000, 0x080, 0x000, 0x08a, 0x000,
  0x080, 0x058, 0x001, 0x000,0x800f, 0x000, 0x000, 0x1ca,
  0x15, 0x08, 0x0f
},{ /* 80x25,15KHz */
  0x086, 0x610, 0x000, 0x000, 0x71b, 0x006, 0x00c, 0x012,
  0x20c, 0x189, 0x689, 0x189, 0x689, 0x052, 0x1e2, 0x052,
  0x1e2, 0x000, 0x189, 0x080, 0x100, 0x000, 0x189, 0x080,
  0x100, 0x064, 0x007, 0x101,0xc00f, 0x00c, 0x003, 0x1ca,
  0x15, 0x08, 0x0f
},
{  /* 512x480 (32768) */
  0x060, 0x2c0, 0x000, 0x000, 0x31f, 0x000, 0x004, 0x000,
  0x419, 0x0ca, 0x2ca, 0x0ca, 0x2ca, 0x046, 0x406, 0x046,
  0x406, 0x000, 0x0ca, 0x000, 0x080, 0x000, 0x0ca, 0x000,
  0x080, 0x058, 0x001, 0x000,0x800a, 0x002, 0x000, 0x192,
  0x0f, 0x08, 0x0f
}
};

void set_crtc(u_int reg, u_short data)
{
    unsigned long flags;

    if (reg >= N_CRTC_REG)
	return;
    spin_lock_irqsave(&towns_fbres_lock, flags);
    towns_crtc[reg] = data;
    if (reg < 32){
	outb(reg, CRTC_ADDR);
	outw(data, CRTC_DATA);
    } else if (reg < 34){
	outb(reg-32, VOUT_ADDR);
	outb(data, VOUT_DATA);
    } else if (reg < 35){
	outb(data, CRTC_OUTPUTCTRL);
    }
    spin_unlock_irqrestore(&towns_fbres_lock, flags);
}

u_short get_crtc(u_int reg)
{
  return (towns_crtc[reg]);
}

void townsfbres_set_regset(int video_mode)
{
    int i;

    for(i=0; i<N_CRTC_REG; i++){
	set_crtc(i, towns_crtc_mode[video_mode][i]);
	towns_crtc[i] = towns_crtc_mode[video_mode][i];
    }
}

void townsfbres_doresize(unsigned int w, unsigned int h)
{
    unsigned int w2, h2;

    w2 = w*8 + towns_crtc[REG_HDS0];
    h2 = h*32 + towns_crtc[REG_VDS0];

    set_crtc(REG_HDE0, w2);
    set_crtc(REG_HDE1, w2);
    set_crtc(REG_VDE0, h2);
    set_crtc(REG_VDE1, h2);
}

static void townsfbres_init(void)
{
	int video_mode;
	struct screen_info *si = &screen_info;

	if(initilized) return;
	initilized=1;
	if ((video_mode = si->orig_video_mode) > 2)
		video_mode = 0;
        memcpy(towns_crtc, towns_crtc_mode[video_mode], sizeof towns_crtc);

	/* this part must be called after kmem_cache_init() */
	request_region(0x0440,16,"crtc");
	request_region(0xfd90,32,"crtc");
}

void townsfbres_regist(const char *name)
{
	if(!initilized) townsfbres_init();
	printk("Using TOWNS frame buffer resource by %s is started.\n",name);
}

void townsfbres_unregist(const char *name)
{
	printk("Using TOWNS frame buffer resource by %s is ended.\n",name);
}

#ifdef MODULE
int init_module(void)
{
    townsfbres_init();
    return 0;
}

void cleanup_module(void)
{
	release_region(0x0440,16);
	release_region(0xfd90,32);
}
#endif /* MODULE */

/*
 *  Visible symbols for modules
 */

EXPORT_SYMBOL(townsfbres_regist);
EXPORT_SYMBOL(townsfbres_unregist);
EXPORT_SYMBOL(townsfbres_set_regset);
EXPORT_SYMBOL(townsfbres_doresize);
EXPORT_SYMBOL(get_crtc);
EXPORT_SYMBOL(set_crtc);
