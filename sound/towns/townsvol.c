// SPDX-License-Identifier: GPL-2.0-only
/***************************************************************************
 *	townsvol.c: 電子ボリューム・ミュートレジスタ制御
 *	
 *		Date. 1996/10/23 -- 1996/12/30
 *			Programed by Nobuyuki Maruichi
 *	補足
 *		TAB SIZE=4
 ***************************************************************************/
 
#include <linux/wait.h>

#include <linux/sched.h>
#include <asm/io.h>

#ifndef EOF
#define EOF (-1)
#endif

#include <linux/pcm.h>
#include <linux/soundcard.h>
#include <linux/townsvol.h>

#define NR_CHAN	       8

#define	FALSE		0
#define	TRUE		1

/*#deine TOWNS_MIXER_IS_LOCK_DEV */

static int modify_counter = 0;

/***************************************************************************
 *	TownsMixerInfo: 
 *	メンバー
 *		busy:			排他制御用のバッファ（未使用）
 *		pcm16enable:	16bit PCM 有効フラグ
 *		enableDevMask:	制御可能デバイス
 *		recordableMask:	録音可能デバイス
 *		stereoDevices:	ステレオデバイス
 ***************************************************************************/
TownsMixerInfo townsSystemMixer;

/***************************************************************************
 *	TownsMb87078: MB87078（電子ボリューム）に関する情報
 *	メンバー
 *		creg:	COM レジスタ・ポートの I/O アドレス
 *		dreg:	DATAレジスタ・ポートの I/O アドレス
 *		chan:	チャンネル番号
 *		creg_mask: COM レジスタ・ポートの有効なデータだけを取り出すビット
 *		dreg_mask: DATAレジスタ・ポートの有効なデータだけを取り出すビット
 ***************************************************************************/
typedef struct {
	int creg;
	int dreg;
	int chan;
	int creg_mask;
	int dreg_mask;
} TownsMb87078;

/***************************************************************************
 *	townsVolChanel 配列: 
 *		ライン入力　（左／右）
 *		16bit-PCM 　（左／右）
 *		CDオーディオ（左／右）
 *		マイク入力（モノラル）
 *		モデム入力（モノラル）
 ***************************************************************************/
static TownsMb87078 townsVolChanel[NR_CHAN] = {
	{ VOLUME_1_COM, VOLUME_1_DATA, 0, 0x1f, 0x3f},		/* Linein (Left) */
	{ VOLUME_1_COM, VOLUME_1_DATA, 1, 0x1f, 0x3f},		/* Linein (Right) */
	{ VOLUME_1_COM, VOLUME_1_DATA, 2, 0x1f, 0x3f},		/* AD-DA(Left) */
	{ VOLUME_1_COM, VOLUME_1_DATA, 3, 0x1f, 0x3f},		/* AD-DA(Right) */
	{ VOLUME_2_COM, VOLUME_2_DATA, 0, 0x1f, 0x3f},		/* CD-DA (Left) */
	{ VOLUME_2_COM, VOLUME_2_DATA, 1, 0x1f, 0x3f},		/* CD-DA (Right) */
	{ VOLUME_2_COM, VOLUME_2_DATA, 2, 0x1f, 0x3f},		/* Mic */
	{ VOLUME_2_COM, VOLUME_2_DATA, 3, 0x1f, 0x3f},		/* Modem */
};

static TownsMb87078 mb87078volumes[] = {
	{ VOLUME_1_COM, VOLUME_1_DATA, 0x03, 0x1f, 0x3f},		/* Volume-1 */
	{ VOLUME_2_COM, VOLUME_2_DATA, 0x03, 0x1f, 0x3f},		/* Volume-2 */
};

typedef struct volume_info {
	unsigned char data;
	unsigned char com;
	TownsVolume66Level level;
} TownsVolumeBuffer;

