#ifndef __VAX_SERIAL_H
#define __VAX_SERIAL_H

/* serial.h  */
/* Jan 2001 atp.  Added. Not sure what the base clock for VAX 
 * 		  serial boards is - so go with 1.8Mhz at present 
 *
 * 2000-02-18 KPH
 *                Removed all the PC-related stuff
 */

/* We don't have any PC-style UARTs, so we don't want drivers/char/serial.c
   do do anything.  So, we leave SERIAL_PORT_DFNS empty */
#define SERIAL_PORT_DFNS

#define RS_TABLE_SIZE 0

#endif /* __VAX_SERIAL_H */
