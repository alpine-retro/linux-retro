/*
 *  $Id$
 *
 *  Copyright (C) 2000  Kenn Humborg
 *
 *  This file contains generic machine vector handlers for the
 *  KA42 and KA43 CPUs in the RIGEL-based VAXstation 3100
 *
 *  2000/04/01 Mattias Nordlund
 *             Fixed the cache initializing, added the functions
 *             ka43_cache_disbale/enable/clear and moved some stuff around.
 *  atp jun 2001 - machine check implementation
 *  atp Jul 2001 - diagmem remap functions 
 */

#include <linux/types.h>   /* For NULL */
#include <linux/kernel.h>  /* For printk */

#include <linux/config.h>

#include <asm/io.h>
#include <asm/mtpr.h>
#include <asm/mv.h>
#include <asm/vaxcpu.h>
#include <asm/vsa.h>
#include <asm/tlbflush.h>
#include <asm/ka43.h>

#include <asm/clock.h>   /* for clock_init routines */
 
void ka43_pre_vm_init(void);
void ka43_post_vm_init(void);
void ka43_cache_reset(void);
void ka43_cache_disable(volatile unsigned int *creg_addr);
void ka43_cache_clear(volatile unsigned int *ctag_addr);
void ka43_cache_enable(volatile unsigned int *creg_addr);
void ka43_mcheck(void *stkframe);

void ka43_init_devices(void);

const char *ka43_cpu_type_str(void);

/* Internal CPU register space */
static volatile struct ka43_cpu_regs *cpu_regs;
/* We keep the cache page remaps handy incase we want to reset the cache 
   - see the machine check etc.. 
   - perhaps we should bung this in the mv too.
   atp jun 01
 */
static volatile unsigned int *ka43_ctag_addr;
static volatile unsigned int *ka43_creg_addr;


struct ka43_machine_vector {
	struct vax_mv mv;
	unsigned int sidex;
};

struct ka43_machine_vector mv_ka43 = {
	{
		ka43_pre_vm_init,
		ka43_post_vm_init,

		ka4x_prom_putchar,  /* pre_vm_putchar */
		ka4x_prom_getchar,  /* pre_vm_getchar */

		dz11_putchar,  /* post_vm_putchar */
		dz11_getchar,  /* post_vm_getchar */

		NULL,          /* console_init */

		NULL,          /* reboot */
		NULL,          /* halt */
		ka43_mcheck,          /* mcheck - machine check */
	   
		ka43_init_devices,

		ka43_cpu_type_str,
	        ka4x_clock_init,   /* dallas rtc init */
	        NULL                  /* clock base */
	     
	},
	0	/* System ID Extension from ROM */
};

char *ka43_mctype[MC43_MAX+1] = {
	"no error (0)",                 /* Code 0: No error */
	"FPA: protocol error",          /* Code 1-5: FPA errors */
	"FPA: illegal opcode",
	"FPA: operand parity error",
	"FPA: unknown status",
	"FPA: result parity error",
	"unused (6)",                   /* Code 6-7: Unused */
	"unused (7)",
	"MMU error (TLB miss)",         /* Code 8-9: MMU errors */
	"MMU error (TLB hit)",
	"HW interrupt at unused IPL",   /* Code 10: Interrupt error */
	"MOVCx impossible state",       /* Code 11-13: Microcode errors */
	"undefined trap code (i-box)",
	"undefined control store address",
	"unused (14)",                  /* Code 14-15: Unused */
	"unused (15)",
	"PC tag or data parity error",  /* Code 16: Cache error */
	"data bus parity error",        /* Code 17: Read error */
	"data bus error (NXM)",         /* Code 18: Write error */
	"undefined data bus state",     /* Code 19: Bus error */
};


/* Defined over in drivers/char/dz.c */
extern unsigned long dz_serial_console_init(unsigned long, unsigned long);


void ka43_pre_vm_init(void)
{
   mv_ka43.sidex = *(unsigned int *)RIGEL_SIDEX_ADDR;
}

/* dont call ka43_cache_reset before this function (unlikely) */
void ka43_post_vm_init(void)
{
#ifdef CONFIG_DZ
   init_dz11_console(0x200A0000, 3);

   dz_serial_console_init(0, 0);
#endif

   cpu_regs = ioremap(KA43_CPU_BASE, KA43_CPU_SIZE);
   ka43_creg_addr = ioremap(KA43_CH2_CREG, 1);
   ka43_ctag_addr = ioremap(KA43_CT2_BASE, KA43_CT2_SIZE);

   /* Disable parity on DMA and CPU memory accesses.  Don't know what the
      story is with this, but VMS seems do this too...  */
   cpu_regs->parctl = 0;

  /*
   * Resetting the cache involves disabling it, then clear it and enable again.
   */
   ka43_cache_reset();
}

