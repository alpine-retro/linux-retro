// SPDX-License-Identifier: GPL-2.0-only
/********************************

   FM-TOWNS midi device driver
                Written by (yama)

*********************************/

#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/signal.h>
#include <linux/string.h>
#include <linux/errno.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>
#include <linux/completion.h>
#include <linux/ioctl.h>

#include <asm/io.h>
#include <asm/segment.h>
#include <asm/irq.h>

#include <linux/fmmidi.h>
#include <linux/pcm.h>
#include    "driver.h"
#include    "timer.h"
#include    "midi.h"
#include    "smf.h"
#include    "fmpcm.h"
#include    "seq.h"

static DEFINE_SPINLOCK(towns_seq_lock);


static int towns_seq_status = UNAVAILABLE;
int towns_seq_mode = 0;    /* play mode   0:hard interrupt driven
                                    1:sleep-wakeup driven   */
int towns_seq_intr = 0;    /* timer mode  0:fix-timer
                                    1:valiable-timer */

#define MAX_RB (16*1024)    /* You must always keep ( MAX_RB > MAX_MSG ). */
#define MAX_MSG 512         /* You must always keep 
                                ( MAX_MSG > [max exclusive msg len] * 2 ) */
static u_char rbuf[MAX_RB];
static int rbtop,rbend,rblen;
static u_char tmpbuf[MAX_MSG];
static int tmpblen;
static char cmd,bcmd;
static int val;
static u_long total_ofs,b_t_ofs;

static DECLARE_COMPLETION(towns_seq_completion);

/* Ring Buffer functions */
int get_rb_byte(void)
{
    int data;

    if( rblen > 0 ){
        rblen--;
        data = rbuf[rbtop];
        rbtop = (rbtop + 1) % MAX_RB;
	complete( &towns_seq_completion );
        return data;
    }else{
        return 256;
    }
}

int read_fromrb( u_char *buf, u_long n )
{
    int i;

    if( rblen < n ){
        return -1;
    }else{
        rblen -= n;
        for( i=0; i<n; i++ ){
            buf[i] = rbuf[rbtop];
            rbtop = (rbtop + 1) % MAX_RB;
        }
        return n;
    }
}

static int write_torb( char *buf, u_long n )
{
    int i;
    unsigned long flags;

    if( n > MAX_MSG ){
        printk( DEVICE_NAME ": Oops! max msg size exceed!\n" );
        return -1;
    }
    while( 1 ){
        spin_lock_irqsave(&towns_seq_lock, flags);
        if( rblen + n <= MAX_RB ){
            rblen += n;
            spin_unlock_irqrestore(&towns_seq_lock, flags);
            for( i=0; i<n; i++ ){
                rbuf[rbend] = buf[i];
                rbend = (rbend + 1) % MAX_RB;
            }
            return n;
        }else{ 
            spin_unlock_irqrestore(&towns_seq_lock, flags);
            if( towns_seq_status != PLAYING ){
                return -EIO;
            }
            if( towns_seq_mode )
                SMF_play_sub_func();
	    spin_lock_irqsave(&towns_seq_lock, flags);
            if( rblen + n > MAX_RB ){
		wait_for_completion_interruptible_timeout(&towns_seq_completion,
							  MAX_SCHEDULE_TIMEOUT);
		if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
		    ){
		    spin_unlock_irqrestore(&towns_seq_lock, flags);
		    return n;
		}
            }
        }
	spin_unlock_irqrestore(&towns_seq_lock, flags);
        /* Stop if catch signal (Thanks PCM driver) */
        if (need_resched()) schedule();
	if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
	    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
	    ){
            break;
        }
    }
    return n;
}


/* Misc.routines. */
void towns_seq_interrupt_func(void)
{
    complete( &towns_seq_completion );
}

static int towns_seq_rbuf_len(void)
{
    return rblen;
}

int towns_seq_get_status( void )
{
    return( towns_seq_status );;
}    

#define total_len() (tmpblen + fs_cnt)
static int memcpy_fromtmpb( void *buf, int n, const char __user *fs_buf, int fs_cnt )
{
    int len;

    if( total_len() < n ){
        if (copy_from_user( (void __user *) tmpbuf+tmpblen, fs_buf, fs_cnt ))
	    return -1;
        tmpblen += fs_cnt;
        return -1;
    }else{
        len = tmpblen;
        if( len > 0 ){
            memcpy( buf, tmpbuf, len );
            tmpblen = 0;
        }
        if( fs_cnt > 0 ){
            if (copy_from_user( buf+len, (void __user *) fs_buf, n - len ))
		return -1;
        }
        return (n - len);
    }
}


/* Sequencer device */
int towns_seq_open( struct inode *inode, struct file *file)
{
    int ret;

    /* For avoid conflict of FM timer-A interrupt. */

    if( pcm_get_rec_status() )
        return -EBUSY;

    if( fmpcm_get_status() )
        return -EBUSY;

    if( (ret=midi_open( inode, file ))<0 )
        return ret;

    rbtop = rbend = rblen = tmpblen = total_ofs = 0;
    cmd = val = -1;
    towns_seq_status = OPENED;
    return 0;
}

