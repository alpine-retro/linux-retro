/*
 * Boot-time CPU identification - requires virtual memory to be
 * turned off (MAPEN=0).
 *
 * $Id$
 */

#include <asm/mtpr.h>		/* Processor register definitions */
#include <asm/mv.h>		/* machine vector definitions */
#include <linux/mm.h>		/* for PAGE_OFFSET and KERNEL_START_PHYS */
#include <asm/system.h>		/* for HALT */

/*
 * Given a virtual address in the final kernel image (i.e. an S0
 * address like 0x80123456, convert it to the corresponding address
 * in the loaded kernel before we relocate (which depends on the
 * exact load address)
 */
void *
s0vmaddr_to_load_addr(void *vaddr)
{
	extern char _stext;
	return (char *)vaddr - PAGE_OFFSET - KERNEL_START_PHYS + (unsigned int) &_stext;
}

struct vax_mv *
idcpu (void)
{
	unsigned long sid;
	unsigned long sidex;
	struct cpu_match *match;
	unsigned int i;
	unsigned int num_matches;
	struct vax_mv *retmv;

	extern struct cpu_match __init_cpumatch_start, __init_cpumatch_end;

	sid = __mfpr (PR_SID);

	num_matches = &__init_cpumatch_end - &__init_cpumatch_start;

	for (i = 0; i < num_matches; i++) {

		match = &__init_cpumatch_start + i;

		if ((sid & match->sid_mask) == match->sid_match) {
			/*
			 * No sidex known? Accept the vector.
			 * FIXME: Maybe sort the metch structs to have
			 * those with "long" masks first, then the loose
			 * entries with weaker/shorter masks
			 */
			if (!match->sidex_addr)
				return s0vmaddr_to_load_addr(match->mv);

			/*
			 * If a SIDEX match was supplied, too, check it!
			 */
			sidex = * ((unsigned long *) match->sidex_addr);
			if ((sidex & match->sidex_mask) == match->sidex_match) {
				retmv = s0vmaddr_to_load_addr(match->mv);
				retmv->sidex = sidex;
				return retmv;
			}
		}
	}

	/*
	 * No matching vector found, so you're on your own to get a SID
	 * and SIDEX value and add it to one of the existing vectors (if
	 * that works for you) or create an own vector for your machine.
	 */
	HALT;

	/* Not reached */
	return NULL;
}