TownsVolumeBuffer mb87078buf[NR_CHAN] = {
	{0, 0, 0},					/* Line in (Left) */
	{0, 0, 0},					/* Line in (Right) */
	{0, 0, 0},					/* AD-DA (Left) */
	{0, 0, 0},					/* AD-DA (Right) */
	{0, 0, 0},					/* CD-DA (Left) */
	{0, 0, 0},					/* CD-DA (Right) */
	{0, 0, 0},					/* Mic */
	{0, 0, 0},					/* Modem */
};

typedef struct {
	int andBits;
	int orBits;
} IoSetValues;

typedef struct {
	int ioAdress;
	struct {
		int andBits;
		int on;
		int off;
	} get;
	IoSetValues on;
	IoSetValues off;
} TownsMuteDev;

static const TownsMuteDev townsMutes[] = {
	{ AUDIO_REG, {0x40, 0x40, 0x00}, {0xc0, 0x7f}, {0x80, 0x3f}}, 
	{ AUDIO_CTL, {0x01, 0x01, 0x00}, {0x03, 0x01}, {0x02, 0x00}}, 
	{ AUDIO_CTL, {0x02, 0x02, 0x00}, {0x03, 0x02}, {0x01, 0x00}}, 
};

/***************************************************************************
 *	townsVolmeBuffering: アクセスした電子ボリューム・レジスタ情報を記録する
 *	形式
 *		static void townsVolmeBuffering(int indx, int chan, int vol);
 *	引数
 *		int indx;		アクセスしたボリュームの種類
 *		int chan;		ボリュームＤＡＴＡレジスタ
 *		int vol;		ボリュームＣＯＭレジスタ
 *	説明
 *		
 ***************************************************************************/
static void townsVolmeBuffering(TownsVolumeType indx, 
										int chan, TownsVolumeIoValue vol)
{
	mb87078buf[indx].data  = vol & 0x3f;
	mb87078buf[indx].com   = chan & townsVolChanel[indx].creg_mask;
	mb87078buf[indx].level = 
			mb87078ToLevel(mb87078buf[indx].com, mb87078buf[indx].data);
}

/***************************************************************************
 *	setTownsVolume: ボリュームを設定する
 *	形式
 *		int setTownsVolume(int indx, int volume_level);
 *	引数
 *		TownsVolumeType indx;	ボリュームを設定する対象
 *		TownsVolume66Level volume_level;
 *								ボリュームレベル
 *									0〜65：ボリュームレベル（減衰量）
 *									   0  のとき、　 -∞ [dB] ミュート
 *									   1  のとき、　-32.0[dB]
 *									2〜65 のとき、　-31.5〜0[dB]
 *									0.5 [dB] 毎に設定可
 *	返り値
 *		EOF:	エラー
 *		0:		正常終了
 *	説明
 *		　index 引数には、TownsVolumeType 列挙型の定数を使用する
 *	参照事項
 *		
 ***************************************************************************/
static int setTownsVolume(TownsVolumeType indx, TownsVolume66Level volume_level)
{
	char data;
	char chan;

	if(indx < TOWNS_EVOL_MIN || indx > TOWNS_EVOL_MAX || volume_level < 0) {
		return(-(EINVAL));
	}
	chan = townsVolChanel[indx].chan;
	chan &= ~(GAIN_MINUS32 | GAIN_ZERO_DB | MIXER_ENABLE);
	chan |= toMb87078Com(volume_level);
	data =  toMb87078Data(volume_level);

	/* printk("setTownsVolume:CH%d  COM:%02x / DATA:%02x\n", indx, chan, data); */
	outb_p(chan, townsVolChanel[indx].creg);
	outb_p(data, townsVolChanel[indx].dreg);
	townsVolmeBuffering(indx, chan, data);

	return(0);
}

