#ifndef _VAX_A_OUT_H_
#define _VAX_A_OUT_H_

/* from the i386 port */   
#define STACK_TOP TASK_SIZE /* 0x7fffffff */		/*was TASK_SIZE and is TASK_SIZE once again .. - D.A. June 2001.. otherwise argc stuff breaks */

/* this is needed to override a conflicting definition in ../linux/a.out.h */
#define page_size     PAGE_SIZE
/* it should be :
#define SEGMENT_SIZE  PAGE_SIZE
*/
struct exec
{
  unsigned long a_info;		/* Use macros N_MAGIC, etc for access */
  unsigned a_text;		/* length of text, in bytes */
  unsigned a_data;		/* length of data, in bytes */
  unsigned a_bss;		/* length of uninitialized data area for file, in bytes */
  unsigned a_syms;		/* length of symbol table data in file, in bytes */
  unsigned a_entry;		/* start address */
  unsigned a_trsize;		/* length of relocation info for text, in bytes */
  unsigned a_drsize;		/* length of relocation info for data, in bytes */
};


#define N_TRSIZE(a)	((a).a_trsize)
#define N_DRSIZE(a)	((a).a_drsize)
#define N_SYMSIZE(a)	((a).a_syms)


#endif /* _VAX_A_OUT_H_ */
