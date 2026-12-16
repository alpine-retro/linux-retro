#ifndef __KA48_H__
#define __KA48_H__

/*
 * $Id$
 */

#define KA48_CCR	0x23000000
#define KA48_CCR_CENA	0x00000001
#define KA48_CCR_SPECIO	0x00000010

#define KA48_BWF0	0x20080014
#define KA48_BWF0_FEN	0x01000000

/* Memory addresses of interest */
#define KA48_INVFLT	0x20200000                                                                                        
#define KA48_INVFLTSZ	16384                                                                                             
#define KA48_CCR	0x23000000                                                                                        
#define KA48_TAGST	0x2d000000                                                                                        
#define KA48_TAGSZ	32768                                                                                             
#define KA48_DMAMAP	0x20080008                                                                                         

/* IPR bits definitions */
#define PCSTS_FLUSH	4                                                                                                 
#define PCSTS_ENABLE	2                                                                                                 
#define PCTAG_PARITY	0x80000000                                                                                        
#define PCTAG_VALID	1                                                                                                 

/* From OpenVMS $IO440DEF & $KA440DEF */
#define KA48_PARCTL		0x20080014
#define KA48_PARCTL_CPEN	0x00000001	/* CPU Parity Eanble? */
#define KA48_PARCTL_NPEN	0x00000100	/* ?? Parity Enable */
#define KA48_PARCTL_INVENA	0x01000000	/* Invalid ? Enable */
#define KA48_PARCTL_AGS		0x02000000	/* ??? */

#endif /* __KA48_H__ */