/***************************************************************************
 *	getTownsVolume: ボリュームを読み取る
 *	形式
 *		TownsVolume66Level getTownsVolume(TownsVolumeType indx);
 *	引数
 *		TownsVolumeType indx;		ボリュームを設定する対象
 *	返り値
 *		0〜65：		ボリュームレベル
 *								0〜65：ボリュームレベル（減衰量）
 *								   0  のとき、　 -∞ [dB]
 *								   1  のとき、　-32.0[dB]
 *								2〜65 のとき、　-31.5〜0[dB]
 *								0.5 [dB] 毎に設定可
 *	説明
 *		　index 引数には、E_VolumrType 列挙型の定数を使用する
 *	参照事項
 *		setTownsVolume();
 ***************************************************************************/
static TownsVolume66Level getTownsVolume(TownsVolumeType indx)
{
	int level = mb87078buf[indx].level;
	char com, data;

	if(indx < TOWNS_EVOL_MIN || indx > TOWNS_EVOL_MAX) {
		return(-(EINVAL));
	}
	com  = inb_p(townsVolChanel[indx].creg) & townsVolChanel[indx].creg_mask;
	data = inb_p(townsVolChanel[indx].dreg) & townsVolChanel[indx].dreg_mask;
	if(com != mb87078buf[indx].com || data != mb87078buf[indx].data) {
		/*************************************************
		 *	ボリューム値の変更可能性がある場合
		 *		COM レジスタが更新 or DATAレジスタが更新
		 *************************************************/
		if((indx & MIXER_CHANEL) != (com & MIXER_CHANEL)) {
			com = mb87078buf[indx].com;
		}
		outb_p(com, townsVolChanel[indx].creg);
		data = inb_p(townsVolChanel[indx].dreg) & 
									townsVolChanel[indx].dreg_mask;
		if(mb87078buf[indx].level == mb87078ToLevel(com, data) &&
				toMb87078Data(mb87078buf[indx].level) == data) {
			/* 本来は、音量無変化を期待 */
			setTownsVolume(indx, mb87078buf[indx].level);
		} else {
			/* ボリューム値が変わっている */
			if(data == 0)
				level = MINIMUM_LEVEL_MUTE;
			else
				level = data + MINIMUM_LEVEL_2;
			setTownsVolume(indx, level);
		}
	}
	/* printk("getTownsVolume:CH%d  COM:%02x / DATA:%02x\n", indx, chan, data); */
	return(level);
}

/***************************************************************************
 *	townsVolumeIoStat: 取得可能なボリューム・ポート情報を受け取る
 *	形式
 *		static void townsVolumeIoStat(int *vol1chan, int *vol2chan);
 *	説明
 *		　アクセスした電子ボリューム・レジスタ情報を記録する。
 *		　実際の流れは、現在のボリューム１／ボリューム２の情報を取得する。
 ***************************************************************************/
static void townsVolumeIoStat(void)
{
	(void)getTownsVolume((inb_p(mb87078volumes[0].creg) & 
										mb87078volumes[0].chan) + LINE_L);
	(void)getTownsVolume((inb_p(mb87078volumes[1].creg) & 
										mb87078volumes[1].chan) + CDDA_L);
}

/***************************************************************************
 *	setTownsMute: ミュートフラグを設定する
 *	形式
 *		int setTownsMute(TownsVolumeType indx, 
 *								TownsVolume2Level volume_level);
 *	引数
 *		TownsVolumeType indx;	ボリュームを設定する対象
 *		TownsVolume2Level volume_level;
 *								ボリュームレベル
 *									   0  のとき、-∞ [dB] ミュート
 *									   1  のとき、　0 [dB]
 *	返り値
 *		EOF:	エラー
 *		0:		正常終了
 *	説明
 *		　index 引数には、TownsVolumeType 列挙型の定数を使用する
 *	参照事項
 *		
 ***************************************************************************/