void ka43_cache_disable(volatile unsigned int *creg_addr)
{
   __mtpr(KA43_PCS_REFRESH, PR_PCSTS);       /* disable primary cache */
   __mtpr(__mfpr(PR_PCSTS), PR_PCSTS);       /* clear error flags */

   /* disable secondary cache */
   *creg_addr = *creg_addr & ~KA43_SESR_CENB;

   /* clear error flags */
   *creg_addr = KA43_SESR_SERR | KA43_SESR_LERR | KA43_SESR_CERR;
}

void ka43_cache_clear(volatile unsigned int *ctag_addr)
{
   int i;
  
   for (i = 0; i < 256; i++)
   {
      __mtpr(i*8, PR_PCIDX);
      __mtpr(KA43_PCTAG_PARITY, PR_PCTAG);
   }

   __mtpr(KA43_PCS_FLUSH | KA43_PCS_REFRESH, PR_PCSTS);
   
   for (i = 0; i < KA43_CT2_SIZE / sizeof(*ctag_addr); i++)
   {
      ctag_addr[i] = 0xff;
   }
}

void ka43_cache_enable(volatile unsigned int *creg_addr)
{
   volatile char *membase = (void*)0x80000000;     /* physical 0x00 */
   int i,val;

   /* enable primary cache */
   __mtpr(KA43_PCS_FLUSH | KA43_PCS_REFRESH, PR_PCSTS);  /* flush */

   /* enable secondary cache */
   *creg_addr = KA43_SESR_CENB;
   for (i=0; i<128*1024; i++) {
      val += membase[i]; 
   }
   __mtpr(KA43_PCS_ENABLE | KA43_PCS_REFRESH, PR_PCSTS); /* enable */
}

void ka43_cache_reset(void)
{
  /*
   * Resetting the cache involves disabling it, then clear it and enable again.
   */
   ka43_cache_disable(ka43_creg_addr);
#if 0
   ka43_cache_clear(ka43_ctag_addr);
   ka43_cache_enable(ka43_creg_addr);
#endif
}

void ka43_init_devices(void)
{
#ifdef CONFIG_VSBUS
	vsbus_setup();
#endif /* CONFIG_VSBUS */
}


const char *ka43_cpu_type_str(void)
{
   return "KA43";
}

/* if this seems very similar to the netbsd implementation, then
 * it is. After all how many ways can you check a sequence of flags?
 */
void ka43_mcheck(void *stkframe)
{
   /* map the frame to the stack */
   struct ka43_mcframe *ka43frame = (struct ka43_mcframe *)stkframe;
   
   /* tell us all about it */
   printk("KA43: machine check %d (0x%x)\n", ka43frame->mc43_code, ka43frame->mc43_code);
   printk("KA43: reason: %s\n", ka43_mctype[ka43frame->mc43_code & 0xff]);
   printk("KA43: at addr %x, pc %x, psl %x\n",ka43frame->mc43_addr,ka43frame->mc43_pc,ka43frame->mc43_psl);    
   /* fixme check restart and first part done flags */
   
   if ((ka43frame->mc43_code & KA43_MC_RESTART) ||
       (ka43frame->mc43_psl & KA43_PSL_FPDONE)) {
	    printk("KA43: recovering from machine-check.\n");
	    ka43_cache_reset();     /* reset caches */
	    return;             /* go on; */
       }
   
   /* Unknown error state, panic/halt the machine */
   printk("KA43: Machine Check - unknown error state - halting\n");

   printk("\nStack dump\n"); 
   hex_dump((void *)(&stkframe), 256);
   dump_cur_regs(1);
   show_cpu_regs();

   machine_halt();
}

/* slap the KA43_DIAGMEM bit on an area of S0 memory - used by drivers */
/* size is the size of the region in bytes */
void ka43_diagmem_remap(unsigned long int address, unsigned long int size)
{
		 /*
		 * The KA43 seems to be nicely fscked up...  All physical memory
		 * is accessible from 0x00000000 up (as normal) and also from
		 * 0x28000000 (KA43_DIAGMEM) in IO space.  In order to reliably
		 * share memory with the LANCE, we _must_ read and write to this
		 * shared memory via the DIAGMEM region.  Maybe this bypasses
		 * caches or something...  If you don't do this you get evil
		 * "memory read parity error" machine checks.
		 */

		/* You MUST remember to clear the DIAGMEM bits in these PTEs
		   before giving the pages back to free_pages() */

		int i;	   
		pte_t *p = GET_SPTE_VIRT(address);
   
	        printk(KERN_DEBUG "KA43: enabling KA43_DIAGMEM for memory from (%8lx) to (%8lx)\n",address, address+size);
   
		for (i=0; i<(size>>PAGE_SHIFT); i++, p++) {
			set_pte(p, __pte(pte_val(*p) | (KA43_DIAGMEM >> PAGELET_SHIFT)));
			__flush_tlb_one(address + i * PAGE_SIZE);
		}
}
