/* $Id$
 *  
 * pgalloc.c  Routines from include/asm-vax/mm/pgalloc.h 
 *            Allocation of page table entries and so forth. 
 * 	     
 *            This is the main part of the VAX specific memory layer.
 * 
 *  Copyright atp Jun 2001 - complete rewrite.
 *  atp aug 2001  - add in stuff for vmalloc to work (pmd_alloc_kernel) 
 *   		    fix mistake in pte_alloc_kernel.
 *  atp 21 aug 01 - make TASK_WSMAX what was intended, add in segv stuff. 
 * 
 * License: GNU GPL
 */

#include <linux/sched.h>
#include <linux/mm.h>
#include <asm/page.h>
#include <asm/pgtable.h>
#include <asm/pgalloc.h>
#include <asm/mmu_context.h>

extern void vaxpanic(char *reason); 

#undef VAX_MM_PGALLOC_DEBUG

/* 
 * allocate a pgd. We don't - at present, need to worry about 
 * maintaining a bit map as we put pgds that are finished with 
 * on our quicklists pool 
 */
pgd_t *get_pgd_fast(void)
{
	unsigned long *ret;

	if ((ret = pgd_quicklist) != NULL) {
		pgd_quicklist = (unsigned long *)(*ret);
		ret[0] = 0;
		pgd_cache_size--;
	}
	return (pgd_t *)ret;
}

/* allocate a pgd */
pgd_t *pgd_alloc(struct mm_struct *mm)
{
   	/*  this is rather wasteful, as only a few longwords are 
	 * used in the entire 4kb page. Perhaps we can do something
	 * smarter here by using the quicklists to pack the pgds into
	 * a single page. */
       pgd_t *ret;
       unsigned long taskslot;

       /* grab a pgd off the cache */
       ret = get_pgd_fast();
           
       if (!ret) {
	 /* check if we have run out of balance slots */
            if (pgd_slots_used >= TASK_MAXUPRC) return (pgd_t *)NULL;	   
	    ret = (pgd_t *)__get_free_page(GFP_KERNEL);
	    taskslot = GET_TASKSLOT(pgd_slots_used);
	    /* one more slot used */
	    pgd_slots_used++;
  	    ret[0].pmd = 0;  /* These are blank */
	    ret[1].pmd = 0;
	  
       } else {
	    /* pgd_clear keeps this */
	    taskslot=ret->slot;
       }
	  
      if (ret) {
	   
	  /* set the values of the base + length registers */
          ret[0].br = taskslot+ (P0PTE_OFFSET); /* skip the PMD */
	  ret[0].lr = 0x0;
	  /* this comes in handy later */
	  ret[0].slot = taskslot;
	  /* p1br points at what would be page mapping 0x40000000 (i.e. the _end_ of the slot)*/
	  ret[1].br = taskslot+ (P1PTE_OFFSET) - 0x800000 ;
	  /* This is the unmapped number of PTEs */
	  ret[1].lr = 0x40000;
	  ret[1].slot = taskslot;
          
	  ret[0].segment = 0;
	  ret[1].segment = 1;

#ifdef VAX_MM_PGALLOC_DEBUG	 
      	  printk(KERN_DEBUG "VAXMM:pgd_alloc: p0: %8lX, %8lX, p1: %8lX, %8lx, slot %ld, taskslot %8lx\n", ret[0].br, ret[0].lr, ret[1].br, ret[1].lr, pgd_slots_used-1, ret[0].slot);
#endif
	  /* set the s0 region, from the master copy in swapper_pg_dir */
	  memcpy(ret + USER_PTRS_PER_PGD, swapper_pg_dir + USER_PTRS_PER_PGD, (PTRS_PER_PGD - USER_PTRS_PER_PGD) * sizeof(pgd_t));
	}
	return ret;
}

void pgd_clear(pgd_t * pgdp)
{
   /* wipe a pgd structure carefully -- this is probably overkill */
   pgdp->pmd=0;
   
   if (pgdp->segment) {
	  /* p1br points at what would be page mapping 0x40000000 */
	  pgdp->br = pgdp->slot+ (P1PTE_OFFSET) - 0x800000 ;
	  /* This is the unmapped number of PTEs */
	  pgdp->lr = 0x40000;
   } else {
          pgdp->br = pgdp->slot+ (P0PTE_OFFSET); /* skip the PMD */
	  pgdp->lr = 0x0;
   }
}


