#ifndef _VAX_PROCESSOR_H
#define _VAX_PROCESSOR_H

/* Copyright atp  1998-2001. 
 * 	     kenn 1999-2001.
 * 
 *  processor.h for vax architecture.
 * 
 *  Aug 2001. atp  fix size of task structure allocation + remove fixme comment 
 */


#include <asm/pcb.h> 	/* process control block definition */
#include <asm/page.h>
#include <asm/vaxcpu.h> /* CPU type definitions */
#include <asm/mm/task.h> /* task memory space defines */
/*
 * Default implementation of macro that returns current
 * instruction pointer ("program counter").
 */
#define current_text_addr() ({ void *pc; __asm__("movl $1f,%0\n1:":"=g" (pc)); pc; })
 

struct vaxcpu {
   unsigned int sid;
   int cpuid;
   int mm_enabled;		/* have we enabled paging yet? */
   unsigned int *pfnmap;	/* address of pfn bitmap */
   unsigned int p_memsize;	/* size in bytes of physical memory */
   unsigned int n_pfn;
   unsigned int *scb;		/* address of the scb */
   unsigned int *rpb;		/* address of the rpb */
} vax_cpu;



/* from alpha port */

typedef struct {
	unsigned long seg;
} mm_segment_t;

/* From alpha port: FIXME: this needs sorting. */
/* I doubt we need flags ?(alpha specific) or fs */
/*  atp Jan 2000 - I'm going to restrict this to 
 *  		   just the pcb at present. As we need
 *                 more per-thread data, we can add it. 
 */
struct thread_struct {
        struct vax_pcb pcb;
};

/* At present only the pcb is here. */
#define INIT_THREAD { INIT_PCB } 

/* FIXME: tune this to the VAX memory map */

/* This was what Andy had.  I don't understand this stuff yet,
 *   but I'm going to replace it with something similar to the
 *  i386 version, just to get stuff to compile.  We'll fix
 *  it later.  KPH 2000-04-25 
 *
 *  #define INIT_MMAP { &init_mm, PAGE_OFFSET,  PAGE_OFFSET+0x10000000, \
 *	PAGE_SHARED, VM_READ | VM_WRITE | VM_EXEC, NULL, &init_mm.mmap } 
*/
#define INIT_MMAP { &init_mm, PAGE_OFFSET, PAGE_OFFSET+0x10000000, NULL, \
  PAGE_SHARED, VM_READ | VM_WRITE | VM_EXEC, 1, NULL, NULL }
/*#define INIT_MMAP { &init_mm, 0, 0x10000000, NULL, \
  PAGE_SHARED, VM_READ | VM_WRITE | VM_EXEC, 1, NULL, NULL }*/

     
#include <asm/ptrace.h>

/* go with the flow here. Everyone else defines 
 * THREAD_SIZE to be 8192 or similar. FIXME: */

#define THREAD_SIZE (8192)

/*
 * Do necessary setup to start up a newly executed thread.
 */
extern void start_thread(struct pt_regs *, unsigned long, unsigned long);

/* Forward declaration, a strange C thing */
struct task_struct;

/* Free all resources held by a thread. */
static inline void release_thread(struct task_struct *p)
{
	/* nothing to do on VAX */
}


extern int kernel_thread(int (*fn)(void *), void * arg, unsigned long flags);

#define copy_segments(tsk, mm)		do { } while (0)
#define release_segments(mm)		do { } while (0)
#define forget_segments()		do { } while (0)

/*
 * Free current thread data structures etc..
 */
static inline void exit_thread(void)
{
}

/*
 * Return saved PC of a blocked thread.
 */
extern inline unsigned long thread_saved_pc(struct thread_struct *t)
{
           return ((unsigned long *)t->pcb.pc)[3];
}
 

unsigned long get_wchan(struct task_struct *p);

/* temporary - FIXME: */

extern inline unsigned long get_wchan(struct task_struct *p)
{
   	return 0xdeadbeef; /* XXX */
}

#define KSTK_EIP(tsk)	(0xdeadbeef)
#define KSTK_ESP(tsk)	(0xdeadbeef)




/* NOTE: The task struct and the stack go together!
   Later, we may do this with a small look-aside cache
   so that we'll be able to allocate contiguous 16-page
   chunks later when memory gets fragmented on small
   machines.  See arch/i386/kernel/process.c for the
   implementation of this.  */

#define alloc_task_struct() \
        ((struct task_struct *) __get_free_pages(GFP_KERNEL,1))
#define free_task_struct(p)     free_pages((unsigned long)(p),1)
#define get_task_struct(tsk)      atomic_inc(&virt_to_page(tsk)->count)

#define init_task	(init_task_union.task)
#define init_stack	(init_task_union.stack)

#define cpu_relax()      do { } while (0)  


#endif _VAX_PROCESSOR_H
