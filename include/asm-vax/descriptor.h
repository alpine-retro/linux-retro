#ifndef _VAX_DESCRIPTOR_H
#define _VAX_DESCRIPTOR_H
/* copyright atp Nov 1998. 
 * VAX calling standard descriptor data structure 
 * ref: VAX C (AA-L370D-TE) page 13-14 
 *
 * Written: 11/11/98 atp 
 */

/* descriptor class codes (table 13-4) subset useful for C/UNIX */ 
#define DSC_K_CLASS_N	0	/* none (for symmettry) */
#define DSC_K_CLASS_S	1	/* scalar string */
#define DSC_K_CLASS_D	2	/* dynamic string descriptor */
#define DSC_K_CLASS_A   4	/* array */
#define DSC_K_CLASS_P   5	/* procedure */
#define DSC_K_CLASS_PI  6	/* procedure incarnation (a what?) */
#define DSC_K_CLASS_J   7	/* label */
#define DSC_K_CLASS_JI  8	/* label  incarnation (a what?) */
#define DSC_K_CLASS_SD  9	/* decimal scalar string */
#define DSC_K_CLASS_NCA 10	/* non contiguous array */
#define DSC_K_CLASS_VS  11	/* varying string  */
#define DSC_K_CLASS_VSA 12	/* varying string array */
#define DSC_K_CLASS_UBS  13	/* unaligned bit string  */
#define DSC_K_CLASS_UBA  14	/* unaligned bit  array */
#define DSC_K_CLASS_SB   15	/* string with bounds descriptor */
#define DSC_K_CLASS_UBSB  16	/* unaligned bit string w/ bounds descriptor */
#define DSC_K_CLASS_BFA  191    /* basic file array */

/* descriptor atomic data types */
#define DSC_K_DTYPE_BU	2	/* byte unsigned */
#define DSC_K_DTYPE_WU	3	/* word unsigned */
#define DSC_K_DTYPE_LU	4	/* longword unsigned */
#define DSC_K_DTYPE_B	6	/* byte */
#define DSC_K_DTYPE_W	7	/* word */
#define DSC_K_DTYPE_L	8	/* longword */
#define DSC_K_DTYPE_F	10	/* F floating */
#define DSC_K_DTYPE_D	11	/* D floating  */
#define DSC_K_DTYPE_G	27	/* G floating  */

/* generalised descriptor structure */

struct dsc_descriptor {
   u_short length;
   u_char  dtype;
   u_char  class;
   void *pointer;
};

#endif /* _VAX_DESCRIPTOR_H */
