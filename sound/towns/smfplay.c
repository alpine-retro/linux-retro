// SPDX-License-Identifier: GPL-2.0-only
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/signal.h>
#include <linux/errno.h>
#include <linux/spinlock.h>

#include <asm/io.h>
#include <asm/segment.h>
#include <asm/irq.h>

#include <linux/fmmidi.h>
#include    "timer.h"
#include    "seq.h"
#include    "midi.h"
#define     SMFPLAY
#include    "smf.h"
#include    "gs.h"

static int timestamp=0;
static clock_t timer=0;
static int cmd;
static u_char buf[256];

static int Running=0;

extern int towns_seq_mode;
extern int towns_seq_intr;

static DEFINE_SPINLOCK(smf_lock);

/*  :*****************************************************************
    :   割り出し処理関数
    :   （演奏処理）
    :*****************************************************************
*/
void    SMF_play_sub_func(void)
{
    register SMFTIME_T   intClock;
    SMFVAL_T        wk;
    int             len,ret;
    unsigned long flags;

    if ( SmfPlay.intIgnore || SmfPlay.pauseFlag )
        return;

    spin_lock_irqsave(&smf_lock, flags);
    if( Running ){
	spin_unlock_irqrestore(&smf_lock, flags);
        return;
    }
    Running=1;
    spin_unlock_irqrestore(&smf_lock, flags);

    intClock = SmfPlay.intClock;
    if ( intClock > 0 ){
        SmfPlay.measClock += intClock;
        if( SmfPlay.playClock + intClock
          > SmfPlay.measClock + SmfPlay.measDtClock ){
            ++SmfPlay.meas;
            SmfPlay.measClock += SmfPlay.measDtClock;
        }

        for(;;){
            if( timestamp > SmfPlay.playClock + intClock )
                break;

            if( (cmd = get_rb_byte()) > 255 ){
                break;
            }
            /* printk( "cmd =%2x ", cmd ); */
            /* port = smfTrk->midiPort; */
            switch ( cmd ){
              case SMF_EVT_MIDI:
                if( (ret=read_fromrb( buf, 3 )) != 3 ){
                    printk( "cmd=%d  err ret=%2x ", cmd, ret );
                    printk( DEVICE_NAME ": Oops! Clock timeover,"
                            " though Data doesn't arrive yet!\n" );
                    SMF_play_stop();
                    break;
                }
                switch( buf[0] & 0xF0 ){
                  case    MID_NOTEOFF:
                    MID_noteoff(buf);
                    break;
                  case    MID_NOTEON:
                    MID_noteon(buf);
                    break;
                  case    MID_POLYPHONICAFTERTOUCH:
                    MID_polyphonicAfterTouch(buf);
                    break;
                  case    MID_CONTOROLLCHANGE:
                    MID_contorollChange(buf);
                    break;
                  case    MID_PROGRAMCHANGE:
                    MID_programChange(buf);
                    break;
                  case    MID_CHANNELAFTERTOUCH:
                    MID_channelAfterTouch(buf);
                    break;
                  case    MID_PITCHBEND:
                    MID_pitchBend(buf);
                    break;
                }
                break;
              case SMF_EVT_SYSEX:
                if( (ret=read_fromrb( (char *)&len, 4 )) != 4 ){
                    printk( "cmd=%d  err ret=%2x ", cmd, ret );
                    printk( DEVICE_NAME ": Oops! Clock timeover,"
                            " though Data doesn't arrive yet!\n" );
                    SMF_play_stop();
                    break;
                }
                if( (ret=read_fromrb( buf, len )) != len ){
                    printk( "cmd=%d  err ret=%2x ", cmd, ret );
                    printk( DEVICE_NAME ": Oops! Clock timeover,"
                            " though Data doesn't arrive yet!\n" );
                    SMF_play_stop();
                    break;
                }
                MID_exclusive(buf, len);
                break;
              case SMF_EVT_META:
                if( (ret=read_fromrb( buf, 5 )) != 5 ){
                    printk( "cmd=%d  err ret=%2x ", cmd, ret );
                    printk( DEVICE_NAME ": Oops! Clock timeover,"
                            " though Data doesn't arrive yet!\n" );
                    SMF_play_stop();
                    break;
                }
                switch ( buf[0] ){
                  case SMF_MET_SEQNAME:
                  case SMF_MET_TEXT:
                    break;
                  case SMF_MET_COPYRIGHT:
                    break;
                  case SMF_MET_MIDIPORT:
                    MID_setPort(buf[1]);
                    break;
                  case SMF_MET_TEMPO:
                    wk = (buf[1]&0xFF)*65536
                       + (buf[2]&0xFF)*256
                       + (buf[3]&0xFF);
                    if( wk != 0 ){
                        SmfPlay.tempo = (int)60000000/wk;
                        SMF_fm_timer_a_set( 0xFF,
                            SmfPlay.division, SmfPlay.tempo );
                    }
                    break;
                  case SMF_MET_SIGNATURE:
                    SmfPlay.sign_n = (unsigned char)buf[1];
                    SmfPlay.sign_d = 2<<((unsigned char)buf[2]-1);
                    SmfPlay.measDtClock = SmfPlay.division
                                        * SmfPlay.sign_n
                                        / SmfPlay.sign_d;
                    SmfPlay.measClock = timestamp
                                      - (SmfPlay.playClock + intClock);
                    break;
                  /* case SMF_MET_ENDOFTRK:
                    smfTrk->endf = 1;
                    break; */
                }
                break;
              case SMF_EVT_CLOCK:
                if( (ret=read_fromrb( (char *)&timestamp, 4 )) != 4 ){
                    printk( "cmd=%d  err ret=%2x ", cmd, ret );
                    printk( DEVICE_NAME ": Oops! Clock timeover,"
                            " though Data doesn't arrive yet!\n" );
                    SMF_play_stop();
                    break;
                }
                break;
              case SMF_EVT_END:
                SmfPlay.intIgnore = 1;
                SmfPlay.endFlag   = 1;
                break;
            }
        }
        SmfPlay.intClock -= intClock;
        SmfPlay.playClock += intClock;
	/* printk( " done.\n" ); */
    }
    Running=0;
}

