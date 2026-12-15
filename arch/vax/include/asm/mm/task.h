#ifndef __VAX_MM_TASK_H
#define __VAX_MM_TASK_H
/* task.h - task memory map defines */
/*          atp July 2001.          */
/* These are all used to size the relevant structures in the system 
 * page table, in paging_init (arch/vax/mm/init.c) 
 * 
 * reminder: The vax memory map is not sparse. Every hole in the address
 *           space uses page table entries, and wastes memory. In addition
 *           Because the page tables need to be contiguous, in S0 virtual
 *           memory, we have to allocate contiguous system page table entries,
 *           which, in turn have to be contiguous in physical ram. So we fix
 *           at boot the amount of Virtual Address space that each task has 
 *           available, and the maximum number of tasks that can be run. 
 *           Keep these values as small as you can, or you will waste lots
 *           of memory on useless pagetables. Documentation/arch/vax/memory.txt. 
 * 
 * Mar 2002. Update to 2.4.3 memory management. Thought of a better way 
 *           of workig back to the pgd. Removed PGD_SPECIAL botch.
 */

/* currently allocate 32mb of virtual memory */
/* These defines cover the process memory map, and are in bytes */

/* Please remember to make them a multiple of PAGE_SIZE, or its going to 
 * get wierd here */

/* TASK_WSMAX is the max virtual address space in P0 */
/* TASK_WSMAX must not be larger than 1Gb, it is the sum of the 
 * TXT section - which defines the largest program that can be run,
 * and the MMAP section, which describes how much virtual address space 
 * that program has available to it
 */

/* TASK_TXTMAX is the maximum program size */
#define TASK_TXTMAX     (6*1024*1024)

/* TASK_MMAPMAX is the max space in P0 for the mmap() function ,
   contiguous with TASK_TXTMAX - Its basically the amount of memory you 
   give a process to play with */
#define TASK_MMAPMAX	(58*1024*1024) 

/* TASK_STKMAX is the max space for the stack in P1 */
#define TASK_STKMAX	(8*1024*1024)

#define TASK_WSMAX  (TASK_TXTMAX+TASK_MMAPMAX)

/* TASK_MAXUPRC is the maximum number of user processes on the system 
 * Think of this like balsetcnt on VMS. 
 *  -- this should also set/be set by the linux max task variable 
 */
#define TASK_MAXUPRC   (64) 

/* 
 * This decides where the kernel will search for a free chunk of vm
 * space during mmap's.
 */

#define TASK_UNMAPPED_BASE   TASK_TXTMAX

/* calculations based on the above for the SPT */
/*  NPTE_TASK = the number of HWPTE's needed to map a process */
#define N_HWPTE_TASK_P0	  ((TASK_WSMAX)>>PAGELET_SHIFT)
#define N_HWPTE_TASK_P1	  ((TASK_STKMAX)>>PAGELET_SHIFT)
/* There are 4 4096 byte pages in the pmd. = 4x1024 hwptes. */
#define N_HWPTE_TASK_PMD     ((4*1024)) 
#define N_HWPTE_TASK	  (N_HWPTE_TASK_P0+N_HWPTE_TASK_P1+N_HWPTE_TASK_PMD)

/* The alignment we want - at present double page for pte_alloc/offset to work ok */
#define PTE_TASK_MASK		(~(8191))
#define PTE_TASK_ALIGN(x)	(((x)+8191)&PTE_TASK_MASK) 

/* size in bytes of an aligned task pte region */
#define PTE_TASK_SLOTSIZE  PTE_TASK_ALIGN(N_HWPTE_TASK<<2)

/* The number of pagelets, or SPTEs needed to hold this number of HWPTEs */
#define SPTE_MAX_TASKPTE  ((N_HWPTE_TASK>>(PAGELET_SHIFT-2))+1) 
 
/* The offsets into page table area from the start of this slot, in bytes */
#define P0PTE_OFFSET	  (N_HWPTE_TASK_PMD<<2)
/* this is the end of the slot, as p1 counts backwards */
#define P1PTE_OFFSET	  ((N_HWPTE_TASK_P0+N_HWPTE_TASK_P1+N_HWPTE_TASK_PMD)<<2)
#define P0PMD_OFFSET	  (0)
#define P1PMD_OFFSET	  (PAGE_SIZE*2)

/*
 * User space process size: 2GB (default).
 * This is a bit bogus - a linux thing. 
 */
#define TASK_SIZE       (PAGE_OFFSET)

#endif /* __VAX_MM_TASK_H */
