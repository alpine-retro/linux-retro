// SPDX-License-Identifier: GPL-2.0-only
/********************************************

  FM sound unit timer interrupt controller
                    Make by (yama)

*********************************************/
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/signal.h>
#include <linux/errno.h>

#include <asm/io.h>
#include <asm/segment.h>
#include <asm/irq.h>

#include <linux/fmmidi.h>
#include "driver.h"
#include "midi.h"
#include "timer.h"

static int timer_mode;

static int fmwait(void)
{
    int i=10000;

    while( inb( 0x4D8 ) & 0x80 ){
        if( i-- == 0 ){
            printk( DEVICE_NAME ":Oops! fmwait count over!\n" );
            return -EIO;
        }
    }
    return 0;
}
int fmout( u_char data, u_char regno )
{
    if( fmwait() )
        return -EIO;
    outb( regno, 0x4D8 );
    if( fmwait() )
        return -EIO;
    outb( data, 0x4DA );
    return 0;
}

int fm_timer_a_set( int sw, int count )
{
    if( fmout( ((count>>2) & 0xFF), 0x24 ) )
        return -EIO;
    if( fmout( ( count     & 0x02), 0x25 ) )
        return -EIO;

    if( sw )
        timer_mode = 0x15;
    else
        timer_mode = 0x10;
    if( fmout( timer_mode, 0x27 ) )
        return -EIO;
    return 0;
}
int fm_timer_a_start(void)
{
    timer_mode = 0x15;
    if( fmout( timer_mode, 0x27 ) )
        return -EIO;
    return 0;
}
void fm_timer_a_ack(void)
{
    fmout( timer_mode, 0x27 );
}
