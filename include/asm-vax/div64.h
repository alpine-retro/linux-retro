#ifndef __VAX_DIV64
#define __VAX_DIV64

/* atp jan 2001. Take from asm-s390. 
 * FIXME: replace by quadword divide */

#define do_div(n,base) ({ \
int __res; \
__res = ((unsigned long) n) % (unsigned) base; \
n = ((unsigned long) n) / (unsigned) base; \
__res; })

#endif  /* __ASM_VAX_DIV64_H */
