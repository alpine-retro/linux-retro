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
	unsigned int *scb;	/* address of the scb */
	unsigned int *rpb;	/* address of the rpb */
};

extern struct vaxcpu vax_cpu;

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

/*
 * This is the initializer for thread_struct (as declared above). At
 * present only the pcb is here.
 */
#define INIT_THREAD { .pcb = INIT_PCB, }

// #include <asm/ptrace.h>

struct task_struct;
struct pt_regs;

/*
 * Do necessary setup to start up a newly executed thread.
 */
extern void start_thread(struct pt_regs *, unsigned long, unsigned long);

/* Free all resources held by a thread. */
static inline void release_thread(struct task_struct *p)
{
	/* nothing to do on VAX */
}

/* Prepare to copy thread state - unlazy all lazy status */
#define prepare_to_copy(tsk)	do { } while (0)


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
 * This needs to be a #define rather than an inline, since we 
 * don't have the full definition of task_struct at this point
 * in the compilation (linux/sched.h includes this file before
 * defining task_struct)
 */
#define thread_saved_pc(tsk)	tsk->thread.pcb.pc

unsigned long get_wchan(struct task_struct *p);

/* temporary - FIXME: */

extern inline unsigned long get_wchan(struct task_struct *p)
{
   	return 0xdeadbeef; /* XXX */
}

#define KSTK_EIP(tsk)	(0xdeadbeef)
#define KSTK_ESP(tsk)	(0xdeadbeef)

#define cpu_relax()	do { } while (0)  

#endif /* _VAX_PROCESSOR_H */