void towns_seq_release( struct inode *inode, struct file *file)
{
    u_long timeout=0;
    unsigned long flags;

    spin_lock_irqsave(&towns_seq_lock, flags);
    if( towns_seq_status == PLAYING ){
        while( towns_seq_rbuf_len() > 0 &&
                 SMF_play_stat_flag() ){
            if( towns_seq_mode )
                SMF_play_sub_func();

            spin_lock_irqsave(&towns_seq_lock, flags);
            if (towns_seq_rbuf_len() > 0  &&  SMF_play_stat_flag()){
		wait_for_completion_interruptible_timeout(&towns_seq_completion,
							  MAX_SCHEDULE_TIMEOUT);
		if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		    (current->pending.signal.sig[1] & ~current->blocked.sig[1])
		    ){
                    break;
                }
            }
	    spin_unlock_irqrestore(&towns_seq_lock, flags);
            /* Stop if catch signal (Thanks PCM driver) */
            if (need_resched()) schedule();
	    spin_lock_irqsave(&towns_seq_lock, flags);
	    if ((current->pending.signal.sig[0] & ~current->blocked.sig[0]) ||
		(current->pending.signal.sig[1] & ~current->blocked.sig[1])
		){
                break;
            }

            if( timeout > 5000 ){
                printk( DEVICE_NAME ": Oops! Wait_paly_end timeover!\n" );
                break;
            }
        }
    }
    SMF_fm_timer_a_set(0,48,120);
    SMF_play_stop();
    midi_release();
    towns_seq_status = INITIALIZED;
    spin_unlock_irqrestore(&towns_seq_lock, flags);
}

int towns_seq_write( struct inode *inode, struct file *file,
                         const char __user *buffer, int count )
{
    int data,ofs,len,cmd_bak=cmd;
    u_char buf[MAX_MSG];

    ofs = 0;
    if( towns_seq_status == OPENED ){
        if( (len=memcpy_fromtmpb( &data, 4, buffer+ofs, count-ofs ))<0 )
            return count;
        ofs+=len;
        total_ofs+=4;
        SMF_play( data );
        towns_seq_status = PLAYING;
    }else if( towns_seq_status != PLAYING )
        return( -EINTR );

    while( ofs < count ){
        if( cmd == -1 ){
            bcmd = cmd;
            b_t_ofs = total_ofs;
            if( (len=memcpy_fromtmpb( &cmd, 1, buffer+ofs, count-ofs ))<0 )
                return count;
            ofs+=len;
            total_ofs++;
            cmd_bak = cmd;
        }
        switch( (u_char)cmd ){
          case SMF_EVT_MIDI:
            if( (len=memcpy_fromtmpb( buf+1, 3, buffer+ofs, count-ofs ))<0 )
                return count;
            ofs+=len;
            total_ofs+=3;
            buf[0] = cmd;
            write_torb( buf, 4 );
            if( towns_seq_mode )
                SMF_play_sub_func();
            cmd = -1;
          break;
          case SMF_EVT_SYSEX:
            if( val == -1 ){
                if( (len=memcpy_fromtmpb( &val, 4, buffer+ofs, count-ofs ))<0 )
                    return count;
                ofs+=len;
                total_ofs+=4;
            }
            if( (len=memcpy_fromtmpb( buf+5, val, buffer+ofs, count-ofs ))<0 )
                return count;
            ofs+=len;
            total_ofs+=val;
            buf[0] = cmd;
            memcpy( buf+1, &val, 4 );
            write_torb( buf, val + 5 );
            if( towns_seq_mode )
               SMF_play_sub_func();
            cmd = val = -1;
          break;
          case SMF_EVT_META:
            if( (len=memcpy_fromtmpb( buf+1, 5, buffer+ofs, count-ofs ))<0 )
                return count;
            ofs+=len;
            total_ofs+=5;
            buf[0] = cmd;
            write_torb( buf, 6 );
            if( towns_seq_mode )
               SMF_play_sub_func();
            cmd = -1;
          break;
          case SMF_EVT_CLOCK:
            if( (len=memcpy_fromtmpb( buf+1, 4, buffer+ofs, count-ofs ))<0 )
                return count;
            ofs+=len;
            total_ofs+=4;
            buf[0] = cmd;
            write_torb( buf, 5 );
            if( towns_seq_mode )
               SMF_play_sub_func();
            cmd = -1;
          break;
          case SMF_EVT_END:
            buf[0] = cmd;
            write_torb( buf, 1 );
            if( towns_seq_mode )
                SMF_play_sub_func();
            cmd = -1;
          break;
          default:
            printk( DEVICE_NAME ": error cmd=%x(pos=%8lx)\n", cmd_bak , total_ofs );
            printk( "        revious cmd=%x(pos=%8lx)\n", (u_char)bcmd, b_t_ofs );
            SMF_play_stop();
            return( -EINVAL );
        }
    }
    return count;
}

int towns_seq_ioctl( unsigned int cmd, unsigned long arg )
{
    switch( cmd ){
      case FMMSTOP:
        SMF_fm_timer_a_set(0,48,120);
        towns_seq_status = INITIALIZED;
        SMF_play_stop();
        midi_release();
        return 0;
      case FMMPMODE:
        towns_seq_mode = arg;
        return 0;
      case FMMIMODE:
        towns_seq_intr = arg;
        return 0;
      default:
        return -EINVAL;
    }
}

void towns_seq_init(void)
{
    towns_seq_status = INITIALIZED;
}
