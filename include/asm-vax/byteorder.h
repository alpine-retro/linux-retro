#ifndef _VAX_BYTEORDER_H
#define _VAX_BYTEORDER_H

/* FIXME: arch byte swapping in assembly 
 */ 
#include <asm/types.h>
#define VAX_USE_ARCH_SWAB32 1

#ifdef __GNUC__
/* 
 * ragge has a 1 insn shorter sequence which will probably replace this one 
 * later, depending on the relative instruction costs. 
 */
#if VAX_USE_ARCH_SWAB32
static __inline__ __const__ __u32 ___arch__swab32(__u32 x)
{
  __u32 t1;                     /* assume input is aabbccdd in x*/
   
       __asm__ volatile ("rotl $8, %1, %%r1\n\t"         /* r1 = bbccddaa */ 
               "bicl3 $0xff00ff00, %%r1, %0\n\t" /* %0 = 00cc00aa */ 
               "rotl $-8, %1, %%r1\n\t"        /* r1 = ddaabbcc */
               "bicl2 $0xff00ff, %%r1\n\t"     /* r1 = dd00bb00 */
               "bisl2 %%r1, %0\n\t"            /* %0 = ddccbbaa */ 
               : "=&g" (t1) : "r" (x) : "r1" ); 
     return t1;
}
#endif
/* 
 * according to the resident expert, this is as fast as assembly 
 */
static __inline__ __const__ __u16 ___arch__swab16(__u16 x)
{
   register __u16 __x = (x);
   return (__u16)(__x << 8 | __x >> 8);               
}
#if VAX_USE_ARCH_SWAB32
#define __arch__swab32(x) ___arch__swab32(x)
#endif
#define __arch__swab16(x) ___arch__swab16(x)

#if !defined(__STRICT_ANSI__) || defined(__KERNEL__)
#  define __BYTEORDER_HAS_U64__
#  define __SWAB_64_THRU_32__
#endif

#endif /* __GNUC__ */


#include <linux/byteorder/little_endian.h>

#endif /* _VAX_BYTEORDER_H */
