#ifndef _PSL_H_
#define _PSL_H_

/* Define format of PSW (processor status word) and PSL
   (processor status longword).  The PSW is the lower 
   16 bits of the PSL and is the only bit that can be modified
   by non-kernel-mode code */

struct psw_fields {
   unsigned c:1;    /* carry */
   unsigned v:1;    /* overflow */
   unsigned z:1;    /* zero */
   unsigned n:1;    /* negative */
   unsigned t:1;    /* trace enable */
   unsigned iv:1;   /* integer overflow trap enable */
   unsigned fu:1;   /* floating underflow trap enable */
   unsigned dv:1;   /* decimal overflow trap enable */

   unsigned mbz:8; /* must be zero */
};

struct psl_fields {
   unsigned c:1;          /* carry */
   unsigned v:1;          /* overflow */
   unsigned z:1;          /* zero */
   unsigned n:1;          /* negative */
   unsigned t:1;          /* trace enable */
   unsigned iv:1;         /* integer overflow trap enable */
   unsigned fu:1;         /* floating underflow trap enable */
   unsigned dv:1;         /* decimal overflow trap enable */

   unsigned mbz1:8;       /* must be zero */

   unsigned ipl:5;        /* current IPL */

   unsigned mbz2:1;       /* must be zero */

   unsigned prevmode:2;   /* previous access mode */   

   unsigned accmode:2;    /* current access mode */   

   unsigned is:1;         /* interrupt stack active */
   unsigned fpd:1;        /* first part done */

   unsigned mbz3:2;       /* must be zero */

   unsigned tp:1;         /* trace pending */
   unsigned cm:1;         /* compatibility mode */
};

#define PSL_MBZ_MASK    0x3020ff00        /* these bits reserved */

/* Values for accmode and prevmode fields above */
#define PSL_MODE_USER   3
#define PSL_MODE_SUPER  2
#define PSL_MODE_EXEC   1
#define PSL_MODE_KERNEL 0

#define RAW_PSL(psl_struct) (*(unsigned int *)&(psl_struct))


#define __psl ({ \
   struct psl_fields p; \
   __asm__ volatile ("movpsl %0" : "=g" (p) : ); \
   p; \
})


#endif /* _PSL_H_ */
