/* primitive_io.h */
typedef unsigned int uint32;
typedef unsigned short int u_short;

/* polled or irq driven - full vax processors */
#define P_IO_POLLED   0x00000001 
#define P_IO_NONBLOCK 0x00000002
#define P_IO_CONSMSG  0x00000004
#define P_IO_SUBVAX   0x00000008	/* dont use mtpr/mfpr */

#define P_RXCS_RDY    0x00000080
#define P_RXCS_IEN    0x00000040
#define M_RXDB_CHR    0x000000ff
#define P_TXCS_RDY    0x00000080
#define P_TXCS_IEN    0x00000040
#define P_TXDB_ID     0x00000f00
#define M_TXDB_CHR    0x000000ff


int prim_io_getchar(uint32 mode);
int prim_io_putchar(unsigned int c, uint32 mode);

/* subset vaxes */
/* vs2000/3100M30/3100M40 */
/* These use a combined chip - DC7085 which implements a DZ11 look-alike */
/*  Some definitions here inspired by Ultrix header files for the DC7085 
 *  SLU console driver (/usr/sys/io/tc/dc7085regs.h) which is copyright 
    DEC etc... */

struct dc7085_reg {
   u_short csr;		/* Control Register */
   u_short space;	
   union {		/* READ = read buffer, WRITE = line params */
      u_short rxdb;
      u_short l_param;
   } rblp;
   u_short space1;
   u_short tx_csr;	/* xmit Control Register */
   u_short space2;
   union {		/* READ = Modem status register, WRITE = xmit buffer */
      u_short txdb;
      u_short l_msr;
   } txlp;
};

#define DC_CSR_TXRDY	0x8000
#define DC_CSR_TXIEN	0x4000
#define DC_CSR_RXRDY	0x0080
#define DC_CSR_RXIEN    0x0040



