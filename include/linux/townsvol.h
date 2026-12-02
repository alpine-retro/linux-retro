// SPDX-License-Identifier: GPL-2.0-only
/***************************************************************************
 *	townsvol.h: 電子ボリューム・ミュートレジスタ制御
 *	
 *		Date. 1996/10/23 -- 1996/01/05
 *			Programed by Nobuyuki Maruichi
 *	補足
 *		TAB SIZE=4
 ***************************************************************************/

#ifndef _TOWNS_VOLUME
#define _TOWNS_VOLUME

#ifdef __KERNEL__
/***************************************************************************
 *	TownsVolumeType: 
 *	識別子
 *		busy:			排他制御用のバッファ（未使用）
 *		pcm16enable:	16bit PCM 有効フラグ
 *		enableDevMask:	制御可能デバイス
 *		recordableMask:	録音可能デバイス
 *		stereoDevices:	ステレオデバイス
 ***************************************************************************/
typedef enum VolumeType {
	LINE_L = 0, LINE_R, 			/* ライン入力 (L, R) */
	ADDA_L, ADDA_R, 				/* ＡＤ‐ＤＡ (L, R) */
	CDDA_L, CDDA_R, 				/* ＣＤ‐ＤＡ (L, R) */
	MIC_IN, MODEMI,					/* マイク入力／モデム */
	TOTALM, PCM8MU, FMMUTE, 
	NONE
} TownsVolumeType;

/***************************************************************************
 *	TownsMixerInfo: 
 *	メンバー
 *		busy:			排他制御用のバッファ（未使用）
 *		pcm16enable:	16bit PCM 有効フラグ
 *		enableDevMask:	制御可能デバイス
 *		recordableMask:	録音可能デバイス
 *		stereoDevices:	ステレオデバイス
 ***************************************************************************/
typedef struct sound_mixer {
	int busy;
	int pcm16enable;
	int enableDevMask;
	int recordableMask;
	int stereoDevices;
} TownsMixerInfo;

# define TOWNS_EVOL_MIN	LINE_L
# define TOWNS_EVOL_MAX	MODEMI
# define TOWNS_MUTE_MIN	TOTALM
# define TOWNS_MUTE_MAX	FMMUTE

#endif /*__KERNEL__*/

/************************************************
 *	設定されるボリュームレベル
 *		VolumeLevel: ボリュームレベル（0〜100）
 ************************************************/
typedef int VolumeLevel;

/*************************************************************
 *	Towns のボリュームレベル
 *		TownsVolume66Level: ボリュームレベル（0〜65/66段階）
 *		TownsVolume2Level:	ボリュームレベル（0〜1/2段階）
 *************************************************************/
typedef int TownsVolume66Level;
typedef int TownsVolume2Level;

/****************************************************************
 *	ボリュームレベルの DATA レジスタ設定値
 *		TownsVolumeIoValue:	DATA レジスタ設定値（0〜63/64段階）
 ****************************************************************/
typedef int TownsVolumeIoValue;

/*****************************************************************
 *	ボリュームの COM レジスタのマスクビット
 *		GAIN_MINUS32: このビットがセットのとき、-32dB
 *		GAIN_ZERO_DB: このビットがセットのとき、 0 dB
 *		MIXER_ENABLE: このビットがクリアのとき、-∞dB
 *		MIXER_CHANEL: 電子ボリュームのチャンネルを設定するビット
 *****************************************************************/
#define	GAIN_MINUS32	0x10
#define	GAIN_ZERO_DB	0x08
#define	MIXER_ENABLE	0x04
#define	MIXER_CHANEL	0x03

/*********************************
 *	Towns ボリューム制御用の定数
 *
 *********************************/
#define	MINIMUM_LEVEL_MUTE	0	/* -∞ dB */
#define	MINIMUM_LEVEL_1		1	/* -32 dB */
#define	MINIMUM_LEVEL_2		2	/* -31.5 dB */
#define	MAXIMUM_LEVEL		65	/*  0 dB */

#define	MINIMUM_VALUE		0	/* -31.5 dB */
#define	MAXIMUM_VALUE		63	/*  0 dB */

/*********************************
 *	マクロ定義
 *********************************/
#define mb87078ToLevel(com, data)	\
	(((com & MIXER_ENABLE) == MIXER_ENABLE)?			\
		((com & GAIN_MINUS32)?(MINIMUM_LEVEL_1):		\
			((com & GAIN_ZERO_DB)?(MAXIMUM_LEVEL):		\
				((data & 0x3f) + MINIMUM_LEVEL_2))):(MINIMUM_LEVEL_MUTE))

#define toMb87078Com(value)	\
		((value == MINIMUM_LEVEL_MUTE)?(0x00):	\
			((value == MINIMUM_LEVEL_1)?(GAIN_MINUS32 | MIXER_ENABLE):	\
					((value >= MINIMUM_LEVEL_2)?(MIXER_ENABLE):(0))))

#define toMb87078Data(value)	\
			((value >= MINIMUM_LEVEL_2)?(value - MINIMUM_LEVEL_2):(0))

#define USStoTowns66(v)	((v) * MAXIMUM_LEVEL / 100)
#define USStoTowns2(v)	((v) >= 50)
#define Towns66toUSS(v)	(((v) * 100)/MAXIMUM_LEVEL + ((((v) * 100) % MAXIMUM_LEVEL) > 0))
#define Towns2toUSS(v)	(((v) > 0)?(50):(0))

#define TOWNS_MUTE_DEVICES	(0x19)	/* pcm & synth & master */

#define TSOUND_DEVICE_LABELS	{"Mute ", "Bass ", "Trebl", "Synth", "Pcm  ", "Spkr ", "Line ", \
				 "Mic  ", "CD   ", "Mix  ", "Pcm16", "Rec  ", "IGain", "OGain", \
				 "Modem", "Line2", "Line3"}

#define TSOUND_DEVICE_NAMES	{"mute", "bass", "treble", "synth", "pcm", "speaker", "line", \
				 "mic", "cd", "mix", "pcm16", "rec", "igain", "ogain", \
				 "modem", "line2", "line3"}

#ifdef __KERNEL__
/*********************************
 *	プロトタイプ宣言
 *********************************/
void towns_mixer_init(void);
int towns_mixer_open(struct inode *inode, struct file *file);
int towns_mixer_release(struct inode *inode, struct file *file);
int towns_mixer_ioctl(u_int cmd, u_long arg);
#endif /*__KERNEL__*/

#endif	/*_TOWNS_VOLUME*/

