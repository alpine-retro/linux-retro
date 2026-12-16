#ifndef _VAX_MV_H
#define _VAX_MV_H

/*
 * Define format of machine vector. This structure abstracts out
 * the CPU-specific operations.  All vectors are CALLS linkage
 * unless otherwise specified.
 *
 * Fields marked as mandatory must be implemented (cannot be
 * NULL).  The kernel will not check if mandatory fields are NULL
 * before dispatching through them.
 *
 *  Optional fields can be NULL. A NULL optional field will either
 *  be a no-op, or will lead to sensible default behaviour.
 *
 * If you add or remove elements, please don't forget to modify
 * ./arch/vax/kernel/asm-offsets.c!
 */

#ifndef __ASSEMBLY__
struct vax_mv {
	void (*pre_vm_init)(void);	/* Called after kernel relocation */
	void (*post_vm_init)(void);	/* Called at start of setup_arch() */

	void (*pre_vm_putchar)(int);
	int (*pre_vm_getchar)(void);

	void (*post_vm_putchar)(int);
	int (*post_vm_getchar)(void);

	void (*console_init)(void);	/* If implemented, this is called from
					   drivers/char/tty_io.c, console_init() */

	void (*reboot)(void);		/* If implemented, these are called from */
	void (*halt)(void);		/* machine_restart/_halt */

        void (*mcheck)(void *);		/* Machine check handler */

	void (*init_devices)(void);	/* Optional */

	const char * (*cpu_type_str)(void);

        void (*clock_init)(void);	/* Called by time_init() to set up RTC */
        unsigned int *clock_base;	/* Address of clock page for vsbus RTC */

	unsigned int sidex;		/* If not available, it's set to 0 */

	/* Flags for very CPU-specific features */
	unsigned long nicr_required:1;	/* A value needs to be written to
					   PR_NICR to get overrun (aka timer)
					   interrupts */
	unsigned long keep_early_console:1; /* Don't disable early console as
					       requested, because there's not
					       yet a real console driver */
	unsigned long has_console_uart:1;   /* The CPU has the RXCS/RXDB/TXCS/
					       TXDB console serial line; the
					       4xx machines have a DZ instead */
};
#endif /* !__ASSEMBLY__ */

#ifndef __ASSEMBLY__
extern struct vax_mv *mv;		/* Points to the applicable MV */

extern struct vax_mv mv_ka41;		/* All others may be available, or not */
extern struct vax_mv mv_ka42;
extern struct vax_mv mv_ka43;
extern struct vax_mv mv_ka46;
extern struct vax_mv mv_ka48;
extern struct vax_mv mv_ka49;
extern struct vax_mv mv_ka52;
extern struct vax_mv mv_ka55;
extern struct vax_mv mv_ka410;
extern struct vax_mv mv_ka630;
extern struct vax_mv mv_ka640;
extern struct vax_mv mv_ka650;
extern struct vax_mv mv_ka660;
extern struct vax_mv mv_vxt;

/*
 * This defines a match for a CPU and a macro to place
 * such a match structure into the right section at link time
 */
struct cpu_match {
	struct vax_mv *mv;
	unsigned long sid_mask;
	unsigned long sid_match;
	unsigned long sidex_addr;
	unsigned long sidex_mask;
	unsigned long sidex_match;
};

#define __CPU_MATCH	__used __section(".init.cpumatch")


/*
 * These functions are implemented in arch/vax/kernel/cpu_generic.c.
 * They apply to lots of CPUs.
 */
extern void mtpr_putchar(int c);
extern int mtpr_getchar(void);

extern void ka46_48_49_prom_putchar(int c);
extern int ka46_48_49_prom_getchar(void);

extern void ka4x_prom_putchar(int c);
extern int ka4x_prom_getchar(void);

extern void vxt2694_putchar (int c);
extern int vxt2694_getchar (void);

/* Helper functions to get serial console working. */
extern void dz11_putchar(int c);
extern int dz11_getchar(void);
extern void init_dz11_console(unsigned long dz11_phys_addr, unsigned int line);
extern void dz_serial_console_init(void);
extern void init_vxt2694_console (unsigned long phys_addr);

/*
 * FIXME: These should be removed eventually after there's no more code
 * which needs to know exact CPU type.
 */
static inline int is_ka41(void) {
#ifdef CONFIG_CPU_KA41
	return mv == &mv_ka41;
#else
	return 0;
#endif
}

static inline int is_ka42(void) {
#ifdef CONFIG_CPU_KA42
	return mv == &mv_ka42;
#else
	return 0;
#endif
}

static inline int is_ka43(void) {
#ifdef CONFIG_CPU_KA43
	return mv == &mv_ka43;
#else
	return 0;
#endif
}

static inline int is_ka46(void) {
#ifdef CONFIG_CPU_KA46
	return mv == &mv_ka46;
#else
	return 0;
#endif
}

static inline int is_ka52(void) {
#ifdef CONFIG_CPU_KA52
	return mv == &mv_ka52;
#else
	return 0;
#endif
}

static inline int is_ka55(void) {
#ifdef CONFIG_CPU_KA55
	return mv == &mv_ka55;
#else
	return 0;
#endif
}

static inline int is_ka48(void) {
#ifdef CONFIG_CPU_KA48
	return mv == &mv_ka48;
#else
	return 0;
#endif
}

static inline int is_ka49(void) {
#ifdef CONFIG_CPU_KA49
	return mv == &mv_ka49;
#else
	return 0;
#endif
}

static inline int is_ka630(void) {
#ifdef CONFIG_CPU_KA630
	return mv == &mv_ka630;
#else
	return 0;
#endif
}

static inline int is_ka650(void) {
#ifdef CONFIG_CPU_KA650
	return mv == &mv_ka650;
#else
	return 0;
#endif
}

static inline int is_ka660(void) {
#ifdef CONFIG_CPU_KA660
	return mv == &mv_ka660;
#else
	return 0;
#endif
}

static inline int is_vxt(void) {
#ifdef CONFIG_CPU_VXT
	return mv == &mv_vxt;
#else
	return 0;
#endif
}

#endif /* !__ASSEMBLY__ */

#endif /* _VAX_MV_H */
