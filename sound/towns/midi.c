// SPDX-License-Identifier: GPL-2.0-only
/********************************

   FM-TOWNS midi device driver
                Written by (yama)

*********************************/
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/tty.h>
#include <linux/signal.h>
#include <linux/errno.h>
#include <linux/spinlock.h>
#include <linux/types.h>
#include <linux/uaccess.h>

#include <asm/io.h>
#include <asm/segment.h>
#include <asm/irq.h>

#include <linux/string.h>
#include <linux/fmmidi.h>

#include "driver.h"
#define  MIDI
#include "midi.h"
#include "timer.h"


/* MIDI device */
static int driver_status = UNAVAILABLE;
static u_char buff[256];
static int intport = 0x0E70;	/* 1993,12.30. added by S.Nomura */

static DEFINE_SPINLOCK(midi_lock);

int midi_open( struct inode *inode, struct file *file)
{

    if( driver_status == UNAVAILABLE )
        return -ENODEV;
    else if( driver_status == OPENED )
        return -EBUSY;

    MID_init();
    MID_setPort( iminor(inode) & 0x07 );
    driver_status = OPENED;

    return 0;
}

void midi_release(void)
{

    driver_status = INITIALIZED;
}

int midi_write( struct inode *inode, struct file *file,
                         const char __user *buffer, int count )
{
    int i, offset=0;

    for( i=0; i<count; i++ ){
        get_user(buff[offset++], (char __user *)(buffer+i));
        if( offset == 256 ){
            MID_send( buff, 256 );
            offset = 0;
        }
    }
    if( offset > 0 ){
        MID_send( buff, offset );
    }
    return i;
}


/******************************

  Mid-Low level MIDI handler:
  original making by TaroPyon, HONESE.
  Thanks a lot !(^_^)

******************************/
/*  :*****************************************************************
    :    MIDI制御
    :*****************************************************************
*/

static char *card_name[] = {
    "[A][B]",
    "[C][D]",
    "[E][F]",
    "[G][H]",
    "'TOWS the II' special [A][B]"
};

#define INPB(adr)        inb(adr)
#define OUTB(adr,dat)    outb(dat,adr)

typedef struct
{   unsigned char   voice[16][128];
} NOTEONTBL_T;

static  NOTEONTBL_T NoteTbl[MID_PORT_MAX];

#define PORTCNV(port)   (MidPortTbl[port&0xFF])
unsigned char   MidPortTbl[256];

struct  pmidiReg_t
{   unsigned short  datReg1, cmdReg1;
    unsigned short  datReg2, cmdReg2;
    unsigned short  fifoDat, fifoReg;
};

static  struct  pmidiReg_t  PregTbl[] =
{   {   0x0E50, 0x0E51,     /* MIIDカード1 [A],[B]  */
        0x0E54, 0x0E55,
        0x0E52, 0x0E53
    },
    {   0x0E58, 0x0E59,     /* MIDIカード2 [C],[D]  */
        0x0E5C, 0x0E5D,
        0x0E5A, 0x0E5B
    },
    {   0x0E60, 0x0E61,     /* MIDIカード3 [E],[F]  */
        0x0E64, 0x0E65,
        0x0E62, 0x0E63,
    },
    {   0x0E68, 0x0E69,     /* MIDIカード3 [G],[H]  */
        0x0E6C, 0x0E6D,
        0x0E6A, 0x0E6B
    },
    {   0x04A8, 0x04A9,     /* 2代目専用MIDI-1 [A] [B]  */
        0x04AC, 0x04AD,
        0x04AA, 0x04AB
    }
};

struct  lmidiReg_t
{
    unsigned short  fifoDat, fifoReg;
    unsigned short  datReg, cmdReg;
    unsigned char   runStt;
};

struct  lmidiReg_t  RegTbl[10];

static  int     midi_io_chk(int port)
{
    int     i;
    int     cmdReg, fifoReg;

    fifoReg = PregTbl[port].fifoReg;
    for ( i = 0; i < 2; ++i )
    {   cmdReg = (i == 0) ? PregTbl[port].cmdReg1 : PregTbl[port].cmdReg2;
        OUTB(cmdReg,0x00);  /* 初期化   */
        snd_io_wait();
        OUTB(cmdReg,0x00);
        snd_io_wait();
        OUTB(cmdReg,0x00);
        snd_io_wait();
        OUTB(cmdReg,0x40);  /* モードレジスタ選択   */
        snd_io_wait();
        OUTB(cmdReg,0x4E);  /* 非同期通信, stop bit=1 len=8 speed=31.25Kbps */ 
        snd_io_wait();
        OUTB(cmdReg,0x37);
        snd_io_wait();
    }
    OUTB(fifoReg,0x01); /* FIFO許可 */

    return  INPB(PregTbl[port].cmdReg1);
}

