#ifndef _VAX_BITOPS_H
#define _VAX_BITOPS_H

/*
 * Copyright 1992, Linus Torvalds.
 */

#include <linux/config.h>
#include <linux/compiler.h>

/*
 * These have to be done with inline assembly: that way the bit-setting
 * is guaranteed to be atomic. All bit operations return 0 if the bit
 * was cleared before the operation and != 0 if it was not.
 *
 * bit 0 is the LSB of addr; bit 32 is the LSB of (addr+1).
 * 
 * VAX port atp Jan 1999
 * Updates for 2.4.3+ atp Mar 2002
 */

#define ADDR (*(volatile long *) addr)


/* I'd like to use interlocked variable length bitfield instructions
 * here, but they only seem to exist in branch and {set/clear} flavours 
 * There appears to be no complement bit equivalent. 
 * We are ignoring SMP for the moment anyway 
 *  atp Jan 99.
 * 
 * we use bbss rather than bisl2 for the variable bit field 
 * if the bit is in a register, and nr>31 then we get a reserveed 
 * operand fault. Add an "i" to the instructions for interlocked 
 * operation (note: check subsetting rules?) 
 * 
 * Mar 2002 atp. Further reading of asm-i386/bitops.h reveals that the 
 *               bit number is constrained by "Ir" to be an integer in the
 *               range 0-31. So we could use bisl2 after all.
 */

/**
 * set_bit - Atomically set a bit in memory
 * @nr: the bit to set
 * @addr: the address to start counting from
 *
 * This function is atomic and may not be reordered.  See __set_bit()
 * if you do not require the atomic guarantees.
 * Note that @nr may be almost arbitrarily large; this function is not
 * restricted to acting on a single-word quantity.
 */
static __inline__ void set_bit(int nr, volatile void * addr)
{
	__asm__ __volatile__(
		"bbss %1, %0, 1f\n"		
		"1:\n" 
		:"=m" (ADDR)
		:"ir" (nr));
}
/**
 * __set_bit - Set a bit in memory
 * @nr: the bit to set
 * @addr: the address to start counting from
 *
 * Unlike set_bit(), this function is non-atomic and may be reordered.
 * If it's called on the same region of memory simultaneously, the effect
 * may be that only one operation succeeds.
 */
static __inline__ void __set_bit(int nr, volatile void * addr)
{
	__asm__(
		"bbss %1,%0, 2f\n"
		"2:\n"
		:"=m" (ADDR)
		:"ir" (nr));
}

/**
 * clear_bit - Clears a bit in memory
 * @nr: Bit to clear
 * @addr: Address to start counting from
 *
 * clear_bit() is atomic and may not be reordered.  However, it does
 * not contain a memory barrier, so if it is used for locking purposes,
 * you should call smp_mb__before_clear_bit() and/or smp_mb__after_clear_bit()
 * in order to ensure changes are visible on other processors.
 */
static __inline__ void clear_bit(int nr, volatile void * addr)
{
	__asm__ __volatile__(
		"bbcc %1,%0, 1f\n"
		"1:\n"	     
		:"=m" (ADDR)
		:"ir" (nr));
}

/**
 * __clear_bit - Set a bit in memory
 * @nr: the bit to clear
 * @addr: the address to start counting from
 *
 * Unlike clear_bit(), this function is non-atomic and may be reordered.
 * If it's called on the same region of memory simultaneously, the effect
 * may be that only one operation succeeds.
 */
static __inline__ void __clear_bit(int nr, volatile void * addr)
{
	__asm__(
		"bbcc %1,%0, 2f\n"
		"2:\n"
		:"=m" (ADDR)
		:"ir" (nr));
}

#define smp_mb__before_clear_bit()	smp_mb()
#define smp_mb__after_clear_bit()	smp_mb()

/**
 * __change_bit - Toggle a bit in memory
 * @nr: the bit to set
 * @addr: the address to start counting from
 *
 * Unlike change_bit(), this function is non-atomic and may be reordered.
 * If it's called on the same region of memory simultaneously, the effect
 * may be that only one operation succeeds.
 */
