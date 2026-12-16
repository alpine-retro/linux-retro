/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_VAX_UACCESS_H
#define _ASM_VAX_UACCESS_H

#include <linux/compiler.h>
#include <linux/kernel.h>
#include <linux/build_bug.h>
#include <linux/types.h>

#include <asm/extable.h>
#include <asm-generic/access_ok.h>

/*
 * The VAX user address space is made of the two process segments, P0
 * (0x00000000-0x3fffffff) and P1 (0x40000000-0x7fffffff); the system
 * segment S0 starts at PAGE_OFFSET, so TASK_SIZE (from asm/mm/task.h) is
 * the limit below which an address belongs to user space.
 */
#define TASK_SIZE_MAX	TASK_SIZE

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
	might_fault();							\
	if (access_ok(__pu_addr, (size)))				\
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
		default: BUILD_BUG();					\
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
	might_fault();							\
	if (access_ok(__gu_addr, (size)))				\
		__get_user_size(__gu_val, __gu_addr, (size), __gu_err);	\
	(x) = (__typeof__(*(ptr))) __gu_val;				\
	__gu_err;							\
})

#define __get_user_size(x, ptr, size, retval)				\
do {									\
	retval = 0;							\
	switch (size) {							\
	  case 1: __get_user_asm((x), (ptr), (retval), "movb"); break;	\
	  case 2: __get_user_asm((x), (ptr), (retval), "movw"); break;	\
	  case 4: __get_user_asm((x), (ptr), (retval), "movl"); break;	\
	  case 8: __get_user_asm((x), (ptr), (retval), "movq"); break;	\
	  default: BUILD_BUG();						\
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

/*
 * Both directions are handled by the same assembly routine; it returns the
 * number of bytes that could not be copied.
 */
extern unsigned long __copy_tofrom_user(void *to, const void *from,
					unsigned long size);

#define raw_copy_to_user(to, from, n)	__copy_tofrom_user((to), (from), (n))
#define raw_copy_from_user(to, from, n)	__copy_tofrom_user((to), (from), (n))

extern unsigned long __clear_user(void __user *addr, unsigned long size);

/* there is no highmem and no separate user address space to switch to */
#define clear_user	__clear_user

extern long __strncpy_from_user(char *dst, const char __user *src, long count);

static inline long strncpy_from_user(char *dst, const char __user *src,
				     long count)
{
	might_fault();
	if (unlikely(!access_ok(src, 1)))
		return -EFAULT;
	return __strncpy_from_user(dst, src, count);
}

/*
 * Returns 0 for an error, otherwise the size of the string including the
 * terminating NUL, clamped to the supplied limit.
 */
extern long __strnlen_user(const char __user *str, long n);

static inline long strnlen_user(const char __user *str, long n)
{
	might_fault();
	if (unlikely(!access_ok(str, 0)))
		return 0;
	return __strnlen_user(str, n);
}

#endif	/* _ASM_VAX_UACCESS_H */