static  void    setMidiTbl( struct lmidiReg_t *lm, int port )
{
    lm[0].fifoDat = PregTbl[port].fifoDat;
    lm[0].fifoReg = PregTbl[port].fifoReg;
    lm[0].datReg  = PregTbl[port].datReg1;
    lm[0].cmdReg  = PregTbl[port].cmdReg1;
    lm[0].runStt  = 0;

    lm[1].fifoDat = PregTbl[port].fifoDat;
    lm[1].fifoReg = PregTbl[port].fifoReg;
    lm[1].datReg  = PregTbl[port].datReg2;
    lm[1].cmdReg  = PregTbl[port].cmdReg2;
    lm[1].runStt  = 0;
}

int     MID_sysInit(void)
{
    int     i;
    char    flag = 1;
    unsigned long flags;

    /* MIDIポートテーブル設定    */
    for ( i = 0; i < 256; i++ )
        MidPortTbl[i] = i;

    spin_lock_irqsave(&midi_lock, flags);
    OUTB(0x04A0,0x00);  /* MIDI送信割り込み マスク */
    OUTB(0x04A1,0x00);  /* MIDI受信割り込み マスク */

    OUTB(0x0E70,0x00);  /* MIDI送信割り込み マスク */
    OUTB(0x0E71,0x00);  /* MIDI受信割り込み マスク */

    memset( NoteTbl, 0, sizeof(NOTEONTBL_T) * MID_PORT_MAX);

    printk(KERN_INFO "MIDI card searching..." );
    for ( i = 0; i < 5; ++i )
    {   if ( midi_io_chk(i) != 0xFF ){
            if( flag ){
                printk( "found:" );
                midi_port = i;
            }
            printk( "%s ", card_name[i] );
            flag = 0;
        }
    }
    if ( flag ){
        printk( "MIDI card not found.\n" );
	spin_unlock_irqrestore(&midi_lock, flags);
        return (-1);
    }

    if ( midi_io_chk(4) != 0xFF )
    {   /* FMT-401 2代目専用MIDIカード    */
	intport = 0x04A0;
        printk( "\n" KERN_INFO DEVICE_NAME ":'TOWNS the II' special card detected.\n"
                "        Primary MIDI port is changed to this." );
        setMidiTbl( &RegTbl[0], 4 );
        for ( i = 0; i < 4; ++i )
            setMidiTbl( &RegTbl[(i+1)*2], i );
    } else
    {   for ( i = 0; i < 5; ++i )
            setMidiTbl( &RegTbl[i*2], i );
    }
    printk( "\n" );
    spin_unlock_irqrestore(&midi_lock, flags);
    driver_status = INITIALIZED;
    return (0);
}

void MID_sysEnd(void)
{
    /* MID_playStop(); */
}
int  MID_setPort( int port )
{
    midi_port = PORTCNV( port );
    return 0;
}


/* interrupt-driven type midi send routine make by (yama) */
#define MIDI_BUF_SIZ 2048
static char dat[MIDI_BUF_SIZ];
static int top=0,end=0,len=0;
static int intr_flg=0,in_intr=0;
static int cmdReg, datReg, fifoDat, fifoReg, flg;

int  MID_init( void )
{
    unsigned long flags;

    spin_lock_irqsave(&midi_lock, flags);
    top = end = len = 0;
    spin_unlock_irqrestore(&midi_lock, flags);

    return 0;
}

