/* This contains routines for reading/writing the console, based on 
 * the RXDB and TXDB processor registers. 
 * reference: pages 356-358 VAX Architecture Ref Manual.
 * - You could use the routines in the console rom, but its easier to 
 *   handle rxdb/txdb ourselves once we cross the MAPEN barrier. 
 * In VMS terms this is part of PRIMITIVE_IO.EXE
 * 
 * Copyright atp 1998. 
 *   - hacked about a bit from initial standalone version. 
 *   - relies on an ioremap of one page 0x801A0000 -> 0x200A0000 
 */

/* from mtpr.h */
#include <asm/mtpr.h>
#include <asm/dc7085.h>

struct dc7085_reg *dc_addr = (void *)0x801A0000;

/* read a character - using mtpr/mfpr (only available on non-subset arch) 
		    - use dc7085 on vs3100 */

int prim_io_getchar(uint32 mode)
{
   uint32 rxcs,rxdb,flag;
   rxcs = rxdb = flag = 0;
   
   if (mode & P_IO_SUBVAX){
      /* VS3100 */
      
      do {
         rxcs = dc_addr->csr;
	 if (rxcs & DC_CSR_RXRDY) {
	     rxdb = dc_addr->rblp.rxdb & 0xff;
	     flag = 1;
	 }
      } while ( !(mode & P_IO_NONBLOCK) && (flag == 0) );
      
   } else {
      /* full vax */
   
      do {
         rxcs = mfpr(PR_RXCS);
         if (rxcs & P_RXCS_RDY) {
	 	rxdb = mfpr(PR_RXDB);
	        flag = 1;
	 }
	 /* FIXME: check bit 15 for errors */
      } while ( !(mode & P_IO_NONBLOCK)  && (flag == 0) );
   }
     
   return (rxdb & M_RXDB_CHR);
}

/* print out a character - using mtpr/mfpr (non subset vaxes only) */

int prim_io_putchar(unsigned int c, uint32 mode)
{
   uint32 txcs,txdb,flag;
   u_short txcr, csr;
   char buffer[10];
   unsigned long int ii,cc;
   txdb = txcs = flag = 0;
   
   txdb = (c & M_TXDB_CHR);
   
   rom_putchar(txdb);
   if (mode & P_IO_SUBVAX){
      /* VS3100 */
      txcr = dc_addr->tx_csr;
      csr = dc_addr->csr;
      cc = csr;
      v_inttostr(cc,buffer);
      buffer[9]='\r';
      for (ii=0;ii<=9;ii++) {
	 cc = buffer[ii];
	/* rom_putchar (cc);*/
      }
      /*newline();*/
      dc_addr->csr = 0;
/*      dc_addr->rblp.l_param = 0; */
      dc_addr->rblp.l_param = 1; 
      dc_addr->rblp.l_param = 2;
      
      dc_addr->tx_csr = ( 0x0008);
/*      dc_addr->rblp.l_param = 0x1E18 | 0x0002;*/
      dc_addr->rblp.l_param = 0x1E18 | 0x0003;      
      dc_addr->csr = 0x0020; /*~(DC_CSR_TXIEN);*/
      do {
         txcs = (u_short) dc_addr->csr;
	 if (txcs & DC_CSR_TXRDY) {	    
	     dc_addr->txlp.txdb = (u_short) txdb;
	   /* rom_putchar('\n');*/
	     flag = 1;
	 }
      } while ((flag == 0) );
      while ( ((txcs = dc_addr->csr ) & DC_CSR_TXRDY) == 0) ;
   } else {
      /* full vax */
      
   /* bits 8-11 must be set if we are sending a console message */
      if (mode & P_IO_CONSMSG){
         txdb &= P_TXDB_ID;
      }
      do {
         
	 txcs = mfpr(PR_TXCS);
         if (txcs & P_TXCS_RDY) {
     	        mtpr(txdb,PR_TXDB);
	        flag = 1;
	 }
	 
	 /* FIXME: check bit 15 for errors */	 
      } while ( !(mode & P_IO_NONBLOCK)  && (flag == 0) );
   }
      
return (!flag);
}
