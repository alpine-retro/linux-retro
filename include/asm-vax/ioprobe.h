/*
 * Functions for checking if addresses in IO space exist.  Used
 * to probe for devices.  
 *
 * Inspired by NetBSD/vax.
 */

#ifndef __VAX_IOPROBE_H
#define __VAX_IOPROBE_H

/* Returns 1 if address is valid, 0 otherwise */

int iospace_probeb(void *virt_addr);
int iospace_probew(void *virt_addr);
int iospace_probel(void *virt_addr);

#endif /* __VAX_IOPROBE_H */