static int setTownsMute(TownsVolumeType indx, TownsVolume2Level volume_level)
{
	int flags;
	const IoSetValues *ioValue;

	if(indx >= TOWNS_MUTE_MIN && 
						indx <= TOWNS_MUTE_MAX && volume_level >= 0) {
		indx -= TOWNS_MUTE_MIN;
		if(volume_level) {
			ioValue = &townsMutes[indx].on;
		} else {
			ioValue = &townsMutes[indx].off;
		}
		flags = inb_p(townsMutes[indx].ioAdress);
		flags &= ioValue->andBits;
		flags |= ioValue->orBits;

		outb_p(flags, townsMutes[indx].ioAdress);
	}
	return(0);
}

/***************************************************************************
 *	getTownsMute: ミュートフラグを読み取る
 *	形式
 *		TownsVolume2Level getTownsMute(TownsVolumeType indx);
 *	引数
 *		TownsVolumeType indx;		ボリュームを設定する対象
 *	返り値
 *		EOF：		設定可能なデバイスでは、ありません
 *		0〜1：		ボリュームレベル
 *						   0  のとき、-∞ [dB] ミュート
 *						   1  のとき、　0 [dB]
 *	説明
 *		　index 引数には、E_VolumrType 列挙型の定数を使用する
 *	参照事項
 *		setTownsVolume();
 ***************************************************************************/
static TownsVolume2Level getTownsMute(TownsVolumeType indx)
{
	int status = EOF;

	if(indx >= TOWNS_MUTE_MIN && indx <= TOWNS_MUTE_MAX) {
		indx -= TOWNS_MUTE_MIN;
		status = inb_p(townsMutes[indx].ioAdress);
		status &= townsMutes[indx].get.andBits;
		status = (status == townsMutes[indx].get.on);
	}
	return(status);
}

/***************************************************************************
 *	T66toUSS: MB87078 に依存のボリューム値→ USS 互換のボリューム値に変換
 *	形式
 *		int T66toUSS(int vol);
 *	引数
 *		int vol;		MB87078 依存のボリューム・レベル（66段階）
 *	返り値
 *		USS 互換のボリューム・レベル（0〜100）
 *	説明
 *		　引数 vol の値が負のときは、エラーと判断しスルーする
 ***************************************************************************/
static int T66toUSS(int vol)
{
	if(vol >= MINIMUM_LEVEL_MUTE) {
		vol = Towns66toUSS(vol);
	}
	return(vol);
}

/***************************************************************************
 *	USStoT66: USS 互換のボリューム値に変換→ MB87078 に依存のボリューム値
 *	形式
 *		static int USStoT66(int vol);
 *	引数
 *		int vol;		USS 互換のボリューム・レベル（0〜101）
 *	返り値
 *		MB87078 依存のボリューム・レベル（66段階）
 *	説明
 *		　引数 vol の値が負のときは、エラーと判断しスルーする
 ***************************************************************************/
static int USStoT66(int vol)
{
	if(vol >= 0) {
		vol = USStoTowns66(vol);
	}
	return(vol);
}

/***************************************************************************
 *	T2toUSS: ミュート・フラグ → USS 互換のボリューム値に変換
 *	形式
 *		int T66toUSS(int vol);
 *	引数
 *		int vol;		ミュート・フラグ（0:-∞dB / 1: 0dB）
 *	返り値
 *		USS 互換のボリューム・レベル（0〜100）
 *	説明
 *		　引数 vol の値が負のときは、エラーと判断しスルーする
 *		
 ***************************************************************************/
static int T2toUSS(int vol)
{
	if(vol >= 0) {
		vol = Towns2toUSS(vol);
	}
	return(vol);
}

/***************************************************************************
 *	USStoT2: USS 互換のボリューム値→ ミュート・フラグに変換
 *	形式
 *		static int USStoT2(int vol);
 *	引数
 *		int vol;		USS 互換のボリューム・レベル（0〜101）
 *	返り値
 *		0:		ミュート・オン（-∞ dB）
 *		1:		ミュート・オフ（  0 dB）
 *	説明
 *		　引数 vol の値が負のときは、エラーと判断しスルーする
 *		
 ***************************************************************************/
static int USStoT2(int vol)
{
	if(vol >= 0) {
		vol = USStoTowns2(vol);
	}
	return(vol);
}

