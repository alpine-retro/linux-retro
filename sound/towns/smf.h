// SPDX-License-Identifier: GPL-2.0-only
#ifndef _SMF_H
#define _SMF_H

#ifdef  SMFPLAY
#   define  EXT
#   define  INI(p)  p
    unsigned char   SmfDefPort = 0; /* デフォルト出力ポート */
#else
#   define  EXT     extern
#   define  INI(p)
    extern  unsigned char   SmfDefPort;
#endif

/*** ブロック定義 ***/
#define SMF_BLKTYPE_LEN     (4)
#define SMF_BLK_HEADER      "MThd"          /* ヘッダブロック */
#define SMF_HEADERBLK_LEN   (6)
#define SMF_BLK_TRACK       "MTrk"          /* トラックブロック */

#define SMF_FORMAT0         0               /* フォーマット０ */
#define SMF_FORMAT1         1               /* フォーマット１ */
#define SMF_FORMAT2         2               /* フォーマット２ */

/*** トラックデータイベント ***/

#define SMF_TRK_SYSEX1      0xF0        /* システムエクスクルーシブイベント */
#define SMF_TRK_SYSEX2      0xF7        /* システムエクスクルーシブイベント */
#define SMF_TRK_META        0xFF        /* メタイベント                     */

/*** メタイベント ***/

#define SMF_MET_SEQNO       0x00        /* シーケンスナンバー           */
#define SMF_MET_TEXT        0x01        /* テキストイベント             */
#define SMF_MET_COPYRIGHT   0x02        /* 著作権表示                   */
#define SMF_MET_SEQNAME     0x03        /* シーケンス名またはトラック名 */
#define SMF_MET_INSTNAME    0x04        /* 楽器名                       */
#define SMF_MET_WORDS       0x05        /* 歌詞                         */
#define SMF_MET_MARKE       0x06        /* マーカー                     */
#define SMF_MET_CUEPOINT    0x07        /* キューポイント               */
#define SMF_MET_MIDIPORT    0x21        /* 出力ポート変更？？？？？     */
#define SMF_MET_ENDOFTRK    0x2F        /* トラックの終わり             */
#define SMF_MET_TEMPO       0x51        /* テンポ設定                   */
#define SMF_MET_SMPTE       0x54        /* SMPTEオフセット              */
#define SMF_MET_SIGNATURE   0x58        /* 拍子記号                     */
#define SMF_MET_KEY         0x59        /* 調号                         */
#define SMF_MET_SPECIAL     0x7F        /* シーケンサ特定メタイベント   */

#define SMF_EVT_MIDI        0
#define SMF_EVT_SYSEX       1
#define SMF_EVT_META        2

#define SMF_EVT_CLOCK       254
#define SMF_EVT_END         255


typedef unsigned int    SMFTIME_T;
typedef int             SMFVAL_T;

typedef struct
{
    short       division;           /* 四分音符の分解能         */
    char        endFlag;
    char        intIgnore;
    char        pauseFlag;
    SMFTIME_T   intClock;
    SMFTIME_T   playClock;
    SMFTIME_T   measDtClock;    /* 1小節分のクロック数          */
    SMFTIME_T   measClock;      /* 小節の先頭からの経過クロック */
    short       meas;           /* 小節                         */
    short       tempo;          /* テンポ                       */
    unsigned char sign_n, sign_d; /* 拍子 分子/分母               */
} SMFPLAY_T;

EXT SMFPLAY_T   SmfPlay;

#define SMF_play_stat_flag()    (!SmfPlay.endFlag)
#define SMF_play_get_clock()    (SmfPlay.playClock)

/*  "smfplay.c"     ------------------------------------------------*/
int     SMF_fm_timer_a_set( int sw, int division, int tempo );
int     SMF_play( int division );
void    SMF_play_stop(void);
void    SMF_play_int_func(void);
void    SMF_play_sub_func(void);

/*  "smf010.c"      ------------------------------------------------*/
/* int         SMF_load( char *fn, SMFCTRL_T *smfCtrl );
void        SMF_free( SMFCTRL_T *smfCtrl);
SMFTRK_T    *SMF_dupTrack( SMFCTRL_T *smfCtrl );
SMFVAL_T    SMF_getVar( SMFTRK_T *smfTrk, int flg);
void        SMF_putVar( SMFVAL_T n, SMFTRK_T *smfTrk);
int         SMF_getEvent( SMFTRK_T *smfTrk, SMFEVT_T *smfEv); */

#undef  INI
#undef  EXT
#endif
