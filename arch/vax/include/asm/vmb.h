#ifndef _VAX_VMB_H
#define _VAX_VMB_H
/*  
 * copyright atp 1998 
 * VMB interaction defines
 * Argument lists passed from VMB to bootstrap et alia. 
 * ref: VMS internals and data structures Table 30.23
 * 
 * Written: atp 11/11/98
 */

#include <asm/types.h>
#include <asm/descriptor.h>

struct uvax_vmb_arglist {
   u_int	nargs; 			/* number of integers (longwords) in arglist */
   struct dsc_descriptor filecache; 	/* FILEREAD cache descriptor */
   u_int 	lo_pfn;			/* lowest PFN */
   u_int 	hi_pfn;			/* highest PFN exclusive */
   struct dsc_descriptor pfnmap;	/* PFN bitmap descriptor */
   struct dsc_descriptor ucode;		/* loaded ucode descriptor */
   u_char 	systemid[6];		/* SCS system id */
   u_char pad[2];
   u_int  flags;			/* flags LOAD_SCS, V_TAPE etc. */
   u_int  ci_hipfn;			/* highest pfn used by CI */
   u64	  nodename;			/* booting nodename */
   u64	  hostaddr;			/* host address */
   u64 	  hostname;			/* hostname */
   u64	  tod;				/* time of day in MOP format */
   u_int  xparam;			/* extra MOP parameters */
   u_int  bvp_pgtbl;			/* address of port pagetable */
};

#endif /* _VAX_VMB_H */