/* we used to call this routine pmd_alloc. At vn 2.4.3 pmd_alloc got removed
 * to include/linux/mm.h, and we have now pgd_populate and pmd_populate. 
 * this is pgd_populate */
void pgd_populate(struct mm_struct *mm, pgd_t *pgd, pmd_t *pmd)
{
   /* 
    * we have a two page block of memory, allocated via pmd_alloc by
    * pmd_alloc_one. This needs to be remapped into the appropriate pmd
    * section in the taskslot in S0 space. 
    * recap: The taskslot holds all the ptes in a contiguous section of
    *        S0 address space. The amounts of virtual address space are 
    *        mapped out at boot time, from the constants in asm-vax/mm/task.h
    *        The first four pages of this region are "pmd" pages, used as 
    *        the bookkeeping information, which is normally done by the pgd 
    *        page on 32bit processors. But we have hijacked the pgds to 
    *        represent the four VAX memory segments, and to hold all the 
    *        base/length register information and other related stuff. 
    *
    * updated atp Mar 2002.  pgd_populate, remove PGD_SPECIAL botch.
    */
        unsigned int is_p1;
        pmd_t *s0addr;
   
   
        is_p1 = pgd->segment;

#ifdef VAX_MM_PGALLOC_DEBUG
        printk(KERN_DEBUG "VAXMM: Calling pgd_populate with (mm=%8p, pgd=%8p, pmd=%8lx\n",mm,pgd,pgd->pmd);
#endif	   
        /* sanity check */
        if (pgd->pmd) {
#ifdef VAX_MM_PGALLOC_DEBUG
	   printk(KERN_DEBUG "VAXMM: Calling pmd_alloc on already allocated page (pgd=%8p,pmd=%8lx)\n",pgd,pgd->pmd);
#endif	   
	   return;
	}
   
        /* calculate which bit of the page table area this page fits into */
        s0addr = (pmd_t *)pgd->slot;  /* base of the slot */       
        s0addr +=  (is_p1) ? (P1PMD_OFFSET/sizeof(pmd_t)): (P0PMD_OFFSET/sizeof(pmd_t));
   
        /* remap and clear the first page */
        remap_and_clear_pte_page(s0addr, (pte_t *)pmd);   
   
        /* this is the pointer to our pmd table. */
        pgd->pmd=(unsigned long)s0addr;
   
        /* this is a two page block of memory */
	s0addr += (PAGE_SIZE/sizeof(pmd_t));
        pmd += (PAGE_SIZE/sizeof(pmd_t));

        remap_and_clear_pte_page(s0addr, (pte_t *)pmd);   

#ifdef VAX_MM_PGALLOC_DEBUG   
        printk(KERN_DEBUG "VAXMM: pmd_alloc: pgd %8p, pgd->br %8lx, pgd->lr %8lx, \n\tpgd->pmd %8lx\n",pgd,pgd->br, pgd->lr, pgd->pmd);
#endif   
   	return;
}

/* This inverts the remapping done in remap_and_clear */ 
pte_t *get_pageaddr_from_pte(pte_t *ptep)
{
   pte_t  *addr;
   pte_t *s0pte;
   
   s0pte = GET_SPTE_VIRT(ptep);
   
   addr = (pte_t *)(((pte_val(*s0pte)&PAGELET_PFN_MASK)<<PAGELET_SHIFT)|PAGE_OFFSET);
   return addr;
}
   
/* free a 'pmd'. */
void pmd_free(pmd_t *pmd)
{
   pmd_t *pmdp;
   pmdp = pmd+(PAGE_SIZE/sizeof(pmd_t));
#ifdef VAX_MM_PGALLOC_DEBUG   
   printk(KERN_DEBUG "VAXMM:pmd_free: freeing pmd %p\n",pmd);
#endif   
   /* This is a double page block */
   free_pmd_fast((pmd_t *)get_pageaddr_from_pte((pte_t *)pmd)); 
   /* invalidate the S0 ptes that map this, one per page */
   remap_pte_invalidate(pmd);
   remap_pte_invalidate(pmdp);
}

/* remap a given page to be part of a contiguous page table for p0/1 space 
 * 
 * This is like remap_pte_range in memory.c but VAX specific 
 * 
 * s0addr is the address in S0 space that we need to remap the page 
 * pointed at by pte_page to. We also clear the page pointed at by pte_page
 */