#define setT66	setTownsVolume
#define getT66	getTownsVolume
#define setT2	setTownsMute
#define getT2	getTownsMute
#define getsv	getStereoVolumes
#define getmv	getMonoralVolumes
#define setsv	setStereoVolumes
#define setmv	setMonoralVolumes

/***************************************************************************
 *	TownsMixerDevices 型（struct townsMixer 構造体）
 *	メンバー
 *		steps:			ボリュームが実際に指定可能な段階
 *		leftDevice:		
 *		rightDevice:	右側のボリューム識別子
 *		toUSSlevel:		USS の 0-100 のレベルに変換する関数
 *		toIOlevel:		I/O で扱えるボリュームレベルに変換する関数
 *		getVolumeIo:	ボリュームレベル(I/O)の取得関数
 *		setVolumeIo:	ボリュームレベル(I/O)の設定関数
 *		getVolumeLevel: ボリュームレベル(USS)の取得関数
 *		setVolumeLevel: ボリュームレベル(USS)の設定関数
 ***************************************************************************/
typedef struct townsMixer {
	int steps;
	TownsVolumeType leftDevice;
	TownsVolumeType rightDevice;
	int (*toUSSlevel)(int vol);
	int (*toIOlevel)(int vol);
	int (*getVolumeIo)(TownsVolumeType dev);
	int (*setVolumeIo)(TownsVolumeType dev, int vol);
	int (*getVolumeLevel)(struct townsMixer *mixer);
	int (*setVolumeLevel)(struct townsMixer *mixer, int vol);
} TownsMixerDevices;

static int getMonoralVolumes(struct townsMixer *mixer);
static int getStereoVolumes(struct townsMixer *mixer);
static int setMonoralVolumes(struct townsMixer *mixer, int vol);
static int setStereoVolumes(struct townsMixer *mixer, int vol);

TownsMixerDevices townsMixers[] = {
/* 0:SOUND_MIXER_VOLUME */
	{  2, TOTALM,   NONE,  T2toUSS,  USStoT2,  getT2,  setT2, getmv, setmv}, 
/* 1:SOUND_MIXER_BASS */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 2:SOUND_MIXER_TREBLE */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 3:SOUND_MIXER_SYNTH */
	{  2, FMMUTE,   NONE,  T2toUSS,  USStoT2,  getT2,  setT2, getmv, setmv}, 
/* 4:SOUND_MIXER_PCM */
	{  2, PCM8MU,   NONE,  T2toUSS,  USStoT2,  getT2,  setT2, getmv, setmv}, 
/* 5:SOUND_MIXER_SPEAKER: */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 6:SOUND_MIXER_LINE */
	{ 66, LINE_L, LINE_R, T66toUSS, USStoT66, getT66, setT66, getsv, setsv}, 
/* 7:SOUND_MIXER_MIC */
	{ 66, MIC_IN,   NONE, T66toUSS, USStoT66, getT66, setT66, getmv, setmv}, 
/* 8:SOUND_MIXER_CD */
	{ 66, CDDA_L, CDDA_R, T66toUSS, USStoT66, getT66, setT66, getsv, setsv}, 
/* 9:SOUND_MIXER_IMIX */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 10:SOUND_MIXER_ALTPCM */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 11:SOUND_MIXER_RECLEV */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 12:SOUND_MIXER_IGAIN */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 13:SOUND_MIXER_OGAIN */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 14:SOUND_MIXER_LINE1 */
	{ 66, MODEMI,   NONE, T66toUSS, USStoT66, getT66, setT66, getmv, setsv}, 
/* 15:SOUND_MIXER_LINE2 */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
/* 16:SOUND_MIXER_LINE3 */
	{  0,   NONE,   NONE,     NULL,     NULL,   NULL,   NULL,  NULL,  NULL}, 
};

static TownsMixerDevices Pcm16mixer = 
	{ 66, ADDA_L, ADDA_R, T66toUSS, USStoT66, getT66, setT66, getsv, setsv}; 

