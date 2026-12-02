// SPDX-License-Identifier: GPL-2.0-only
#ifndef _MIDI_H
#define _MIDI_H

#include <linux/types.h>

#ifdef MIDI
  int midi_port;
#else
  extern int midi_port;
#endif

/********** midi.h **********/

#define MID_PORT_MAX              (16)

#define MID_NOTEOFF               0x80  /* ノートオフ                    */
#define MID_NOTEON                0x90  /* ノートオン                    */
#define MID_POLYPHONICAFTERTOUCH  0xA0  /* ポリフォニックアフタータッチ  */
#define MID_CONTOROLLCHANGE       0xB0  /* コントロールチェンジ          */
#define MID_PROGRAMCHANGE         0xC0  /* プログラムチェンジ            */
#define MID_CHANNELAFTERTOUCH     0xD0  /* チャンネルアフタータッチ      */
#define MID_PITCHBEND             0xE0  /* ピッチベンドチェンジ          */



/*    "midictrl.c"    ------------------------------------------------*/
int    MID_sysInit(void);
void   MID_sysEnd(void);
int    MID_setPort( int port );
void   MID_intr_func(void);
int    MID_init(void);

int    MID_send( char *buf, size_t siz );
void   MID_allNoteoff(void);
void   MID_noteon( char *buf );
void   MID_noteoff( char *buf );
void   MID_polyphonicAfterTouch( char *buf );
void   MID_contorollChange( char *buf );
void   MID_programChange( char *buf );
void   MID_channelAfterTouch( char *buf );
void   MID_pitchBend( char *buf );
void   MID_exclusive( char *buf, size_t len);
void   MID_putc( int ch );

/*    "midplay.c"    ----------------------------------------------------*/
int    MID_playStart( char *fn );
int    MID_playStop(void);
int    MID_playStatFlag(void);

#endif
