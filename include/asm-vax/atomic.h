#ifndef _ARCH_VAX_ATOMIC
#define _ARCH_VAX_ATOMIC

#include <linux/config.h>

/*
 * Atomic operations that C can't guarantee us.  Useful for
 * resource counting etc..
 */

/*
 * Worry about SMP VAXes later. Much later...
 * 		Still, should try and use interlocked instructions here.
 *		When we do, we'll have to make atomic_t a short int, since
 *		ADAWI only works on WORDs and that's the only interlocked
 *		arithmetic primitive we have
 */


typedef struct { volatile int counter; } atomic_t;

#define ATOMIC_INIT(i)	( (atomic_t) {i} )

/**
 * atomic_read - read atomic variable
 * @v: pointer of type atomic_t
 * 
 * Atomically reads the value of @v.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */ 
#define atomic_read(v)		((v)->counter)

/**
 * atomic_set - set atomic variable
 * @v: pointer of type atomic_t
 * @i: required value
 * 
 * Atomically sets the value of @v to @i.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */ 
#define atomic_set(v, i)	(((v)->counter) = i)

/**
 * atomic_add - add integer to atomic variable
 * @i: integer value to add
 * @v: pointer of type atomic_t
 * 
 * Atomically adds @i to @v.  Note that the guaranteed useful range
 * of an atomic_t is only 24 bits -- Not sure thats true on the vax.
 */
static __inline__ void atomic_add(int i, atomic_t *v)
{
	__asm__ __volatile__(
			     "addl2 %1,%0" 
			     : "=m" (v->counter)
			     : "g" (i), "m" (v->counter));
}

/**
 * atomic_sub - subtract the atomic variable
 * @i: integer value to subtract
 * @v: pointer of type atomic_t
 * 
 * Atomically subtracts @i from @v.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits. Not sure thats 
 * true for VAX.
 */
static __inline__ void atomic_sub(int i, atomic_t *v)
{
	__asm__ __volatile__(
			     "subl2 %1,%0" 
    		             :"=m" (v->counter)
		             :"g" (i), "m" (v->counter));
}

/**
 * atomic_sub_and_test - subtract value from variable and test result
 * @i: integer value to subtract
 * @v: pointer of type atomic_t
 * 
 * Atomically subtracts @i from @v and returns
 * true if the result is zero, or false for all
 * other cases.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */
#define atomic_sub_and_test(i,v) (atomic_sub_return((i), (v)) == 0)

/**
 * atomic_inc - increment atomic variable
 * @v: pointer of type atomic_t
 * 
 * Atomically increments @v by 1.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits. (i386) Not sure
 * thats true on a VAX.
 */ 
static __inline__ void atomic_inc(atomic_t *v)
{
	__asm__ __volatile__(
			     "incl %0" 
			     : "=m" (v->counter)
			     : "m" (v->counter));
}

/**
 * atomic_dec - decrement atomic variable
 * @v: pointer of type atomic_t
 * 
 * Atomically decrements @v by 1.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */ 

static __inline__ void atomic_dec(volatile atomic_t *v)
{
	__asm__ __volatile__(
			     "decl %0" 
			     : "=m" (v->counter) 
			     : "m" (v->counter));
}

/**
 * atomic_dec_and_test - decrement and test
 * @v: pointer of type atomic_t
 * 
 * Atomically decrements @v by 1 and
 * returns true if the result is 0, or false for all other
 * cases.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */ 
static __inline__ int atomic_dec_and_test(volatile atomic_t *v)
{
	unsigned long c;
   
	__asm__ __volatile__(
			     "decl %0; movl %0, %1" 
			     : "=m" (v->counter), "=g" (c) 
			     : "m" (v->counter): "memory");
	return (c == 0);
}


/**
 * atomic_inc_and_test - increment and test 
 * @v: pointer of type atomic_t
 * 
 * Atomically increments @v by 1
 * and returns true if the result is zero, or false for all
 * other cases.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */ 
static __inline__ int atomic_inc_and_test(atomic_t *v)
{
	unsigned long c;

	__asm__ __volatile__(
		"incl %0; movl %0, %1"
		:"=m" (v->counter), "=g" (c)
		:"m" (v->counter) : "memory");
	return (c == 0);
}

/**
 * atomic_add_negative - add and test if negative
 * @v: pointer of type atomic_t
 * @i: integer value to add
 * 
 * Atomically adds @i to @v and returns true
 * if the result is negative, or false when
 * result is greater than or equal to zero.  Note that the guaranteed
 * useful range of an atomic_t is only 24 bits.
 */ 
static __inline__ int atomic_add_negative(int i, atomic_t *v)
{
	int retval = 0;
	__asm__ __volatile__(
		"	addl2 %2,%1 \n" 
		"	bgeq 1f     \n"  /* >= 0, return FALSE */
		"	incl %0     \n"  /*  < 0, return TRUE */
		"1:		    \n"
		: "+g" (retval), "+m" (v->counter)
		: "g" (i), "m" (v->counter) : "memory" );

	return retval;
}
/* These are x86-specific, used by some header files 
 * But we may find a use for them too.
 */
#define atomic_clear_mask(mask, v) \
	__asm__ __volatile__("bicl2 %1,%0" : : "m" (*v), "ir" (mask))

#define atomic_set_mask(mask, v) \
	__asm__ __volatile__("bisl2 %1,%0" : : "m" (*v), "ir" (mask));

#define smp_mb__before_atomic_dec()	smp_mb()
#define smp_mb__after_atomic_dec()	smp_mb()
#define smp_mb__before_atomic_inc()	smp_mb()
#define smp_mb__after_atomic_inc()	smp_mb()


/* 
 * These functions are used in semaphore.h
 */
static __inline__ long atomic_add_return(int i, atomic_t * v)
{
           long temp, result;
           __asm__ __volatile__(
	         "1:     movl %1, %0\n"
	         "       addl2 %3,%0\n"
	         "       movl %0,%2\n"
	         "       movl %0,%1\n"
		 :"=&r" (temp), "=m" (v->counter), "=&r" (result)
	         :"Ir" (i), "m" (v->counter));
           return result;
}

static __inline__ long atomic_sub_return(int i, atomic_t * v)
{
           long temp, result;
           __asm__ __volatile__(
       	        "1:     movl %1, %0\n"
       	        "       subl2 %3,%0\n"
	        "       movl %0,%2\n"
	        "       movl %0,%1\n"
       		:"=&r" (temp), "=m" (v->counter), "=&r" (result)
	       	:"Ir" (i), "m" (v->counter));
           return result;
}

#define atomic_dec_return(v) atomic_sub_return(1,(v))
#define atomic_inc_return(v) atomic_add_return(1,(v))

#endif /* _ARCH_VAX_ATOMIC*/