/***************************************************************************
 *	getMonoralVolumes: モノラル・ボリュームのボリュームレベルを取得する
 *	形式
 *		static int getStereoVolumes(struct townsMixer *mixer);
 *	引数
 *		struct townsMixer *mixer;	ボリュームデバイス情報
 *	説明
 *		
 ***************************************************************************/
static int getMonoralVolumes(struct townsMixer *mixer)
{
	int vol = -(EINVAL);

	townsVolumeIoStat();
	if(mixer != NULL && 
				mixer->getVolumeIo != NULL && mixer->toUSSlevel != NULL) {
		vol =  mixer->toUSSlevel(mixer->getVolumeIo(mixer->leftDevice));
		if(vol >= 0) {
			/* エラーでないとき */
			vol |= (vol << 8);
		}
	}
	return(vol);
}

/***************************************************************************
 *	getStereoVolumes: ステレオ・ボリュームのボリュームレベルを取得する
 *	形式
 *		static int getStereoVolumes(struct townsMixer *mixer);
 *	引数
 *		struct townsMixer *mixer;	ボリュームデバイス情報
 *	説明
 *		
 ***************************************************************************/
static int getStereoVolumes(struct townsMixer *mixer)
{
	int vol = -(EINVAL);
	int left, right;

	townsVolumeIoStat();
	if(mixer != NULL && 
				mixer->getVolumeIo != NULL && mixer->toUSSlevel != NULL) {
		left  = mixer->toUSSlevel(mixer->getVolumeIo(mixer->leftDevice));
		right = mixer->toUSSlevel(mixer->getVolumeIo(mixer->rightDevice));
		if(left >= 0 && right >= 0) {
			/* エラーでないとき */
			vol = left | (right << 8);
		} else {
			vol = ((left >= 0)?(right):(left));
		}
	}
	return(vol);
}

/***************************************************************************
 *	setMonoralVolumes: モノラル・ボリュームのボリュームレベルを設定する
 *	形式
 *		static int setMonoralVolumes(struct townsMixer *mixer, int vol);
 *	引数
 *		struct townsMixer *mixer;	ボリュームデバイス情報
 *		int vol;					設定するボリュームレベル値（USS互換）
 *	説明
 *		
 ***************************************************************************/
static int setMonoralVolumes(struct townsMixer *mixer, int vol)
{
	townsVolumeIoStat();
	if(mixer != NULL && mixer->setVolumeIo != NULL && 
				mixer->toIOlevel != NULL && mixer->toUSSlevel != NULL) {
		vol &= 0x00ff;
		vol = mixer->toIOlevel(vol);
		(void)mixer->setVolumeIo(mixer->leftDevice, vol);
		vol = mixer->toUSSlevel(vol);
		if(vol >= 0) {
			vol |= (vol << 8);
		}
	}
	return(vol);
}

/***************************************************************************
 *	setStereoVolumes: ステレオ・ボリュームのボリュームレベルを設定する
 *	形式
 *		static int setStereoVolumes(struct townsMixer *mixer, int vol);
 *	引数
 *		struct townsMixer *mixer;	ボリュームデバイス情報
 *		int vol;					設定するボリュームレベル値（USS互換）
 *	説明
 *		
 ***************************************************************************/
static int setStereoVolumes(struct townsMixer *mixer, int vol)
{
	int left, right;

	townsVolumeIoStat();
	if(mixer != NULL && mixer->setVolumeIo != NULL && 
				mixer->toIOlevel != NULL && mixer->toUSSlevel != NULL) {
		left  =  vol & 0x000000ff;
		right = (vol & 0x0000ff00) >> 8;
		left  = mixer->toIOlevel(left);
		right = mixer->toIOlevel(right);
		(void)mixer->setVolumeIo(mixer->leftDevice,  left);
		(void)mixer->setVolumeIo(mixer->rightDevice, right);
		left  = mixer->toUSSlevel(left);
		right = mixer->toUSSlevel(right);
		if(left >= 0 && right >= 0) {
			/* エラーでないとき */
			vol = left | (right << 8);
		} else {
			vol = ((left >= 0)?(right):(left));
		}
	}
	return(vol);
}

