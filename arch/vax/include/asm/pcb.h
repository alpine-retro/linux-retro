#ifndef _VAX_PCB_H
#define _VAX_PCB_H

#include <asm/psl.h>

/*
 * Process Control Block structure
 *
 * Reference: VAX Architecture Reference Manual, pg 260
 * Copyright atp 1998. For Linux/Vax.
 */

struct vax_pcb {
	unsigned long int ksp;
	unsigned long int esp;	/* null? */
	unsigned long int ssp;	/* null? */
	unsigned long int usp;
	unsigned long int r0;
	unsigned long int r1;
	unsigned long int r2;
	unsigned long int r3;
	unsigned long int r4;
	unsigned long int r5;
	unsigned long int r6;
	unsigned long int r7;
	unsigned long int r8;
	unsigned long int r9;
	unsigned long int r10;
	unsigned long int r11;
	unsigned long int ap;
	unsigned long int fp;
	unsigned long int pc;
	struct psl_fields psl;
	unsigned long int p0br;
	/*
	 * The length registers hold the number of HWPTES, i.e. 8 *
	 * shat you would expect from the values in the PGD, since
	 * a HW page is 512 bytes (while we present assembled 4K pages
	 * to Linux' MM layer).
	 */
	unsigned long int p0lr:22;
	unsigned long int mbz1:2;	/* reserved, MBZ */
	unsigned long int astlvl:3;
	unsigned long int mbz2:5;	/* reserved, MBZ */
	unsigned long int p1br;
	unsigned long int p1lr;
	unsigned long int mbz3:7;	/* reserved, MBZ */
	unsigned long int pme:1;
};

/* Process control block initialiser used in INIT_THREAD */

#define INIT_PCB { 0 } /* fill complete structure with zeroes */

#endif /* _VAX_PCB_H */
