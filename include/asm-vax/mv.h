#ifndef __VAX_MV_H_
#define __VAX_MV_H_

/* Define format of machine vector.  This structure abstracts out
   the CPU-specific operations.  All vectors are CALLS linkage
   unless otherwise specified.

   Should we have mandatory and optional fields?

   Fields marked as mandatory must be implemented (cannot be
   NULL).  The kernel will not check if mandatory fields are NULL
   before dispatching through them.

   Optional fields can be NULL.  A NULL optional field will either
   be a no-op, or will lead to sensible default behaviour. */

#ifndef __ASSEMBLY__
struct vax_mv {
	void (*pre_vm_init)(void);    /* Called after kernel relocation */
	void (*post_vm_init)(void);   /* Called at start of setup_arch() */

	void (*pre_vm_putchar)(int);
	int (*pre_vm_getchar)(void);

	void (*post_vm_putchar)(int);
	int (*post_vm_getchar)(void);

	void (*console_init)(void);   /* If implemented, this is called from 
				         drivers/char/tty_io.c, console_init() */
                                         
	void (*reboot)(void);         /* If implemented, these are called from */
	void (*halt)(void);           /* machine_restart/_halt */
        
        void (*mcheck)(void *);       /* machine check handler */

	void (*init_devices)(void);   /* Optional */

	const char * (*cpu_type_str)(void);
        /* clock routines */
        void (*clock_init)(void);     /* called by time_init() to set up RTC */
        unsigned int *clock_base;     /* address of clock page for vsbus RTC */
};

#endif /* !__ASSEMBLY__ */


/* Offsets suitable for use in assembly code.  These must be maintained
   by hand (until someone finds a neat way of calculating them
   automagically) */
#define MV_PRE_VM_INIT		0
#define MV_POST_VM_INIT		4
#define MV_PRE_VM_PUTCHAR	8
#define MV_PRE_VM_GETCHAR	12
#define MV_POST_VM_PUTCHAR	16
#define MV_POST_VM_GETCHAR	20
#define MV_CONSOLE_INIT		24
#define MV_REBOOT		28
#define MV_HALT         	32
#define MV_MCHECK		36
#define MV_INIT_DEVICES		40
#define MV_CPU_TYPE_STR         44


#ifndef __ASSEMBLY__

extern struct vax_mv *mv;

/* These functions are implemented in arch/vax/kernel/cpu_generic.c.
   They apply to lots of CPUs. */

void mtpr_putchar(int c);
int mtpr_getchar(void);

void ka46_48_49_prom_putchar(int c);
int ka46_48_49_prom_getchar(void);

void ka4x_prom_putchar(int c);
int ka4x_prom_getchar(void);

void dz11_putchar(int c);
int dz11_getchar(void);
void init_dz11_console(unsigned long dz11_phys_addr, unsigned int line);

/* FIXME: These should be removed eventually */
static inline int is_ka43(void) {
	extern struct vax_mv mv_ka43;
	return (mv==&mv_ka43);
}

static inline int is_ka46(void) {
	extern struct vax_mv mv_ka46;
	return (mv==&mv_ka46);
}

static inline int is_ka55(void) {
	extern struct vax_mv mv_ka55;
	return (mv==&mv_ka55);
}

#endif /* !__ASSEMBLY__ */

#endif /* __VAX_MV_H_ */