int  MID_send( char *buf, size_t siz )
{
    register int ch;
    unsigned long flags;

    if ( midi_port < 0 || midi_port > 8 )
        return (-1);

    fifoDat = RegTbl[midi_port].fifoDat;
    fifoReg = RegTbl[midi_port].fifoReg;
    cmdReg  = RegTbl[midi_port].cmdReg;
    datReg  = RegTbl[midi_port].datReg;
    flg = 1<<midi_port;

    while ( siz-- > 0 )
    {   ch = (*buf++) & 0xFF;
        if ( ch >= 0x80 && ch < 0xF0 )
        {   /* ランニングステータス有効範囲 */
            if ( RegTbl[midi_port].runStt == ch )
                continue;
        } else if ( ch >= 0xF0 )
            RegTbl[midi_port].runStt = 0;

        if( (INPB(fifoReg) & 2) == 0 ){
            INPB(fifoDat);  /* dummy read   */
        }

        spin_lock_irqsave(&midi_lock, flags);
        if( len < MIDI_BUF_SIZ ){
            len++;
            dat[end] = ch;
            end = (end+1) % MIDI_BUF_SIZ;
            if( !(intr_flg & flg) ){
                intr_flg |= flg;
                OUTB(intport,intr_flg);  /* MIDI送信割り込み マスク */
            }
	    spin_unlock_irqrestore(&midi_lock, flags);
        }else{
	    spin_unlock_irqrestore(&midi_lock, flags);
            printk( DEVICE_NAME ":Oops! MIDI buffer overflow!\n" );
        }
    }
    return (0);
}
void MID_intr_func(void)
{
    register int sts;
    int data;
    unsigned long flags;

/* 0xE70,1: aaaa|iiii|oooo|oooo
            ^    ^    ^Output interrupt(A-H) (R)0:occur (W)1:enable
            |    |Input interupt(A-D) (R)0:occur (W)1:enable
            |??Foot pedal(A-D) (R)0:occur (W)1:enable      */

    spin_lock_irqsave(&midi_lock, flags);
    sts = (~inw(intport)) & 0x0F;
    if( in_intr == 0 ){
        in_intr++;
        if( len > 0 ){
            len--;
            data = dat[top];
            top = (top+1) % MIDI_BUF_SIZ;
            if( len == 0 ){
                intr_flg ^= sts;
                OUTB(intport,intr_flg);  /* MIDI送信割り込み マスク */
            }
	    spin_unlock_irqrestore(&midi_lock, flags);
#if 0
            do{
                do{
                    OUTB(fifoReg,1);                /* 転送許可     */
                }while( (ret=INPB(fifoReg)) & 1 );
                OUTB(fifoReg,ret);                /* 転送禁止     */
            }while( INPB(fifoReg) & 1 );
#else
            OUTB(fifoReg,0);                /* 転送禁止     */
            while( INPB(fifoReg) & 1 )
                ;
#endif
            OUTB(datReg,data);          /* データ送信   */
            OUTB(fifoReg,1);                /* 転送許可     */
        
        }else{
            intr_flg ^= sts;
            OUTB(intport,intr_flg);  /* MIDI送信割り込み マスク */
	    spin_unlock_irqrestore(&midi_lock, flags);
        }
        in_intr--;
    } else {
	spin_unlock_irqrestore(&midi_lock, flags);
    }
}




/* Mid level functions. */
void    MID_allNoteoff(void)
{
    int     port, i, ch;
    char    tmp[3] = {0,0,0};

    for ( port = 0; port < MID_PORT_MAX; ++port )
    {   for ( ch = 0; ch < 16; ++ch )
        {   for ( i = 0; i <128; ++i )
            {   if ( NoteTbl[port].voice[ch][i] > 0 )
                {   tmp[0] =  MID_NOTEON | ch;
                    tmp[1] = i;
                /*  tmp[2] = 0; */
                    MID_send( tmp, 3 );
                    if ( NoteTbl[port].voice[ch][i] > 0 )
                        --NoteTbl[port].voice[ch][i];
                }
            }
        }
    }
}

/*  :*****************************************************************
    :   ノートオン (3 bytes)
    :*****************************************************************
*/
void    MID_noteon( char *buf )
{
    int     ch;

    ch   = buf[0] & 0x0F;
    if ( buf[2] == 0 )
    {   /* NOTE OFF */
        MID_send( buf, 3 );
        if ( NoteTbl[midi_port].voice[ch][(int)buf[1]] > 0 )
            --NoteTbl[midi_port].voice[ch][(int)buf[1]];
    } else
    {   /* NOTE ON  */
        ++NoteTbl[midi_port].voice[ch][(int)buf[1]];
        MID_send( buf, 3 );
    }
}

/*  :*****************************************************************
    :   ノートオフ (3 bytes)
    :*****************************************************************
*/
void    MID_noteoff( char *buf )
{
    int     ch;

    ch   = buf[0] & 0x0F;
    MID_send( buf, 3 );
    if ( NoteTbl[midi_port].voice[ch][(int)buf[1]] > 0 )
        --NoteTbl[midi_port].voice[ch][(int)buf[1]];
}


void    MID_polyphonicAfterTouch( char *buf )
{
    MID_send( buf, 3 );
}

void    MID_contorollChange( char *buf )
{
    MID_send( buf, 3 );
}

void    MID_programChange( char *buf )
{
    MID_send( buf, 2 );
}

void    MID_channelAfterTouch( char *buf )
{
    MID_send( buf, 2 );
}

void    MID_pitchBend( char *buf )
{
    MID_send( buf, 3 );
}

void    MID_exclusive( char *buf, size_t len)
{
    MID_send( "\xF0",1 );
    MID_send( buf,len );
}

void    MID_putc( int ch )
{
    char    tmp[1] = {ch};
    MID_send( tmp,1 );
}

