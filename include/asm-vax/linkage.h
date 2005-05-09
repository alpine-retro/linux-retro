#ifndef _VAX_LINKAGE_H
#define _VAX_LINKAGE_H

#ifdef __cplusplus
#  define asmlinkage extern "C"
#else
#  define asmlinkage
#endif

/* FIXME: # is a comment sign under VAX assembly */
#define SYMBOL_NAME_STR(X)	#X
#define SYMBOL_NAME(X)		X
#ifdef __STDC__
#  define SYMBOL_NAME_LABEL(X) X##:
#else
#  define SYMBOL_NAME_LABEL(X) X/**/:
#endif

#define __ALIGN .balign 2
#define __ALIGN_STR ".balign 2"

#ifdef __ASSEMBLY__
#  define ALIGN		__ALIGN
#  define ALIGN_STR	__ALIGN_STR
#  define ENTRY(name)				\
		.globl SYMBOL_NAME(name);	\
		ALIGN;				\
		SYMBOL_NAME_LABEL(name)
#endif /* __ASSEMBLY__ */

#endif /* _VAX_LINKAGE_H */