void remap_and_clear_pte_page(pmd_t *s0addr, pte_t *pte_page)
{
   
   pte_t *s0pte;
   
   /* sanity checks */
   if (!s0addr) {
      vaxpanic("VAXMM: null S0 address in remap_and_clear_pte_page!\n");
      return;
   }
   if (!pte_page) {
      vaxpanic("VAXMM: null pte_page in remap_and_clear_pte_page!\n");
      return;
   }
   
   /* locate the S0 pte that describes the page pointed to by s0addr */

   s0pte = GET_SPTE_VIRT(s0addr);
   
   /* is it already pointing somewhere? */
#ifdef VAX_MM_PGALLOC_DEBUG   
   if (pte_present(*s0pte)) {
      printk(KERN_DEBUG "VAXMM: S0 pte %8p already valid in remap_and_clear_pte_page??\n",s0pte);
   }
#endif   
   
   clear_page(pte_page);
   
   /* zap the map */
   set_pte(s0pte,__mk_pte((unsigned long int)pte_page,__pgprot(_PAGE_VALID|_PAGE_KW)));
//   print_pte(s0pte);
   flush_tlb_all();
   
} 

/* invalidate the S0 pte that was remapped to point at this page */
void remap_pte_invalidate(pmd_t *s0addr)
{
   pte_t *s0pte;
   
   /* sanity checks */
   if (!s0addr) {
      vaxpanic(KERN_ERR "VAXMM: null S0 address in remap_and_clear_pte_page!\n");
      return;
   }
   /* locate the S0 pte that describes the page pointed to by s0addr */
   
   s0pte = GET_SPTE_VIRT(s0addr);
   
   set_pte(s0pte, pte_mkinvalid(*s0pte));
   /* FIXME: these flush_tlb_alls need replacing with flush_tlb_8 */
    flush_tlb_all();
//   __flush_tlb_one(s0addr);
}

/* 
 * Allocate a page, to hold page table entries for a user process.
 *
 * We grab a random page. The only catch is that it must be virtually
 * contiguous within the P0 or P1 page tables, which are held in S0
 * space. So, we remap the page table area in S0 space too. 
 *
 * The idea here is that a given task has an area in kernel
 * address space that is TASK_WSMAX+TASK_STKSIZE in size (plus a few other bits). 
 * This space is  initially unmapped. If the process needs to expand its page table 
 * (by mapping a page beyond the end of the relevant process page table)
 * It can as long as it doesnt go beyond TASK_WSMAX in P0 and TASK_STKSIZE in P1.
 * See asm-vax/mm/task.h for details. 
 * 
 * We make use of the knowledge that the pmd is a single block, to work back
 * to the pgd, which is where the base and length register values are held. 
 *
 * pmd is a pointer to the slot in our bogus pmd table we want to use.
 * 
 * free_pte_fast:
 * We may have to allocate many pages to hold ptes, as our page table is 
 * not sparse. So, we just pop the pte we have been given by the upper 
 * layers on the pte cache, and reallocate it as needed. Its not exactly 
 * in tune with all the page table locking done in pte_alloc, but this is 
 * square peg in a decidedly round hole, and the page table locking is one
 * of the corners.
 * We used to have our own pte_alloc_one. This is now called vax_pte_alloc_one.
 * 
 * pte_alloc_kernel:
 *  If we get handed a request to map something into S0 or S1 space, then
 * we dont do it. S0 page tables are fixed by the need to be contiguous 
 * in PHYSICAL memory. On a running system, expansion of or copying of the
 * system page tables are almost impossible (its the "find me a couple of 
 * megabytes of continuous physical ram" problem). 
 * 
 * FIXMES: page table locking.
 */

