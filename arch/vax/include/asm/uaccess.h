#ifndef _VAX_UACCESS_H
#define _VAX_UACCESS_H

/* Copyright atp Jan 1999, adapted from power pc port */

#ifndef __ASSEMBLY__
#include <linux/sched.h>
#include <linux/errno.h>
#include <asm/processor.h>

#define VERIFY_READ	0
#define VERIFY_WRITE	1

/*
 * The fs value determines whether argument validity checking should be
 * performed or not.  If get_fs() == USER_DS, checking is performed, with
 * get_fs() == KERNEL_DS, checking is bypassed.
 *
 * For historical reasons, these macros are grossly misnamed.
 */

#define MAKE_MM_SEG(s)	((mm_segment_t) { (s) })

#define KERNEL_DS	MAKE_MM_SEG(0xFFFFFFFF)
#define USER_DS		MAKE_MM_SEG(PAGE_OFFSET)

#define get_ds()	(KERNEL_DS)
#define get_fs()	(current_thread_info()->addr_limit)
#define set_fs(x)	(current_thread_info()->addr_limit = (x))

#define segment_eq(a,b)	((a).seg == (b).seg)

#define __kernel_ok			(segment_eq(get_fs(), KERNEL_DS))
#define __user_ok(addr, size)		(((size) <= 0x80000000) && ((addr) <= 0x80000000-(size)))
#define __access_ok(addr, size)		(__kernel_ok || __user_ok((addr), (size)))
#define access_ok(type, addr, size)	__access_ok((unsigned long) (addr), (size))

extern inline int __deprecated verify_area(int type, const void * addr, unsigned long size)
{
	return access_ok(type,addr,size) ? 0 : -EFAULT;
}


/*
 * The exception table consists of pairs of addresses: the first is the
 * address of an instruction that is allowed to fault, and the second is
 * the address at which the program should continue.  No registers are
 * modified, so it is entirely up to the continuation code to figure out
 * what to do.
 *
 * All the routines below use bits of fixup code that are out of line
 * with the main instruction path.  This means when everything is well,
 * we don't even have to jump over them.  Further, they do not intrude
 * on our cache or tlb entries.
 */

struct exception_table_entry
{
	unsigned long insn, fixup;
};


/*
 * These are the main single-value transfer routines.  They automatically
 * use the right size if we just have the right pointer type.
 *
 * This gets kind of ugly. We want to return _two_ values in "get_user()"
 * and yet we don't want to do any pointers, because that is too much
 * of a performance impact. Thus we have a few rather ugly macros here,
 * and hide all the uglyness from the user.
 *
 * The "__xxx" versions of the user access functions are versions that
 * do not verify the address space, that must have been done previously
 * with a separate "access_ok()" call (this is used when we do multiple
 * accesses to the same area of user memory).
 *
 * FIXME: Lets try this..
 * As we use the same address space for kernel and user data on the
 * PowerPC, we can just do these as direct assignments.  (Of course, the
 * exception handling means that it's no longer "just"...)
 */
#define get_user(x, ptr) \
	__get_user_check((x), (ptr), sizeof (*(ptr)))
#define put_user(x, ptr) \
	__put_user_check((__typeof__ (*(ptr))) (x),(ptr), sizeof (*(ptr)))

#define __get_user(x, ptr) \
	__get_user_nocheck((x), (ptr), sizeof(*(ptr)))
#define __put_user(x, ptr) \
	__put_user_nocheck((__typeof__ (*(ptr))) (x), (ptr), sizeof (*(ptr)))

/*
 * The "xxx_ret" versions return constant specified in third argument, if
 * something bad happens. These macros can be optimized for the
 * case of just returning from the function xxx_ret is used.
 */
#define put_user_ret(x, ptr, ret) ({ \
	if (put_user((x), (ptr))) return ret; })

#define get_user_ret(x, ptr, ret) ({ \
	if (get_user((x), (ptr))) return ret; })

#define __put_user_ret(x, ptr, ret) ({ \
	if (__put_user((x), (ptr))) return ret; })

#define __get_user_ret(x, ptr, ret) ({ \
	if (__get_user((x), (ptr))) return ret; })


extern long __put_user_bad(void);

#define __put_user_nocheck(x, ptr, size)		\
({							\
	long __pu_err;					\
	__put_user_size((x), (ptr), (size), __pu_err);	\
	__pu_err;					\
})

#define __put_user_check(x, ptr, size)					\
({									\
	long __pu_err = -EFAULT;					\
	__typeof__ (*(ptr)) *__pu_addr = (ptr);				\
	if (access_ok(VERIFY_WRITE, __pu_addr, (size)))			\
		__put_user_size((x), __pu_addr, (size), __pu_err);	\
	__pu_err;							\
})

#define __put_user_size(x, ptr, size, retval)					\
do {										\
	retval = 0;								\
	switch (size) {								\
		case 1: __put_user_asm((x), (ptr), (retval), "movb"); break;	\
		case 2: __put_user_asm((x), (ptr), (retval), "movw"); break;	\
		case 4: __put_user_asm((x), (ptr), (retval), "movl"); break;	\
		case 8: __put_user_asm((x), (ptr), (retval), "movq"); break;	\
		default: __put_user_bad();					\
	}									\
} while (0)