/*  :*****************************************************************
    :   割り込み処理関数
    :   （クロック管理）
    :*****************************************************************
*/
void    SMF_play_int_func(void)
{
    timer++;

    if ( SmfPlay.pauseFlag )
        return;

    if( towns_seq_intr ){
        if(  ++SmfPlay.intClock > 5000 ){
            printk( DEVICE_NAME ": Intr count timeover. Playback abort.\n" );
            SMF_fm_timer_a_set( 0, 48, 120 );
            SMF_play_stop();
        }
    }else{
        SmfPlay.intClock += GS_pt_getClock(timer);
        if(  SmfPlay.intClock > 0 ){
            if( !towns_seq_mode ){
                SMF_play_sub_func();
            }
        }
    }
    towns_seq_interrupt_func();
}

/*  sw == 0 停止    */
int     SMF_fm_timer_a_set( int sw, int division, int tempo )
{
    int     count;

    if( towns_seq_intr ){
        /*  tm [ms] = 12 * (1024-count) * 12 / 8000 [Mz];   */
        /*  count = 1024-(8000 * Tm )/(12*12);  */
        /*  Tm = (60000/tempo) / devision       */

        count = 1024 - (8000 * 60000) / (tempo * division * 12*12);
        /* printk( "div=%d tempo=%d count=%d\n", division, tempo, count ); */
        return  fm_timer_a_set( sw, count );
    }else{
        GS_pt_init( timer );
        /* tm[ms] = 1000/FM_CLOCK_TCK : fixed */
        count = 1024 - (8000 * (1000/FM_CLOCK_TCK)) / (12*12);
        fm_timer_a_set( sw, count );
        GS_pt_tempo_set( division, tempo );
        return 0;
    }
}


/*  :*****************************************************************
    :   スタンダードMIDIファイルの演奏
    :*****************************************************************
*/
int     SMF_play( int division )
{
    SmfPlay.division     = division;

    SmfPlay.endFlag      = 0;
    SmfPlay.intIgnore    = 0;
    SmfPlay.pauseFlag    = 0;
    SmfPlay.intClock     = 0;
    SmfPlay.playClock    = 0;
    SmfPlay.measDtClock  = 0;
    SmfPlay.measClock    = 0;
    SmfPlay.tempo        = 120;
    SmfPlay.sign_n       = 4;
    SmfPlay.sign_d       = 4;
    SmfPlay.measDtClock  = SmfPlay.division * SmfPlay.sign_n / SmfPlay.sign_d;
    SmfPlay.measClock    = 0;

    timestamp = 0;
    /* int_timer_a_set(SMF_play_int_func); */        /* タイマＡ割り込み登録 */
    SMF_fm_timer_a_set(0,SmfPlay.division, SmfPlay.tempo);
    /* SND_int_timer_sub_set(SMF_play_sub_func); */  /* タイマ割り出しの登録 */
    fm_timer_a_start();

    return (0);
}


void    SMF_play_stop(void)
{
    SmfPlay.intIgnore = 1;
    SmfPlay.endFlag   = 1;
    MID_allNoteoff();
    towns_seq_interrupt_func();
}

