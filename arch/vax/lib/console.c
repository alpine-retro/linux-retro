/* 
 * $Id$
 * 
 * Copyright atp 1998. 
 *   - hacked about a bit from initial standalone version. 
 *   - relies on an ioremap of one page 0x801A0000 -> 0x200A0000 
 *
 * Mar 2000, KPH
 *   - CPU-specific functions moved to cpu_generic.c where they are
 *     eventually accessed via the machine vectors
 */

#include <linux/types.h>
#include <linux/kdev_t.h>  /* Why the fsck don't the linux headers include
                              the other headers they depend on?????? KPH */
#include <linux/console.h>
#include <asm/mv.h>
#include <asm/simple_io.h>

static void vaxcons_write(struct console *, const char *, unsigned int);

/* This is a generic VAX console descriptor.  All it provides is
   string output (via vaxcons_write() to puts() to mv->post_vm_putchar().
   This will do as a default console for most machines.  However, 
   eventually, each machine will have smarter consoles (at a miminum
   allowing for getchar()), and they'll register their own console
   structs.

   An example of this is the DZ11-based console used in the VS3100
   series. */

struct console vax_console = {
   "VAXcons",
   vaxcons_write,
   NULL,            /* read */
   NULL,            /* device */
   NULL,            /* wait_key */
   NULL,            /* unblank */
   NULL,            /* setup */
   CON_PRINTBUFFER, /* flags */
   0,               /* index */
   0,               /* cflag */
   NULL,            /* next */
};

static void vaxcons_write(struct console *cons, const char *s, unsigned int len)
{
   puts(s, len);
}

int puts ( const char *buffer, unsigned int nbytes)
{
 unsigned int ctr;
 ctr = nbytes;

 while(ctr--) {
    mv->post_vm_putchar(*buffer);
    
    if (*buffer == '\n') mv->post_vm_putchar('\r');
    buffer++;
 }
 return nbytes;
}