struct __large_struct { unsigned long buf[100]; };
#define __m(x)	(* (struct __large_struct *) (x))

/*
 * We don't tell gcc that we are accessing memory, but this is OK
 * because we do not write to any memory gcc knows about, so there
 * are no aliasing issues.
 */
#define __put_user_asm(x, addr, err, op)			\
	__asm__ __volatile__(					\
	"1:	"op"	%1, %2			\n"	        \
	"2:					\n"		\
	".section .fixup,\"ax\"			\n"		\
	"3:	movl	%3,%0			\n"		\
	"	jmp	2b			\n"		\
	".previous				\n"		\
	".section __ex_table,\"a\"		\n"		\
	"	.align	2			\n"		\
	"	.long	1b,3b			\n"		\
	".previous"						\
	: "=r" (err)						\
	: "r" (x),						\
	  "m" (*addr),						\
	  "i" (-EFAULT),					\
	  "0" (err))


#define __get_user_nocheck(x, ptr, size)			\
({								\
	long __gu_err, __gu_val;				\
	__get_user_size(__gu_val, (ptr), (size), __gu_err);	\
	(x) = (__typeof__(*(ptr))) __gu_val;			\
	__gu_err;						\
})

#define __get_user_check(x, ptr, size)					\
({									\
	long __gu_err = -EFAULT, __gu_val = 0;				\
	const __typeof__(*(ptr)) *__gu_addr = (ptr);			\
	if (access_ok(VERIFY_READ, __gu_addr, (size)))			\
		__get_user_size(__gu_val, __gu_addr, (size), __gu_err);	\
	(x) = (__typeof__(*(ptr))) __gu_val;				\
	__gu_err;							\
})

extern long __get_user_bad(void);

#define __get_user_size(x, ptr, size, retval)				\
do {									\
	retval = 0;							\
	switch (size) {							\
	  case 1: __get_user_asm((x), (ptr), (retval), "movb"); break;	\
	  case 2: __get_user_asm((x), (ptr), (retval), "movw"); break;	\
	  case 4: __get_user_asm((x), (ptr), (retval), "movl"); break;	\
	  case 8: __get_user_asm((x), (ptr), (retval), "movq"); break;	\
	  default: (x) = __get_user_bad();				\
	}								\
} while (0)

#define __get_user_asm(x, addr, err, op)			\
	__asm__ __volatile__(					\
	"1:	"op"	%2, %1			\n"		\
	"2:					\n"		\
	".section .fixup,\"ax\"			\n"		\
	"3:	movl	%3, %0			\n"		\
	"	clrl	%1			\n"		\
	"	jmp 2b				\n"		\
	".section __ex_table,\"a\"		\n"		\
	"	.align	2			\n"		\
	".long	1b, 3b				\n"		\
	".text					\n"		\
	: "=r" (err),						\
	  "=r" (x)						\
	: "m" (*addr),						\
	  "i" (-EFAULT),						\
	  "0" (err))

/* More complex routines */

extern int __copy_tofrom_user(void *to, const void *from, unsigned long size);

extern inline unsigned long
copy_from_user(void *to, const void *from, unsigned long n)
{
	if (access_ok(VERIFY_READ, from, n))
		return __copy_tofrom_user(to, from, n);
	return n;
}

extern inline unsigned long
copy_to_user(void *to, const void *from, unsigned long n)
{
	if (access_ok(VERIFY_WRITE, to, n))
		return __copy_tofrom_user(to, from, n);
	return n;
}

#define __copy_from_user(to, from, size) \
	__copy_tofrom_user((to), (from), (size))
#define __copy_to_user(to, from, size) \
	__copy_tofrom_user((to), (from), (size))

#define __copy_to_user_inatomic __copy_to_user
#define __copy_from_user_inatomic __copy_from_user


extern unsigned long __clear_user(void *addr, unsigned long size);

extern inline unsigned long
clear_user(void *addr, unsigned long size)
{
	if (access_ok(VERIFY_WRITE, addr, size))
		return __clear_user(addr, size);
	return size? -EFAULT: 0;
}

extern int __strncpy_from_user(char *dst, const char *src, long count);

extern inline long
strncpy_from_user(char *dst, const char *src, long count)
{
	if (access_ok(VERIFY_READ, src, 1))
		return __strncpy_from_user(dst, src, count);
	return -EFAULT;
}

/*
 * Return the size of a string (including the ending 0)
 *
 * Return 0 for error
 */
#define strlen_user(s)	strnlen_user(s, ~0UL >> 1)

/*
 * Returns: 0 if exception before NUL or reaching the supplied limit (N),
 * a value greater than N if the limit would be exceeded, else strlen.
 */
extern long __strnlen_user(const char *, long);
extern inline long strnlen_user(const char *str, long n)
{
	return access_ok(VERIFY_READ,str,0) ? __strnlen_user(str, n) : 0;
}

#endif  /* __ASSEMBLY__ */

#endif	/* _VAX_UACCESS_H */
