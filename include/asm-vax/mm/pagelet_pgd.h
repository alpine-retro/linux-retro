#ifndef _VAX_MM_PAGELET_PGD_H
#define _VAX_MM_PAGELET_PGD_H
/* 
 * pagelet_pgd.h 
 *  
 * Defines the page directory in our fake 2 level paging scheme 
 * Copyright atp Jan 2001.
 */


/* PGDIR_SHIFT determines what a third-level page table entry can map */
/* In the case of the VAX we pretend we have a pgd within which each 
 *  descriptor can map  (0x40000000 bytes).  */

#define PGDIR_SHIFT	30   /* 0x1e */
#define PGDIR_SIZE	(1UL << PGDIR_SHIFT)
#define PGDIR_MASK	(~(PGDIR_SIZE-1))

/* There are 4 ptrs in each pgd.  p0, p1, s0 (and the unreachable s1) */
#define PTRS_PER_PGD	4
/* There are 2 user ptrs in each pgd. p0 and p1 */
#define USER_PTRS_PER_PGD	(2)
/*
 * pgd entries used up by user/kernel:
 */
#define USER_PGD_PTRS (PAGE_OFFSET >> PGDIR_SHIFT)  /* == 2 */
#define KERNEL_PGD_PTRS (PTRS_PER_PGD-USER_PGD_PTRS) /* == 2 */
#define __USER_PGD_PTRS ((__PAGE_OFFSET >> PGDIR_SHIFT) & 0xf)
#define __KERNEL_PGD_PTRS (PTRS_PER_PGD-__USER_PGD_PTRS)
/* p0 region is first */
#define FIRST_USER_PGD_NR  0



#define pgd_ERROR(e) \
	printk("%s:%d: bad pgd - pmd is %p.\n", __FILE__, __LINE__, (e).pmd)


/* This is the kernel pgd */
extern pgd_t swapper_pg_dir[ (PTRS_PER_PGD) ];

/*
 * The "pgd_xxx()" functions here are trivial for a folded two-level
 * setup: the pgd is never bad, and a pmd always exists (as it's folded
 * into the pgd entry)
 *  All the actual stuff is done by the pmd_xxx functions
 */
static inline int pgd_none(pgd_t pgd)		{ return !pgd.pmd; }
static inline int pgd_bad(pgd_t pgd)		{ return !pgd.br; }
static inline int pgd_present(pgd_t pgd)	{ return (pgd.pmd != 0); }

extern void pgd_clear(pgd_t * pgdp);

/* to set the page-dir (p0br/p0lr) (p1br/p1lr) see arch/vax/mm/pgtable.c */
extern void set_page_dir(struct task_struct *task, pgd_t *pgdir);
#define SET_PAGE_DIR( tsk, pgdir) \
	set_page_dir( (tsk), (pgdir))



/* hmm, our pgd_t is 8 bytes long. FIXME: check pgd_index gives the right answer */
/* to find an entry in a page-table-directory */
#define pgd_offset(mm, address) ((mm)->pgd + pgd_index(address))

/*
 * the pgd page can be thought of an array like this: pgd_t[PTRS_PER_PGD]
 *
 * this macro returns the index of the entry in the pgd page which would
 * control the given virtual address
 */
#define pgd_index(address)     (((address) >> PGDIR_SHIFT) & (PTRS_PER_PGD-1))

/*
 * a shortcut which implies the use of the kernel's pgd, instead
 * of a process's
 */
#define pgd_offset_k(address) pgd_offset(&init_mm, (address))

#endif