/***************************************************************************
 *	/dev/mixer  Device Driver
 ***************************************************************************/

/***************************************************************************
 *	ioctl_return: ioctl の引数や返り値を返す
 *	形式
 *		static int ioctl_return(int *addr, int value);
 *	引数
 *		int *addr;		引数へのポインタ
 *		int value;		ioctl で返す値
 *	説明
 *		　正だったら、引数のポインタが指すアドレスに返す。
 *		　負だったら、返り値にエラーとして値を返す。
 *	参照事項
 *		
 ***************************************************************************/
static int ioctl_return(int __user *addr, int value)
{
	if (value < 0)
		return(value);	/* error return */

	put_user(value, addr);
	return(0);			/* normal return */
}

/***************************************************************************
 *	towns_mixer_init: /dev/mixer の初期化
 *	形式
 *		void towns_mixer_init(void);
 *	説明
 *		　
 *	参照事項
 *		
 ***************************************************************************/
void towns_mixer_init(void)
{
	townsSystemMixer.busy = 0;
	townsSystemMixer.enableDevMask  = SOUND_MASK_VOLUME | 
					SOUND_MASK_SYNTH | SOUND_MASK_PCM | SOUND_MASK_LINE | 
						SOUND_MASK_MIC | SOUND_MASK_CD | SOUND_MASK_LINE1;
	townsSystemMixer.recordableMask = 
						SOUND_MASK_LINE | SOUND_MASK_MIC | SOUND_MASK_CD;
	townsSystemMixer.stereoDevices  = SOUND_MASK_LINE | SOUND_MASK_CD;

	if(townsSystemMixer.pcm16enable) {
		mb87078volumes[0].chan = 0x01;
		mb87078volumes[0].chan = 0x03;
		townsSystemMixer.enableDevMask |= SOUND_MASK_ALTPCM;
		townsSystemMixer.stereoDevices |= SOUND_MASK_ALTPCM;
		townsMixers[SOUND_MIXER_ALTPCM] = Pcm16mixer;
	}
	/**********************
	 *	sound.treble = 0;
	 *	sound.bass = 0;
	 **********************/
	setTownsVolume(LINE_L, MAXIMUM_LEVEL);	/* line input-L: enable(0dB)  */
	setTownsVolume(LINE_R, MAXIMUM_LEVEL);	/* line input-R: enable(0dB)  */
	if(townsSystemMixer.pcm16enable) {
		setTownsVolume(ADDA_L, MAXIMUM_LEVEL);	/* 16bit PCM-L:enable(0dB) */
		setTownsVolume(ADDA_R, MAXIMUM_LEVEL);	/* 16bit PCM-R:enable(0dB) */
	} else {
		mb87078volumes[0].creg_mask &= ~2;
		townsVolChanel[LINE_L].creg_mask &= ~2;
		townsVolChanel[LINE_R].creg_mask &= ~2;
	}
	setTownsVolume(CDDA_L, MAXIMUM_LEVEL);	/* CDDA output-L:enable(0dB)  */
	setTownsVolume(CDDA_R, MAXIMUM_LEVEL);	/* CDDA output-R:enable(0dB)  */
	setTownsVolume(MIC_IN, MINIMUM_LEVEL_MUTE);	/* MIC input:    enable(mute) */
	setTownsVolume(MODEMI, MAXIMUM_LEVEL);	/* Modem monitor:enable(0dB)  */
}

/***************************************************************************
 *	towns_mixer_open: /dev/mixer のオープン処理
 *	形式
 *		int towns_mixer_open(struct inode *inode, struct file *file);
 *	引数
 *		struct inode *inode;	i-node 
 *		struct file *file;		ファイル構造体
 *	返り値
 *		0:		
 *		-EBUSY:	
 *	説明
 *		　
 *	参照事項
 *		
 ***************************************************************************/
