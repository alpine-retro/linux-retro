■ サウンド

  MIDI、PCM、FM/PCM音源等の音に関する機能をサポートする為のものです。
  現在は、PCM 録音／再生、MIDI 出力、sequencer出力(Standard MIDIファイル)
  演奏、FM/PCM音源演奏をサポートしています。
  サンプル・プログラムが /usr/towns/src/usr.bin/twsndkit-0.23b にあります。

  デバイス名：
  　MIDI 出力	     /dev/{midi,midiA,midiB}
  　SMF 演奏	     /dev/{seq,seqA,seqB}
    シーケンサ制御   /dev/seqctl
  　PCM(TOWNS) 再生　/dev/pcm
    PCM(TOWNS) 録音　/dev/pcmrec
    PCM(SB16)  再生  /dev/dsp
    PCM(SUN)   再生  /dev/audio
    FM/PCM音源制御   /dev/fm

・PCM デバイスのデバイス番号一覧
                 MAJOR MINOR データ形式  録／再   再生形式
  -------------------------------------------------------------------
  /dev/pcm         14    64     SND       再生   8bit, モノラル
  /dev/pcmrec      14    65     SND       録音   8bit, モノラル
  /dev/dsp8stereo  14    66     SB16      再生   8bit, ステレオ
  /dev/audiostereo 14    67     SUN       再生   8bit, ステレオ
  /dev/pcm8stereo  14    68   SND(stereo) 再生   8bit, ステレオ
    ---            14    69     ---
  /dev/dsp8mono    14    70     SB16      再生   8bit, モノラル
  /dev/audiomono   14    71     SUN       再生   8bit, モノラル
  /dev/pcm16       14   128   SND(16bit)  再生  16bit, ステレオ（※１）
  /dev/pcm16rec    14   129   SND(16bit)  録音  16bit, ステレオ（※１）
  /dev/dsp16       14   130     SB16      再生  16bit, ステレオ（※１）
  -------------------------------------------------------------------
  ※１ 16bit PCM 音源搭載機種のみ

  データ形式
    SND           TOWNS の SND format です。 8bit、モノラル。
                  sndplay, sndrec で再生, 録音できます。
    SND(stereo)   TOWNS の SND format をステレオに拡張したもの。
                  8bit、ステレオ。
    SND(16bit)    TOWNS の 16bit stereo PCM 音源用です。
                  16bit、ステレオ。
                  wavplay で .WAV を再生できます。
    SB16          PC/AT の 16bit、ステレオ形式です。
                  tracker で MOD を再生できます。
                  但し、完全互換ではありません。（元々は DOOM で効果音
                  を鳴らすのに必要な機能のみを実装した物なので）
    SUN           SUN の 8bit、モノラル、mu-Law、8KHz 形式です。
                  .au ファイルを流し込めば再生できます。
                  但し、完全互換ではありません。

    /dev/dsp は複数のドライバを選ぶことができます。
    普通は、Linux 起動時に rc.local の中などで、
    ・16bit PCM 音源搭載機種なら /dev/dsp16 に
    ・それ以外の機種なら /dev/dsp8stereo に 
    symbolic link するようにします。

    16bitPCM が無い機種でゲーム中で使われる場合、このままだと処理が重く
    なる場合があります。その時は
      ln -sf /dev/dsp8mono /dev/dsp
    のようにしてモノラルにしてみて下さい。

  ユーティリティ：
    SMFファイルの演奏
	smfplay ファイル名
    情報表示
	smfinfo ファイル名
    停止
	seqstop
    SMFファイルによるBGMシェル
        bgm
    SND 再生 
        sndplay ファイル名 [開始オフセット [終了オフセット]]
            ファイル名:     再生する .SND 形式のファイルを指定します
            開始オフセット: ファイル内の再生開始点を秒単位で指定します
                            省略するとファイルの先頭から再生します
            終了オフセット: ファイル内の再生終了点を秒単位で指定します
                            省略するとファイルの最後まで再生します
    SND 録音  
	sndrec  ファイル名  録音時間
            ファイル名:     録音する .SND 形式のファイルを指定します
            録音時間:       録音時間を秒単位で指定します
        ggxsnd
            X window 上のサウンド・エディタ
    WAV 再生
        wavplay  ファイル名
            ファイル名:     再生する .WAV 形式のファイルを指定します
    音量調整 
	evol  チャンネル  音量
            チャンネル:     音量を調節したいチャンネルを以下から選んで
                            指定します
                               ll .... ライン入力の左チャンネル
                               lr .... ライン入力の右チャンネル
                               cl .... CD の左チャンネル
                               cr .... CD の右チャンネル
                               mc .... マイクロフォン
            音量:          設定したい音量を以下から選んで指定します
            　　　　　　　　　 on .... 最大音量
                              off .... ミュート
                             数値 .... 00(-31.5 db) から 63(0 db) まで
    FM/PCM 音源のテストプログラム
        fmtest
    FM/PCM 音源のミュート
        mute {fm|pcm} {on|off}
  
    データのフォーマット変換
	rose [-フォーマット][+フォーマット] 変換元ファイル
	    フォーマットは、
	        x68000		X68000
	        towns		FM-TOWNS
		mac		Macintosh
		sun		SPARC audio
	    で、
                -フォーマット が変換元ファイルのフォーマット
                +フォーマット が変換先ファイルのフォーマット
	    です。
	    変換先ファイルは、変換元ファイルの拡張子を変えたファイル名に
            なります。
                .pcm    X68000
                .snd    Macintosh
                .au     SPARC audio
                .snd    TOWNS
	    (例)
		rose -x68000 +towns rei.pcm
                  X68000 のデータrei.pcm を FM-TOWNS に変更し、rei.snd を
                  生成する。
  使用例：
　・Townsシステムソフトウェア V2.1L20 CD-ROM の SND ファイルを鳴らす。
　　（CD-ROM 運用等で既に CD-ROM が使われている場合は、TownsOS(DOS)上で予め
      SND ファイルを HD か FD にコピーしておく必要があります。
      DOS の HDD区画の mount 方法は【SCSI HDD, MO ドライブ】の段を参照。
　　　DOS の floppy の mount 方法は【Floppy ドライブ】の段を参照。）

　　　mount -t iso9660 /dev/cdrom /cdrom
      cd /cdrom/fj2/se/j_sound
      sndplay sword.snd

  ・Line IN（L,R）を mute し、MIC 入力を最大にする。
　　　evol ll off
      evol lr off
      evol mc on

　・１０秒間 PCM 録音する。次に、それを再生する。
　　　sndrec xxx.snd 10
      sndplay xxx.snd

　・swedish.au を再生する。
      cat swedish.au > /dev/audio

  カーネル生成：
    Sound card support に y と答えます。

1996,6.23.
