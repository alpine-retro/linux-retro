#ifndef _VAX_PARAM_H
#define _VAX_PARAM_H

/* FIXME: check this value */
#ifdef __KERNEL__
#define HZ		100
#define USER_HZ		100
#define CLOCKS_PER_SEC	100	/* frequency at which times() counts */
#endif

#define EXEC_PAGESIZE	4096

#ifndef NGROUPS
#define NGROUPS		32
#endif

#ifndef NOGROUP
#define NOGROUP		(-1)
#endif

#define MAXHOSTNAMELEN	64	/* max length of hostname */

#endif /* _VAX_PARAM_H */
