#ifndef __VAX_IOPROBE_H
#define __VAX_IOPROBE_H

/*
 * Functions for checking if addresses in IO space exist. Used
 * to probe for devices.
 *
 * Inspired by NetBSD/vax.
 */

/* Returns 1 if address is valid, 0 otherwise */
extern int iospace_probeb(void *virt_addr);
extern int iospace_probew(void *virt_addr);
extern int iospace_probel(void *virt_addr);

#endif /* __VAX_IOPROBE_H */