static __inline__ void __change_bit(int nr, volatile void * addr)
{
	__asm__ __volatile__(
		"bbcs %1,%0,3f\n"
		"bbsc %1,%0,3f\n"
		"3:"
		:"=m" (ADDR)
		:"ir" (nr));
}

/**
 * change_bit - Toggle a bit in memory
 * @nr: Bit to clear
 * @addr: Address to start counting from
 *
 * change_bit() is atomic and may not be reordered.
 * Note that @nr may be almost arbitrarily large; this function is not
 * restricted to acting on a single-word quantity.
 */
static __inline__ void change_bit(int nr, volatile void * addr)
{
	__asm__ __volatile__(
		"bbcs %1,%0,3f\n"
		"bbsc %1,%0,3f\n"
		"3:"
		:"=m" (ADDR)
		:"ir" (nr));
}

/**
 * test_and_set_bit - Set a bit and return its old value
 * @nr: Bit to set
 * @addr: Address to count from
 *
 * This operation is atomic and cannot be reordered.  
 * It also implies a memory barrier.
 */
static __inline__ int test_and_set_bit(int nr, volatile void * addr)
{
	int oldbit;

/* there are interlocked versions of bbss and bbcs we could use*/
	__asm__ __volatile__(
		"clrl %0\n"	     
		"bbcs %2,%1, 1f\n"
		"incl %0\n"
		"1:\n"
		:"=&r" (oldbit),"=m" (ADDR)
		:"r" (nr) : "memory");
	return oldbit;
}

/**
 * __test_and_set_bit - Set a bit and return its old value
 * @nr: Bit to set
 * @addr: Address to count from
 *
 * This operation is non-atomic and can be reordered.  
 * If two examples of this operation race, one can appear to succeed
 * but actually fail.  You must protect multiple accesses with a lock.
 */
static __inline__ int __test_and_set_bit(int nr, volatile void * addr)
{
	int oldbit;

	__asm__(
		"clrl %0\n"	     
		"bbcs %2,%1, 1f\n"
		"incl %0\n"
		"1:\n"
		:"=&r" (oldbit),"=m" (ADDR)
		:"ir" (nr));
	return oldbit;
}

/**
 * test_and_clear_bit - Clear a bit and return its old value
 * @nr: Bit to set
 * @addr: Address to count from
 *
 * This operation is atomic and cannot be reordered.  
 * It also implies a memory barrier.
 */
static __inline__ int test_and_clear_bit(int nr, volatile void * addr)
{
	int oldbit;

	__asm__ __volatile__(
		"clrl %0\n"	     
		"bbcc %2,%1, 1f\n"
		"incl %0\n"
		"1:\n"
		:"=&r" (oldbit),"=m" (ADDR)
		:"ir" (nr) : "memory");
	return oldbit;
}

/**
 * __test_and_clear_bit - Clear a bit and return its old value
 * @nr: Bit to set
 * @addr: Address to count from
 *
 * This operation is non-atomic and can be reordered.  
 * If two examples of this operation race, one can appear to succeed
 * but actually fail.  You must protect multiple accesses with a lock.
 */
static __inline__ int __test_and_clear_bit(int nr, volatile void * addr)
{
	int oldbit;

	__asm__(
		"clrl %0\n"	     
		"bbcc %2,%1, 1f\n"
		"incl %0\n"
		"1:\n"
		:"=&r" (oldbit),"=m" (ADDR)
		:"ir" (nr));
	return oldbit;
}

/* WARNING: non atomic and it can be reordered! */
static __inline__ int __test_and_change_bit(int nr, volatile void * addr)
{
	unsigned long mask = 1 << (nr & 0x1f);
	int *m = ((int *) addr) + (nr >> 5);
	int old = *m;

	*m = old ^ mask;
	return (old & mask) != 0;
}