void pmd_populate(struct mm_struct *mm, pmd_t * pmd, pte_t *pte)
{
   pgd_t *pgdp;
   pmd_t *pmd_basep, *s0addr;
   unsigned long int current_last_page,pgd_segment,target_page;
   unsigned long int npages,pte_number,adjusted_address, is_p1;
   pte_t *pte_page;
   pmd_t *pmdi;
   long int direction,ii;
   
   pmd_basep = (pmd_t *)((unsigned long)pmd & PTE_TASK_MASK);  /* base of the pmd */

   /* see note above */
   free_pte_fast(pte);
   
#ifdef VAX_MM_PGALLOC_DEBUG   
   printk(KERN_DEBUG "VAXMM:pmd_populate: mm %8p, pgd %8lx, pmd %8lx, pmd_basep %8lx, pmd_val %8lx,\n",mm,mm->pgd,pmd,pmd_basep,pmd_val(*pmd));
#endif   
   /* 
    * This is the base of the pgd array. We need to check which pgd 
    * entry we need. This is a bit clunky, but better than what was here 
    * before.
    */
   pgdp = mm->pgd;  

   if (!pgdp) {
      printk(KERN_ERR "VAXMM: null pgd ptr in task mm struct %8p\n",mm);
      goto give_segv;
   }
   
   /* decide on the segment we are in */
   pgd_segment=0;
   while ((pgdp[pgd_segment].pmd != (unsigned long)pmd_basep)&&(pgd_segment<4)) {
     pgd_segment++;
   }
   
   switch(pgd_segment) {
    case 0: 
    case 1:
      /* user segments */
      is_p1=pgd_segment;
      pgdp = &pgdp[pgd_segment];
      break;
    case 2:
      /* pte_alloc_kernel?, should we free the pte here? */
#ifdef VAX_MM_PGALLOC_DEBUG   
  printk(KERN_DEBUG "VAXMM:pmd_populate: kernel S0 segment pmd, %p, pte %8lx\n",pmd,pte);  
#endif
      pgdp = &pgdp[2];		/* swapper_pg_dir */
      pmd_populate_S0(pgdp, pmd);
      return;
    case 3:
    default:
      /* no match - something has gone very wrong. free ptes? send segv?  */
#ifdef VAX_MM_PGALLOC_DEBUG   
  printk(KERN_DEBUG "VAXMM:pmd_populate: kernel S1 segment pmd, %p, pte %8lx\n",pmd,pte);  
#endif
      printk( KERN_ERR "VAXMM: pmd_populate: Attempting to set S1 pte. pmd, %p, pte %p\n",pmd,pte);
      goto give_segv;
      return;
   }   
   
   /* make an adjusted address + calculate linear page table entry */
   
   adjusted_address = (((pmd-pmd_basep))<<(PAGE_SHIFT+7));
          
   /* enforce wsmax memory limits */
   if (is_p1){  
      adjusted_address |= 0x40000000;
      if (adjusted_address <= (PAGE_OFFSET-TASK_STKMAX)) {
	 printk(KERN_NOTICE "VAXMM: process %p exceeded TASK_STKMAX (%dMB) addr %8lx\n",current,(TASK_STKMAX>>20),adjusted_address);
	 goto give_segv;
      }
      pte_number = (adjusted_address - 0x40000000) >> PAGE_SHIFT;
   } else {
      if (adjusted_address >= (TASK_WSMAX)) {
	 printk(KERN_NOTICE "VAXMM: process %p exceeded TASK_WSMAX (%dMB) addr %8lx\n",current,(TASK_WSMAX>>20),adjusted_address);
	 goto give_segv;
      }
      pte_number = (adjusted_address>>PAGE_SHIFT);
   }

   
   /* check that the pte we want isnt already allocated */
   if (is_p1) {
      if ((pte_number) > (pgdp->lr)) {
#ifdef VAX_MM_PGALLOC_DEBUG	 
	printk(KERN_DEBUG "VAXMM: pte_alloc called on already allocated page (pte %8lx, lr %8lx)\n",pte_number,pgdp->lr);
#endif 
	return;
      }
   } else {
      if ((pte_number) < (pgdp->lr)) {
#ifdef VAX_MM_PGALLOC_DEBUG	 	 
	printk(KERN_DEBUG "VAXMM: pte_alloc called on already allocated page (pte %8lx, lr %8lx)\n",pte_number,pgdp->lr);
#endif	 
	return;
      } 
   }
   
   /* find the current last page in the page table */
   current_last_page = (pgdp->lr >> 7) - 1; /* 128 PTE's per page */
   target_page = pmd_index(adjusted_address);
   
   if (is_p1) {
         npages = current_last_page - target_page + 1;
      /* The s0 address of the current end page in the page table is 
       *  current_last_page * 128 ptes/page * 32 bytes/pte_t + base reg */ 
      
         s0addr =   (pmd_t *) ((((current_last_page)<<7)*BYTES_PER_PTE_T)+pgdp->br);
         direction = -1;
         pmdi = pmd_basep+(current_last_page);
   } else { 
	 npages = target_page - current_last_page;
         s0addr =   (pmd_t *) ((((current_last_page + 1)<<7)*BYTES_PER_PTE_T)+pgdp->br);
         direction = 1;
         pmdi = pmd_basep+(current_last_page + 1);
   }
   
   for (ii=0; ii<npages; ii++) {	
      if (!(pte_page=vax_pte_alloc_one(pmdi))) {
	 printk(KERN_ERR "VAXMM: Unable to expand process page table (pgd=%8p)\n",pgdp);
	 goto give_segv;
      }
      
        /* remap and clear this page */
        remap_and_clear_pte_page(s0addr, pte_page);   
        
        /* set the pmd */
        pmd_val(*pmdi) = (unsigned long) s0addr;

        /* increment/decrement length register. */
	pgdp->lr += (direction*128);
        s0addr += (direction * (PAGE_SIZE>>2));
        pmdi += direction;
        
   }
   
   /* if task == current, the hw registers need to be set */
   if (is_p1) {
      if (current->thread.pcb.p1br == pgdp->br) {
	 current->thread.pcb.p1lr = pgdp->lr * 8;
	 set_vaxmm_regs_p1(pgdp);
	 
      }
   } else {
      if (current->thread.pcb.p0br == pgdp->br) {
	 current->thread.pcb.p0lr = pgdp->lr * 8;
	 set_vaxmm_regs_p0(pgdp);
      }
   }
   
   /* we flush tlb anways as we have touched S0 page tables */
   flush_tlb_all();
   return;

give_segv:
   printk(KERN_NOTICE "VAXMM pmd_populate: sending SIGSEGV to process %p\n",current);
   force_sig(SIGSEGV,current);
   return;
   
} /* pte_alloc */

