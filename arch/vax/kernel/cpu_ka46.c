/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains generic machine vector handlers for the
 *  KA46 CPU in the MARIAH-based VAXstation 4000/60
 *
 */

#include <linux/types.h>   /* For NULL */
#include <linux/kernel.h>  /* For printk */
#include <linux/mm.h>
#include <linux/config.h>

#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/vsa.h>
#include <asm/ka46.h>

#include <asm/clock.h>   /* for clock_init routines */
 
void ka46_pre_vm_init(void);
void ka46_post_vm_init(void);
void ka46_cache_disable(void);
void ka46_cache_clear(void);
void ka46_cache_enable(void);
void ka46_dma_init(void);
void ka46_init_devices(void);

const char *ka46_cpu_type_str(void);
unsigned long int *ka46_dmamap;

struct ka46_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};

struct ka46_machine_vector mv_ka46 = {
	{
		ka46_pre_vm_init,
		ka46_post_vm_init,

		ka46_48_49_prom_putchar,  /* pre_vm_putchar */
		ka46_48_49_prom_getchar,  /* pre_vm_getchar */

		dz11_putchar,  /* post_vm_putchar */
		dz11_getchar,  /* post_vm_getchar */

		NULL,          /* console_init */

		NULL,          /* reboot */
		NULL,          /* halt */
		NULL,          /* mcheck - machine check */
	   
		ka46_init_devices,          /* init_devices */
		ka46_cpu_type_str,
                ka4x_clock_init,   /* dallas rtc init */
                NULL                  /* clock base */
	},
	0	/* System ID Extension from ROM */
};

/* Defined over in drivers/char/dz.c */
extern unsigned long dz_serial_console_init(unsigned long, unsigned long);


void ka46_pre_vm_init(void)
{
  /*
   * Resetting the cache involves disabling it, then clear it and enable again.
   *
   */
   ka46_cache_disable();
   ka46_cache_clear();
   ka46_cache_enable();

   mv_ka46.sidex = *(unsigned int *)RIGEL_SIDEX_ADDR;

  __mtpr(PR_ACCS,2); /* Enable floating points */
  printk("ka46: enabled floating point\n");
}

void ka46_post_vm_init(void)
{
   init_dz11_console(0x200A0000, 3);
   dz_serial_console_init(0, 0);
}

const char *ka46_cpu_type_str(void)
{
   return "KA46";
}

void ka46_cache_disable(void)
{
  *(int *)KA46_CCR &= ~KA46_CCR_SPECIO;/* secondary */
  __mtpr(PCSTS_FLUSH, PR_PCSTS);       /* primary */
  *(int *)KA46_BWF0 &= ~KA46_BWF0_FEN; /* invalidate filter */
}

void ka46_cache_clear(void)
{
  int *tmp,i;

  /* Clear caches */
  tmp = (void *)KA46_INVFLT;      /* inv filter */
  for (i = 0; i < 32768; i++)
    tmp[i] = 0;

  /* Write valid parity to all primary cache entries */
  for (i = 0; i < 256; i++) {
    __mtpr(i << 3, PR_PCIDX);
    __mtpr(PCTAG_PARITY, PR_PCTAG);
  }

  /* Secondary cache */
  tmp = (void *)KA46_TAGST;
  for (i = 0; i < KA46_TAGSZ*2; i+=2)
    tmp[i] = 0;
}

void ka46_cache_enable(void)
{
  /* Enable cache */
  *(int *)KA46_BWF0 |= KA46_BWF0_FEN; /* invalidate filter */
  __mtpr(PCSTS_ENABLE, PR_PCSTS);
  *(int *)KA46_CCR = KA46_CCR_SPECIO | KA46_CCR_CENA;
}



void ka46_init_devices(void)
{
   printk("ka46: init_devices\n");
#ifdef CONFIG_VSBUS
	vsbus_setup();
#endif /* CONFIG_VSBUS */

  /* initialise the DMA area */
  ka46_dma_init();
}

void ka46_dma_init(void)
{
   int i;
   unsigned int *base_addr;
   /* at present we just map all of the GFP_DMA region 
    * this is obviously wasteful */ 
   /* grab a block  of 128kb */
   ka46_dmamap = (unsigned long int *)__get_free_pages(GFP_DMA, 5);
   if (ka46_dmamap == NULL) {
      printk(KERN_ERR "KA46 DMA unable to allocate map\n");
      return;
   }

   /* Map all 16MB of I/O space to low 16MB of memory (the GFP_DMA region)*/
   base_addr = ioremap(KA46_DMAMAP,0x4);
   *base_addr = (unsigned int)ka46_dmamap;
   for (i = 0; i < 0x8000; i++) ka46_dmamap[i] = 0x80000000 | i;
   iounmap(base_addr);

   return;   
}
