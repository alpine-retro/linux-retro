/* $Id$
 *  initialise the VM system.
 * Copyright atp Nov 1998 
 * GNU GPL
 */

#include <linux/kernel.h>
#include <linux/mm.h>
#include <linux/swap.h>
#include <linux/bootmem.h>
#include <linux/init.h>

#include <asm/pgtable.h>
#include <asm/pgalloc.h>
#include <asm/rpb.h>

#define VAX_INIT_DEBUG

static unsigned long totalram_pages;

unsigned long empty_zero_page[PAGE_SIZE /
			      sizeof(unsigned long)]
    __attribute__ ((__aligned__(PAGE_SIZE)));

pte_t *pg0;

#ifndef CONFIG_SMP
struct pgtable_cache_struct quicklists;
#endif



/* This is task 0's PGD structure.  Entries 4 and 5 will be filled with
   the system page table base and size by head.S.  The remaining
   entries (0 to 3) will be left at zero as there is no valid user
   context in task 0. */

pgd_t swapper_pg_dir[PTRS_PER_PGD];
pmd_t swapper_pm_dir[2048] __attribute__ ((__aligned__(8192)));  /* two pages for the kernel S0 pmd */

/*
 * In other architectures, paging_init sets up the kernel's page tables.
 * In Linux/VAX, this is already done by the early boot code. For the 
 * physical RAM. In this routine we initialise the remaining areas of 
 * the memory, and system page table.
 */
void __init paging_init()
{
    hwpte_t *pte, *lastpte; 
    unsigned int ii;
   
    /* sort out page table. */
    pg0 = (pte_t *)SPT_BASE;
    
    /* set up pmd */
    swapper_pg_dir[2].pmd  = (unsigned int)swapper_pm_dir;
      
    /* FIXME: This is where the VMALLOC stuff from head.S should go */
    
    printk("VAXMM: Initialising mm layer for %d tasks of size %dMB\n",TASK_MAXUPRC,(TASK_WSMAX>>20));
    /* 
     * Size the process page table slots. See asm/mm/task.h for details
     * The _START and _END macros are from pgtable.h
     * This is all in PAGELETS and HWPTES, hence no set_pte
     */
    pte = (hwpte_t *)GET_SPTE_VIRT(VMALLOC_END);
    lastpte = (hwpte_t *)GET_SPTE_VIRT(TASKPTE_START);
    ii=0;
    /* clear this area */ 
    while (pte<lastpte) {
       *pte++ = __hwpte(0x00000000);
       ii++;
    }
    /* this is stored in hwptes */
    SPT_LEN += ii; 
   
    pte = (hwpte_t *)GET_SPTE_VIRT(TASKPTE_START);
    lastpte = pte + SPT_HWPTES_TASKPTE;
    /* clear this area */ 
    while (pte<lastpte) {
       *pte++ = __hwpte(0x00000000);
    }
    /* this is stored in hwptes */
    SPT_LEN += SPT_HWPTES_TASKPTE;
    __mtpr(SPT_LEN, PR_SLR);
    flush_tlb();

    printk("VAXMM: system page table base %8lx, length (bytes) %8lx length (ptes) %8lx\n",SPT_BASE,SPT_SIZE,SPT_LEN);
    
    /* clear the quicklists structure */
    memset(&quicklists,0,sizeof(quicklists));
}

#if DEBUG_POISON
static void kill_page(unsigned long pg)
{
    unsigned long *p = (unsigned long *) pg;
    unsigned long i = PAGE_SIZE, v = 0xdeadbeefdeadbeef;
    do {
	p[0] = v;
	p[1] = v;
	p[2] = v;
	p[3] = v;
	p[4] = v;
	p[5] = v;
	p[6] = v;
	p[7] = v;
	i -= 64;
	p += 8;
    } while (i != 0);
}
#else
#define kill_page(pg)
#endif

void mem_init(void)
{
    max_mapnr = num_physpages = max_low_pfn;

   /* clear the zero-page */
   memset(empty_zero_page, 0, PAGE_SIZE);
   
   /* this will put all low memory onto the freelists */
   
    totalram_pages += free_all_bootmem();
    high_memory = (void *) __va((max_low_pfn) * PAGE_SIZE);

    printk("Memory: %luk/%luk available\n",
	   (unsigned long) nr_free_pages() << (PAGE_SHIFT-10), max_mapnr << (PAGE_SHIFT-10));

    return;
}

void free_initmem(void)
{
    extern char __init_begin, __init_end;
    unsigned long addr;

    addr = (unsigned long) (&__init_begin);
    for (; addr < (unsigned long) (&__init_end); addr += PAGE_SIZE) {
	mem_map[MAP_NR(addr)].flags &= ~(1 << PG_reserved);
	atomic_set(&mem_map[MAP_NR(addr)].count, 1);
	kill_page(addr);
	free_page(addr);
    }
    printk("Freeing unused kernel memory: %dk freed\n",
	   (&__init_end - &__init_begin) >> 10);
}

void
show_mem(void)
{
	long i,free = 0,total = 0,reserved = 0;
	long shared = 0, cached = 0;

	printk("\nMem-info:\n");
	show_free_areas();
	printk("Free swap:       %6dkB\n",nr_swap_pages<<(PAGE_SHIFT-10));
	i = max_mapnr;
	while (i-- > 0) {
		total++;
		if (PageReserved(mem_map+i))
			reserved++;
		else if (PageSwapCache(mem_map+i))
			cached++;
		else if (!page_count(mem_map+i))
			free++;
		else
			shared += atomic_read(&mem_map[i].count) - 1;
	}
	printk("%ld pages of RAM\n",total);
	printk("%ld free pages\n",free);
	printk("%ld reserved pages\n",reserved);
	printk("%ld pages shared\n",shared);
	printk("%ld pages swap cached\n",cached);
	printk("%ld pages in page table cache\n",pgtable_cache_size);
	show_buffers();
}


#ifdef CONFIG_BLK_DEV_INITRD
void free_initrd_mem(unsigned long start, unsigned long end)
{
	if (start < end)
		printk ("Freeing initrd memory: %ldk freed\n", (end - start) >> 10);
	for (; start < end; start += PAGE_SIZE) {
		ClearPageReserved(virt_to_page(start));
		set_page_count(virt_to_page(start), 1);
		free_page(start);
		totalram_pages++;
	}
}
#endif

void si_meminfo(struct sysinfo *val)
{
    val->totalram = totalram_pages;
    val->sharedram = 0;
    val->freeram = nr_free_pages();
    val->bufferram = atomic_read(&buffermem_pages);
    val->totalhigh = 0;
    val->freehigh = 0;
    val->mem_unit = PAGE_SIZE;
    return;
}

/* 
 * atp Mar 2002.
 * The pmd cache is now separate, as it is a two page block of 
 * memory. ptes are 1 page.  I'd like to separate the pmd from the 
 * pgtable_cache_sz. Later.
 */
int do_check_pgt_cache(int low, int high)
{
  int freed = 0;
   
  if(pgtable_cache_size > high) {
    do {
//      if(pmd_quicklist) {
//	free_pmd_slow(pmd_alloc_one_fast(NULL, 0));
//	 freed++;
//	 freed++;   /* a two page block */
//      }    
      if(pte_quicklist){
         free_pte_slow(pte_alloc_one_fast(NULL,0));
	 freed++;
      }
    } while(pgtable_cache_size > low);
  }
  return freed;
}