/*
 * Special case of a system page table pmd entry in the S0 region. 
 * These are never actually allocated, we just enter the existing 
 * allocated page into the system pmd table. Or die horribly if its outside
 * the existing limits.
 */
void pmd_populate_S0(pgd_t *pgd, pmd_t *pmd)
{
   pmd_t *pmd_base;
   unsigned long int page_address, pte_number;
   pte_t *spte;

   pmd_base = (pmd_t *)pgd->pmd;
   /* get physical page address */
   page_address = (((pmd-pmd_base))<<(PAGE_SHIFT+7));
   /* The length register for S0 is in pagelets */
   pte_number = (page_address>>PAGELET_SHIFT);
   /* convert to a virtual address */
   page_address |= PAGE_OFFSET;
   
   if (pte_number >= pgd->lr) {
      printk(KERN_ERR "VAXMM: attempting to access out of bounds S0 page table entry (address %8lx, pte=%8lx, limit=%8lx)\n",page_address,pte_number, pgd->lr);
      vaxpanic("VAXMM: bugcheck!\n");
      return; 
   }
   
   /* calculate the appropriate system page table entry */
   spte = GET_SPTE_VIRT(page_address);
   /* and enter it into the page table */
   *pmd = __pmd(spte); 
   
   return;
}
/* allocate a page for the page table */
/* This used to be called pte_alloc_one, until that name was used in the
 * arch independent code. See notes above pmd_populate for why this is here 
 */
pte_t * vax_pte_alloc_one(pmd_t *pmd)
{
       if (pmd_none(*pmd)) {
	            pte_t *page = pte_alloc_one_fast(NULL, 0);
	  
	            if (!page) return pte_alloc_one(NULL, 0);
	  
	            return page;
       }
   /* notreached */
      return NULL;
}



/* free the page after recovering the original address */
void pte_free(pte_t *pte)
{
   free_pte_fast(get_pageaddr_from_pte(pte));  
   /* invalidate the S0 pte that maps this */
   remap_pte_invalidate((pmd_t *)pte);
}

/* This is only ever called from do_pgt_cache, all the unmapping have been done
 * before the page has been placed on the pgt cache */
void free_pte_slow(pte_t *pte)
{
   free_page((unsigned long int)pte);
}


/* Find an entry in the third-level page table.. */
#ifdef VAX_MM_PGALLOC_DEBUG   
pte_t * pte_offset(pmd_t * dir, unsigned long address)
{
  unsigned long int offset;
  offset = (pmd_val(*dir)+(((address>>PAGE_SHIFT)&(PTRS_PER_PTE-1))<<SIZEOF_PTE_LOG2)); 
//  printk(KERN_DEBUG "VAXMM:pte_offset: pmd %8p, address %8lx, pte_offset %8lx\n",dir, address, offset);
  return offset;
}
#else
pte_t * pte_offset(pmd_t * dir, unsigned long address)
{
  return (pte_t *)(pmd_val(*dir)+(((address>>PAGE_SHIFT)&(PTRS_PER_PTE-1))<<SIZEOF_PTE_LOG2));
}
#endif