int towns_mixer_open(struct inode *inode, struct file *file)
{
#ifdef	TOWNS_MIXER_IS_LOCK_DEV 
	if (mixer.busy)
	return(-EBUSY);
	mixer.busy = 1;
#endif	/* TOWNS_MIXER_IS_LOCK_DEV */
	return(0);
}

/***************************************************************************
 *	towns_mixer_release: /dev/mixer の解放
 *	形式
 *		int towns_mixer_release(struct inode *inode, struct file *file);
 *	引数
 *		struct inode *inode;	i-node
 *		struct file *file;		ファイル構造体
 *	返り値
 *		0:	常に０（正常）
 *	説明
 *		　
 *	参照事項
 *		
 ***************************************************************************/
int towns_mixer_release(struct inode *inode, struct file *file)
{
#ifdef	TOWNS_MIXER_IS_LOCK_DEV 
	mixer.busy = 0;
#endif	/* TOWNS_MIXER_IS_LOCK_DEV */
	return(0);
}

/***************************************************************************
 *	towns_mixer_ioctl: /dev/mixer の ioctl
 *	形式
 *		int towns_mixer_ioctl(u_int cmd, u_long arg);
 *	引数
 *		u_int cmd;
 *		u_long arg;
 *	返り値
 *		
 *	説明
 *		　
 *	参照事項
 *		
 ***************************************************************************/
int towns_mixer_ioctl(u_int cmd, u_long arg)
{
	void __user *p = (void __user *) arg;
	int vol;
	int dev = cmd & 0xff;
	TownsMixerDevices *mixer = NULL;

	if(dev >= 0 && dev < SOUND_MIXER_NRDEVICES)
		mixer = &townsMixers[dev];

	if (cmd == SOUND_MIXER_INFO) {
		mixer_info info;
		strtomem(info.id, "TOWNS");
		strtomem(info.name, "FM-TOWNS");
		info.modify_counter = modify_counter;
		if (copy_to_user(p, &info, sizeof(info)))
			return -EFAULT;
		return 0;
	}
	if (cmd == SOUND_OLD_MIXER_INFO) {
		_old_mixer_info info;
		strtomem(info.id, "TOWNS");
		strtomem(info.name, "TOWNS");
		if (copy_to_user(p, &info, sizeof(info)))
			return -EFAULT;
		return 0;
	}
	if (((cmd >> 8) & 0xff) == 'M') {
		modify_counter++;
		if (_IOC_DIR(cmd) & _IOC_WRITE) {
			if(mixer != NULL && mixer->setVolumeLevel != NULL) {
				int tmp;

				get_user(tmp, (int __user *) arg);
				vol = mixer->setVolumeLevel(mixer, tmp);
				return ioctl_return(p, ((vol >= 0)?(vol):(0)));
			}
		} else
			switch(dev) {

			case SOUND_MIXER_RECSRC:
				return ioctl_return(p, townsSystemMixer.recordableMask);
				break;

			case SOUND_MIXER_DEVMASK:
				return ioctl_return(p, townsSystemMixer.enableDevMask);
				break;

			case SOUND_MIXER_STEREODEVS:
				return ioctl_return(p, townsSystemMixer.stereoDevices);
				break;

			case SOUND_MIXER_RECMASK:
				return ioctl_return(p, 0);
				/*return(ioctl_return((int*)arg, townsSystemMixer.recordableMask));*/
				break;

			case SOUND_MIXER_CAPS:
				return ioctl_return(p, SOUND_CAP_EXCL_INPUT);
				break;

			default:
				if(mixer != NULL && mixer->getVolumeLevel != NULL) {
					vol = mixer->getVolumeLevel(mixer);
					return ioctl_return(p, ((vol >= 0)?(vol):(0)));
				}
			}
	}
	return -EINVAL;
}
