#ifndef _VAX_CHECKSUM_H
#define _VAX_CHECKSUM_H

/*
 * computes the checksum of a memory block at buff, length len,
 * and adds in "sum" (32-bit)
 *
 * returns a 32-bit number suitable for feeding into itself
 * or csum_tcpudp_magic
 *
 * this function must be called with even lengths, except
 * for the last fragment, which may be odd
 *
 * it's best to have buff aligned on a 32-bit boundary
 */


#define checksum_Asm     __asm __volatile
#define checksum_ADDL    checksum_Asm("addl2 (%2)+,%0" : "=r" (sum) : "0" (sum), "r" (w))
#define checksum_ADWC    checksum_Asm("adwc  (%2)+,%0" : "=r" (sum) : "0" (sum), "r" (w))
#define checksum_ADDC    checksum_Asm("adwc     $0,%0" : "=r" (sum) : "0" (sum))


/*
 *	This is a version of ip_compute_csum() optimized for IP headers,
 *	which always checksum on 4 octet boundaries.
 */


static inline unsigned short ip_fast_csum(unsigned char * iph, unsigned int ihl)
{
 volatile register unsigned char *w;
 register int len = 0;
 register unsigned int sum = 0;
 int i;
 len=ihl;
 w=iph;

 
 for (i=0; i<ihl; i++)
 {
        checksum_ADDL;
        checksum_ADDC;
 }
   
 __asm__("addl2 %1, %0\n"
         "adwc $0xffff, %0\n" : "=r" (sum)
   			      : "r" (sum<<16), "0" (sum & 0xffff0000));
 return (~sum)>>16;
	 
   
}


/*
 * computes the checksum of the TCP/UDP pseudo-header
 * returns a 16-bit checksum, already complemented
 */
/*
  extern unsigned short int csum_tcpudp_magic(unsigned long saddr,
  unsigned long daddr,
  unsigned short len,
  unsigned short proto,
  unsigned int sum);
  
  unsigned int csum_tcpudp_nofold(unsigned long saddr, unsigned long daddr,
  unsigned short len, unsigned short proto,
  unsigned int sum)
*/
	
/*
 * computes the checksum of a memory block at buff, length len,
 * and adds in "sum" (32-bit)
 *
 * returns a 32-bit number suitable for feeding into itself
 * or csum_tcpudp_magic
 *
 * this function must be called with even lengths, except
 * for the last fragment, which may be odd
 *
 * it's best to have buff aligned on a 32-bit boundary
 */
extern unsigned int csum_partial(const unsigned char * buff, int len, unsigned int sum);

/*
 * csum_partial as an inline function
 */
extern inline unsigned int 
csum_partial_inline(const unsigned char * buff, int len, unsigned int sum)
{
	__asm__ __volatile__ ("nop");
   	return sum;
}

/*
 * the same as csum_partial, but copies from src while it
 * checksums
 *
 * here even more important to align src and dst on a 32-bit 
 *  (or even  better 64-bit) boundary
 */
	 
extern inline unsigned int 
csum_partial_copy(const char *src, char *dst, int len,unsigned int sum)
{
	memcpy(dst,src,len);
        return csum_partial(dst, len, sum);
}

/*
 * the same as csum_partial_copy, but copies from user space.
 *
 * here even more important to align src and dst on a 32-bit (or even
 * better 64-bit) boundary
 */

extern inline unsigned int 
csum_partial_copy_from_user(const char *src, char *dst,
                            int len, unsigned int sum, int *errp)
{
	if (copy_from_user(dst, src, len)) {
		*errp = -EFAULT;
		memset(dst, 0, len);
		return sum;
        }
        return csum_partial(dst, len, sum);
}

extern inline unsigned int
csum_partial_copy_nocheck (const char *src, char *dst, int len, unsigned int sum)
{
        memcpy(dst,src,len);
        return csum_partial(dst, len, sum);
}


/*
 *	Fold a partial checksum without adding pseudo headers
 */

extern inline unsigned short csum_fold(unsigned int sum)
{
  	sum = (sum & 0xffff) + (sum >> 16);
	sum = (sum & 0xffff) + (sum >> 16);
	return ~sum;
}


/*
 * computes the checksum of the TCP/UDP pseudo-header
 * returns a 16-bit checksum, already complemented
 */
static inline unsigned long csum_tcpudp_nofold(unsigned long saddr,
                                               unsigned long daddr,
                                               unsigned short len,
                                               unsigned short proto,
                                               unsigned int sum)
{
	  
  /*  in X86 this is  addl %1, %0
                      adcl %2, %0
                      adcl %3, %0
             	      adcl $0, %0 */

  __asm__("addl2 %1, %0\n"
          "adwc %2, %0\n"
          "adwc %3, %0\n"
	  "adwc $0, %0\n"
	  : "=r" (sum) : "g" (daddr), "g" (saddr), "g"((ntohs(len)<<16)+proto*256), "0" (sum));
  return sum;
}
/*
 * computes the checksum of the TCP/UDP pseudo-header
 * returns a 16-bit checksum, already complemented
 */
static inline unsigned short int csum_tcpudp_magic(unsigned long saddr,
						   unsigned long daddr,
						   unsigned short len,
						   unsigned short proto,
						   unsigned int sum)
{
	return csum_fold(csum_tcpudp_nofold(saddr,daddr,len,proto,sum));
}

/*
 * this routine is used for miscellaneous IP-like checksums, mainly
 * in icmp.c
 */

extern inline unsigned short
ip_compute_csum(unsigned char * buff, int len)
{
	return csum_fold(csum_partial(buff, len, 0));
}

#define _HAVE_ARCH_IPV6_CSUM
extern unsigned short int csum_ipv6_magic(struct in6_addr *saddr,
                                          struct in6_addr *daddr,
                                          __u16 len,
                                          unsigned short proto,
                                          unsigned int sum);

#endif /* VAX_CHECKSUM_H */
