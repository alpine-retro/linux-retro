/* 
 * pagelet_pgprot.h  - page protection bits from pgtable.h 
 * 
 *  Copyright atp Jan 2001 
 */

/*
 * VAX processor Protection bits. (From Table 4.3)
 *   - we are in same boat as i386 as regards PROT_EXEC
 *   - for some reason the page protection bits are all in the MSB
 */

#define _PAGE_VALID	(1<<31)		/* bit 31 == mapping valid */
#define _PAGE_MODIFY    (1<<26)		/* hardware modify bit. */

/* hardware page protection bits 27:30 */
#define _PAGE_KW	(0x02<<27)		/* 0010 */
#define _PAGE_KR	(0x03<<27)		/* 0011 */
#define _PAGE_UW	(0x04<<27)		/* 0100 */
/* leaving out exec and super mode page protection modes */
#define _PAGE_URKW	(0x0e<<27)		/* 1110 */
#define _PAGE_UR	(0x0f<<27)		/* 1111 */

#define _PAGE_SR	(0x0b<<27)		/* 1011 */

/* this is a bit of a swizz */
/* as   _PAGE_KW | _PAGE_RO -> PAGE_SR  (and implied KR) 
 * and  _PAGE_UW | _PAGE_RO -> PAGE_UR 
 * Since we dont use super or exec modes, this works
 * 
 * -- However, since kenn wants to run VMS binaries, we may need
 *    to rethink this. 
 */

#define _PAGE_RO	_PAGE_SR

/* Linux Specific  - modify is h/w maintained. accessed is in the "owner" bit 
 * region */

#define _PAGE_ACCESSED	(1<<23)
#define _PAGE_DIRTY	_PAGE_MODIFY

/* taking the lead from axp (include/asm-alpha/pgtable.h) */
/* UW implies KW. Likewise UR implies KR. unfortunately mixing r/w is 
 * not as simple as oring some bits together */

/* As I read the H/W ref manual (p208) uw implies kw. uw imples ur.
 * ur implies kr 
 *  1) "Each modes access can be read/write, read only, or none" 
 *  2) "if any level has read access, then all more privileged level has too".
 *  3) "if any level has write access, then all more privileged level has too".
 */


#define _PFN_MASK 	0x001FFFFF
#define _PAGE_TABLE	(_PAGE_VALID |  _PAGE_DIRTY | _PAGE_ACCESSED | _PAGE_UW )
#define _KERNPG_TABLE   (_PAGE_VALID | _PAGE_DIRTY | _PAGE_ACCESSED | _PAGE_KW )

#define _PAGE_CHG_MASK	(_PFN_MASK | _PAGE_ACCESSED | _PAGE_DIRTY)

/* software bits carried in a swap entry */
#define _PAGE_SWP_EXCLUSIVE	(1 << 25)

#define PAGE_PROT_MASK	0x78000000

#define PAGE_NONE	__pgprot(_PAGE_VALID | _PAGE_ACCESSED)
#define PAGE_SHARED	__pgprot(_PAGE_VALID | _PAGE_ACCESSED | _PAGE_UW )
#define PAGE_COPY	__pgprot(_PAGE_VALID | _PAGE_ACCESSED | _PAGE_UR )

/* These are here in case we need to swap from _PAGE_RO to doing it properly */
#define PAGE_READONLY	__pgprot(_PAGE_VALID | _PAGE_ACCESSED | _PAGE_UR )
#define PAGE_KERNEL	__pgprot(_PAGE_VALID | _PAGE_KW | _PAGE_DIRTY | _PAGE_ACCESSED)
#define PAGE_KRO	__pgprot(_PAGE_VALID | _PAGE_KR | _PAGE_DIRTY | _PAGE_ACCESSED)

/*
 * The VAX, like the i386 can't do page protection for execute, and considers that the same are read.
 * Also, write permissions imply read permissions. This is the closest we can get..
 *  FIXME: we can do better than this 
 */
#define __P000	PAGE_NONE
#define __P001	PAGE_READONLY
#define __P010	PAGE_COPY
#define __P011	PAGE_COPY
#define __P100	PAGE_READONLY
#define __P101	PAGE_READONLY
#define __P110	PAGE_COPY
#define __P111	PAGE_COPY

#define __S000	PAGE_NONE
#define __S001	PAGE_READONLY
#define __S010	PAGE_SHARED
#define __S011	PAGE_SHARED
#define __S100	PAGE_READONLY
#define __S101	PAGE_READONLY
#define __S110	PAGE_SHARED
#define __S111	PAGE_SHARED