/**
 * test_and_change_bit - Change a bit and return its new value
 * @nr: Bit to set
 * @addr: Address to count from
 *
 * This operation is atomic and cannot be reordered.  
 * It also implies a memory barrier.
 */
static __inline__ int test_and_change_bit(int nr, volatile void * addr)
{
	int oldbit;

	__asm__ __volatile__(
		"clrl %0\n"
		"bbsc %2. %1,4f\n"	     
		"incl %0\n"
		"bbcs %2, %1,4f\n"
		"4:\n"			     
		:"=&r" (oldbit),"=m" (ADDR)
		:"ir" (nr) : "memory");
	return oldbit;
}

#if 0 /* Fool kernel-doc since it doesn't do macros yet */
/**
 * test_bit - Determine whether a bit is set
 * @nr: bit number to test
 * @addr: Address to start counting from
 */
static int test_bit(int nr, const volatile void * addr);
#endif

/*
 * This routine doesn't need to be atomic.
 */
static __inline__ int constant_test_bit(int nr, const volatile void * addr)
{
	return ((1UL << (nr & 31)) & (((const volatile unsigned int *) addr)[nr >> 5])) != 0;
}

static __inline__ int variable_test_bit(int nr, const volatile void * addr)
{
	int oldbit;

	__asm__ __volatile__(
		"clrl %0\n"
		"bbc %2,%1,1f\n"
		"incl %0\n"
		"1:\n"
		:"=&r" (oldbit)
		:"m" (ADDR),"ir" (nr));
	return oldbit;
}

#define test_bit(nr,addr) \
(__builtin_constant_p(nr) ? \
 constant_test_bit((nr),(addr)) : \
 variable_test_bit((nr),(addr)))


/* 
 * FIXME: if we were keen we could do the ffs/ffz in a nice tight
 * assembly loop using ffc/ffs and a sliding 32bit field window.
 *  For now, we use the alpha/ppc port method, with 32bit chunks
 */
/**
 * ffz - find first zero in word.
 * @word: The word to search
 *
 * Undefined if no zero exists, so code should check against ~0UL first.
 * (VAX)
 * We could check the Z condition code bit if we wanted to check against 
 * the ~OUL case, but this interface is designed for intel. Nuff sed.
 */
static __inline__ unsigned long ffz(unsigned long word)
{
	__asm__("ffc $0, $32, %1 , %0\n"
		:"=ir" (word)
		:"ir" (word));
	return word;
}

/**
 * __ffs - find first bit in word.
 * @word: The word to search
 *
 * Undefined if no bit exists, so code should check against 0 first.
 */
static __inline__ unsigned long __ffs(unsigned long word)
{
	__asm__("ffs $0, $32, %1 , %0\n"
		:"=ir" (word)
		:"ir" (word));
	return word;
}


/*
 * fls: find last bit set.
 */

#define fls(x) generic_fls(x)


#ifdef __KERNEL__

 /*
 * Every architecture must define this function. It's the fastest
 * way of searching a 168-bit bitmap where the first 100 bits are
 * unlikely to be set. It's guaranteed that at least one of the 140
 * bits is set.
 */

static inline int sched_find_first_bit(unsigned long *b)
{
        if (unlikely(b[0]))
                return __ffs(b[0]);
        if (unlikely(b[1]))
                return __ffs(b[1]) + 32;
        if (unlikely(b[2]))
                return __ffs(b[2]) + 64;
        if (b[3])
                return __ffs(b[3]) + 96;
        return __ffs(b[4]) + 128;
}


/**
 * ffs - find first bit set
 * @x: the word to search
 *
 * This is defined the same way as
 * the libc and compiler builtin ffs routines, therefore
 * differs in spirit from the above ffz (man ffs).
 */
static __inline__ int ffs(int x)
{
	int r;

	/*
	 * FIXME: We're forcing the input to be in memory, but it would
	 * be okay if it was in a register, too. However, if it's "g",
	 * gcc may decide to put in an immediate value, which is not accepted
	 * by CPU (and gas).
	 */
	__asm__("ffs $0, $32, %1, %0\n"
		"bnequ 1f\n"
		"movl $-1,%0\n"
		"1:" 
		: "=ir" (r) 
		: "m" (x));
	return r+1;
}
#endif
		    
