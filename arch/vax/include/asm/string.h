#ifndef __VAX_STRING_H__
#define __VAX_STRING_H__

#ifdef __KERNEL__

/* Define these as we re-implement the 'stupid' ones provided by lib/string.c */

#undef __HAVE_ARCH_MEMCPY
#define __HAVE_ARCH_MEMSET
extern void * memset(void *dest, int value, __kernel_size_t size);
#undef __HAVE_ARCH_STRCPY
#undef __HAVE_ARCH_STRNCPY
#undef __HAVE_ARCH_STRCAT
#undef __HAVE_ARCH_STRNCAT
#undef __HAVE_ARCH_STRCHR
#undef __HAVE_ARCH_STRRCHR
#undef __HAVE_ARCH_STRLEN
#undef __HAVE_ARCH_MEMSETW

#endif /* __KERNEL__ */

#endif /* __VAX_STRING_H__ */