/*
 * This implementation of find_{first,next}_zero_bit was stolen from
 * Linus' asm-alpha/bitops.h.
 */

extern __inline__ unsigned long 
find_next_zero_bit(void * addr,	unsigned long size, unsigned long offset)
{
	unsigned int * p = ((unsigned int *) addr) + (offset >> 5);
	unsigned int result = offset & ~31UL;
	unsigned int tmp;

	if (offset >= size)
		return size;
	size -= result;
	offset &= 31UL;
	if (offset) {
		tmp = *p++;
		tmp |= ~0UL >> (32-offset);
		if (size < 32)
			goto found_first;
		if (~tmp)
			goto found_middle;
		size -= 32;
		result += 32;
	}
	while (size &= ~31UL) {
		if (~(tmp = *(p++)))
			goto found_middle;
		result += 32;
		size -= 32;
	}
	if (!size)
		return result;
	tmp = *p;
found_first:
	tmp |= ~0UL << size;
	if (tmp == ~0UL)        /* Are any bits zero? */
		return result + size; /* Nope. */
found_middle:
	return result + ffz(tmp);
}

#define find_first_zero_bit(addr, size) \
	find_next_zero_bit((addr), (size), 0)

/*
 * This implementation of find_next_bit() is also stolen
 * from the Alpha port...
 */
static __inline__ unsigned long
find_next_bit(const void *addr, unsigned long size, unsigned long offset)
{
	unsigned long *p = ((unsigned long *) addr) + (offset >> 5);
	unsigned long result = offset & ~31UL;
	unsigned long tmp;

	if (offset >= size)
		return size;
	size -= result;
	offset &= 31UL;
	if (offset) {
		tmp = *(p++);
		tmp &= ~0UL << offset;
		if (size < 32)
			goto found_first;
		if (tmp)
			goto found_middle;
		size -= 32;
		result += 32;
	}
	while (size & ~31UL) {
		if ((tmp = *(p++)))
			goto found_middle;
		result += 32;
		size -= 32;
	}
	if (!size)
		return result;
	tmp = *p;
found_first:
	tmp &= ~0UL >> (32 - size);
	if (!tmp)
		return result + size;
found_middle:
	return result + ffs(tmp);
}

#define find_first_bit(addr, size) \
	find_next_bit((addr), (size), 0)


#ifdef __KERNEL__

/**
 * hweightN - returns the hamming weight of a N-bit word
 * @x: the word to weigh
 *
 * The Hamming Weight of a number is the total number of bits set in it.
 */
#define hweight32(x) generic_hweight32(x)
#define hweight16(x) generic_hweight16(x)
#define hweight8(x) generic_hweight8(x)

#endif /* __KERNEL__ */

#ifdef __KERNEL__

#define ext2_set_bit                 __test_and_set_bit
#define ext2_set_bit_atomic(l,n,a)   test_and_set_bit(n,a)
#define ext2_clear_bit               __test_and_clear_bit
#define ext2_clear_bit_atomic(l,n,a) test_and_clear_bit(n,a)
#define ext2_test_bit                test_bit
#define ext2_find_first_zero_bit     find_first_zero_bit
#define ext2_find_next_zero_bit      find_next_zero_bit

/* Bitmap functions for the minix filesystem.  */
#define minix_test_and_set_bit(nr,addr) __test_and_set_bit(nr,addr)
#define minix_set_bit(nr,addr) __set_bit(nr,addr)
#define minix_test_and_clear_bit(nr,addr) __test_and_clear_bit(nr,addr)
#define minix_test_bit(nr,addr) test_bit(nr,addr)
#define minix_find_first_zero_bit(addr,size) find_first_zero_bit(addr,size)

#endif /* __KERNEL__ */

#endif /* _VAX_BITOPS_H */
