



            FM TOWNS のミキサーデバイスについて



                     丸市　展之(HFD03621@nifty.ne.jp)


                            1998 年 12 月 05 日



_______________________________________________________________________________



目次


1  TOWNS のオーディオ・システムとミキサー                                    2

   1.1 TOWNS のオーディオ関係のデバイス  . . . . . . . . . . . . . . . . . . 2

   1.2 ミキサー・デバイスの作成  . . . . . . . . . . . . . . . . . . . . . . 3


2  Linux のミキサー・デバイス                                                4

   2.1 PC/AT とTOWNS のボリューム制御  . . . . . . . . . . . . . . . . . . . 4

   2.2 TOWNS で制御可能なチャンネル  . . . . . . . . . . . . . . . . . . . . 5


3  ボリュームを操作するアプリケーション                                      5

   3.1 PC/AT 用のアプリケーションが受ける制限事項  . . . . . . . . . . . . . 5


4  ミキサーデバイスの基本的な操作方法                                        6

   4.1 ヘッダーファイルの取り込み  . . . . . . . . . . . . . . . . . . . . . 6

   4.2 ミキサーデバイスのオープン/クローズ . . . . . . . . . . . . . . . . . 7

   4.3 使用できるチャンネルの取得  . . . . . . . . . . . . . . . . . . . . . 7

   4.4 ミキサーデバイスのioctl システムコール  . . . . . . . . . . . . . . . 8

   4.5 ボリューム・レベルの取得と設定 . . . . . . . . . . . . . . . . . . . 10

   4.6 ソフトでのボリューム・レベルとハードのボリューム・レベル . . . . . . 11

   4.7 TOWNS 依存のインクルードファイル . . . . . . . . . . . . . . . . . . 12

   4.8 TOWNS 用のヘッダーファイルの取り込み . . . . . . . . . . . . . . . . 14

   4.9 TOWNS でのチャンネルに関する情報の取得 . . . . . . . . . . . . . . . 14

   4.10TOWNS 独自のデシベル形式でのボリュームレベル取得 . . . . . . . . . . 15

   4.11TOWNS 独自のデシベル形式でのボリューム操作 . . . . . . . . . . . . . 16


5  ミキサー・デバイスドライバ                                               17

   5.1 TOWNS のサウンド・デバイス . . . . . . . . . . . . . . . . . . . . . 17

   5.2 サウンド・デバイスとミキサー・デバイスの初期化 . . . . . . . . . . . 18

   5.3 サウンド・デバイスの構成 . . . . . . . . . . . . . . . . . . . . . . 19

   5.4 サウンド・デバイスとミキサー・デバイスのシステムコール . . . . . . . 20


A  参考文献・情報源                                                         21

_______________________________________________________________________________



                                        1

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
1  TOWNS のオーディオ・システムとミキサー                                      2


    この文書は、TOWNS のサウンドデバイスのミキサーデバイスに関するドキュメント
  です。デバイスの作成方法とミキサーの機能と挙動、 プログラムでの操作方法、 
  ミキサーデバイスの内部構造に付いてふれています。

    ミキサーを中心として、 一部、 他のサウンドデバイスに関しても触れています。
  本ドキュメントは、 NIFTY SERVE(FFMHOB/FUNIX) の発言やfj.os.linux の発言、 
  および JF を始めとしたインターネットのドキュメントとソースコードなどを参考
  に作っております。

    私は、 英語は苦手なので、 一部インターネット上の英語の文献を参考にしてい
  るところは怪しいかも知れません。 また、 PC/AT  互換機など TOWNS  以外の 
  Linux  が動作する機械を持っていません。

    そのため、 Linux  の標準的な挙動について十分なテストが出来ていません。 
  誤りなどがありましたら、HFD03621@nifty.ne.jp へメールを下さい。



1.1      TOWNS  のオーディオ関係のデバイス


   ここでは、TOWNS のオーディオ関係のデバイスを主にハードウェア側からまとめます。


    ◇ 内蔵CD-ROM ドライブ入力

       内蔵されているCD-ROM ドライブはCD プレーヤーとして使えます。
       TOWNS Linux 1.3.84 でCD-DA は、Linux 標準のI/O が実装されました。それ
       以前では、TOWNS 独自の実装になっていました。現在は、TOWNS 独自の実装の
       ものとLinux 標準のものの両方が使えます。


    ◇ ライン入力

       本体後ろ側にある、 ピンジャックからの外部入力です。


    ◇ マイク

       本体内蔵になっているものとマイクが附属品として添付されている機種の2種類
       ある。
       本体内蔵になっているものも、 マイクジャックが使えます。


    ◇ モデム・カード入力

       あまり使われることは無いと思いますが、 内蔵モデムカードからの入力が
       可能になっています。


    ◇ FM 音原

       6 チャンネルのFM 音原。 全機種に搭載。 音は、 左のみ/ 右のみ/ 左右同時
       の選択が可能なので、モノラルのデバイスではありません。しかしミキサーは、
       ミキサーとしてみるとミュートが可能なだけなのでモノラルでしか扱えません。


    ◇ 8bit PCM 音原

       8 チャンネルの8bit PCM 音原。全機種に搭載。左右で発声の位置を設定可能
       なので、モノラルのデバイスではありません。しかしミキサーは、ミキサーと
       してみるとミュートが可能なだけなのでモノラルでしか扱えません。


    ◇ 16bit PCM 音原

       16 bit のLR 独立のステレオPCM 音原。 FM TOWNS II MA/MX 以降の機種に搭載。
     

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
1   TOWNS のオーディオ・システムとミキサー                                     3



    ◇ ブザー


    ◇ 本体内蔵スピーカー

       本体の前面にあるスピーカー


    ◇ ヘッドホン端子


    ◇ ライン出力

       本体後ろ側にある、 ピンジャックからの外部のオーディオ機器への出力です。


    ◇ マニュアルボリューム

       内蔵スピーカーとヘッドホン端子を操作するためのボリューム。
       残念ながら、 ソフト的には操作できません。
                    ~~~~~~~~~~~~~~~~~~~~~~~~~~

    ◇ 電子ボリューム

       内蔵CD-ROM ドライブ/ ライン入力/ マイク/ モデム・カード入力および 16bit 
       PCM 音原搭載機では、 16bit PCM の出力を制御できます。


    ◇ ミュート回路

       FM 音原/ 8bit PCM 音原は、 電子ボリュームでの制御は出来ないが、ミュート
       を掛けることができます。


    ◇ ADPCM 音原

       白TOWNS 以外では、 ADPCM 再生カードが必要、 録音する場合は、 ADPCM 録音
       カードが必要です。 TOWNS Linux では、 サポートされていなかったような……



1.2      ミキサー・デバイスの作成


   サウンドデバイスの構成が、TOWNS と PC/AT 互換機で構成が違う(*1) ため、ミキサー
   デバイスを TOWNS 用のものに作り直す必要があります。

   以下のようにして、 メジャーデバイス番号(*2) は、14 / マイナーデバイス番号(*2)
  は、80 を割り当てたデバイス・ファイル(/dev/mixer) に作りなおします。 (*3)

       # cd /dev
       # rm mixer
       # mknod mixer c 14 80
       # chmod a+rw mixer

   参考、 最終的に以下のようになります。

       # ls  -l  mixer
       crw-rw-rw-    1  root      root       14,   80  Dec  29  12:59  mixer


____________________________________________________
   1  PC/AT 用の/dev/mixer に使用されている、メジャーデバイス番号 14 / マイナー
      デバイス番号 0 は、TOWNS Linux では、既に使用されています。
   2  メジャーデバイス番号/マイナーデバイス番号に関しましては、後ほど説明します。
   3  もちろん変更済みであれば不要です。カーネルのバージョンアップの手順にした
      がって作成することもできます。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
2   LINUX のミキサー・デバイス                                                 4



2      Linux  のミキサー・デバイス

    Linux でボリュームを制御するには、 /dev/mixer(*4) をオープンし、 その際に
  取得したファイル・ディスクリプタを使用してioctl() システムコールでミキサーか
  ら情報を取得したり、 設定したりします。
    １つのミキサー・デバイスでは、 一般にライン入力/ CD 音声などの複数チャンネ
  ルのボリュームを操作できます。これらの設定したいチャンネルの種類は、PC/AT 互
  換機の場合、ハードウェアの構成(使用するサウンドボード) によって異なります。
    そのためLinux では、標準的(というか理想的) なハードウェア構成をモデルとして
  設計されており、その中で使用可能なチャンネルを取得して使用するように実装され
  ています。

    一般にミキサーデバイスを含むLinux のサウンド部分は、Open Sound System(OSS)
  (*5) と言われる標準的なサウンドドライバになっています。

   TOWNS Linux では、 TownsOS 互換のドライバもサポートされています。



2.1      PC/AT  と TOWNS  のボリューム制御

    TOWNS では、Linux でのミキサーデバイスの作りを踏まえて実装しており、実際に
  制御可能な対象とその意味、PC/AT互換機との違いを/dev/mixer で実際にボリューム
  制御のときに使用する識別子を併記しつつ紹介します。

-------------------------------------------------------------------------------
          識別子       番号          意味           TOWNS での機能割り当て
-------------------------------------------------------------------------------
   SOUND_MIXER_VOLUME    0        マスター出力        ミュートのみ有効
    SOUND_MIXER_BASS     1       低音レベル設定       TOWNS では未使用
  SOUND_MIXER_TREBLE     2       高音レベル設定       TOWNS では未使用
  SOUND_MIXER_SYNTH      3  シンセサイザー(FM音源)  FM音源は、ミュートのみ
   SOUND_MIXER_PCM       4          PCM 音原      8bit-PCM出力(ミュートのみ)
  SOUND_MIXER_SPEAKER    5        スピーカ出力          TOWNS では未使用
   SOUND_MIXER_LINE      6         ライン入力           ライン入力
    SOUND_MIXER_MIC      7         マイク入力           マイク入力
    SOUND_MIXER_CD       8       CD オーディオ          CD オーディオ
   SOUND_MIXER_IMIX      9     Recording monitor        TOWNS では未使用
   SOUND_MIXER_ALTPCM   10       Alternate PCM      16bit-PCM 音原(搭載機)
  SOUND_MIXER_RECLEV    11       Recording level        TOWNS では未使用
   SOUND_MIXER_IGAIN    12          Input gain          TOWNS では未使用
   SOUND_MIXER_OGAIN    13         Output gain        TOWNS では未使用
   SOUND_MIXER_LINE1    14   Input source 1 (aux1)    モデム・カードに割り当て
   SOUND_MIXER_LINE2    15   Input source 2 (aux2)      TOWNS では未使用
   SOUND MIXER LINE3    16   Input source 3 (line)      TOWNS では未使用
-------------------------------------------------------------------------------
  表1:  ミキサー・デバイスで制御可能なチャンネルや機能とTOWNS-Linux での働き



____________________________________________________
   4 PC/AT 互換機でハードウェア構成によっては、/dev/mixer だけでなく、
     /dev/mixer1 も使用できます。
   5 Linux / FreeBSD に限らず、やSolaris などのOS でも使用できるサウンドドライ
     バ。以前は、USS やVoxWare とも言われていました。フリーのものとシェアウェア
     のものがある。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
3   ボリュームを操作するアプリケーション                                       5



2.2      TOWNS  で制御可能なチャンネル

    TOWNS では、ハード的にボリューム操作が可能なものとミュートの ON/OFF しかで
  きないものがあります。 このためTOWNS Linux の/dev/mixer で操作できるチャンネ
  ルの中には、 ミュート機能しかできないものがあります。

┏━━━━━━━━━┯━━━━━━━━━━━┯━━━━━━━┯━━━━━━━┓
┃     制御対象     │          識別子      │  チャンネル  │    種別      ┃
┠─────────┼───────────┼───────┼───────┨
┃ 全オーディオ出力 │   SOUND_MIXER_VOLUME │     mono     │  ミュート    ┃
┠─────────┼───────────┼───────┼───────┨
┃     FM 音源      │   SOUND_MIXER_SYNTH  │     mono     │  ミュート    ┃
┠─────────┼───────────┼───────┼───────┨
┃   8bit PCM 音原  │    SOUND_MIXER_PCM   │     mono     │  ミュート    ┃
┠─────────┼───────────┼───────┼───────┨
┃    ライン入力    │    SOUND_MIXER_LINE  │    streo     │電子ボリューム┃
┠─────────┼───────────┼───────┼───────┨
┃    マイク入力    │     SOUND_MIXER_MIC  │     mono     │電子ボリューム┃
┠─────────┼───────────┼───────┼───────┨
┃  CD オーディオ   │     SOUND_MIXER_CD   │     streo    │電子ボリューム┃
┠─────────┼───────────┼───────┼───────┨
┃  16bit PCM 音原  │   SOUND_MIXER_ALTPCM │     streo    │電子ボリューム┃
┠─────────┼───────────┼───────┼───────┨
┃   モデムカード   │   SOUND_MIXER_LINE1  │      mono    │電子ボリューム┃
┗━━━━━━━━━┷━━━━━━━━━━━┷━━━━━━━┷━━━━━━━┛
                         表2:  TOWNS-Linux でのボリューム機構

    チャンネルは、 音源がステレオかモノラルかには関係なくボリュームがLR 独立
  のステレオかモノラルかを示します(*6)。16bit-PCM 音原の制御は、16bit-PCM 音
  原を搭載したMA/MX 以降の機種で有効になります。



3      ボリュームを操作するアプリケーション

    以前のevol やmwxcd などでは、 I/O を直接制御して、 電子ボリュームを制御し
  ていました。

   この方法は、 以下の2 つの問題がありました。

    ◇ I/O を操作する権限が必要であり、 誤って他のI/O を操作してしまう(*7) 可
      能性があること。

    ◇ TOWNS のミキサー関係のI/O では、仕様の関係で正確なボリュームレベルを
      取得できないことがある(*8)。

    ミキサーデバイスは、 TOWNS Linux 独自のデバイスではなく、 Linux の標準の
  デバイスと互換性があります。このため、 xmixer などPC/AT 用に作られたアプリ
  ケーションも動作します。 しかし機能的には、一部がハード的な制約を受けるた
  め制限されます。


3.1      PC/AT  用のアプリケーションが受ける制限事項

    基本的は、TOWNS のデバイスもLinux で標準モデルの考え方に沿った形で実装され
  ています。ライン入力/CD 音声/マイク入力などは、理想とされるモデルと近い構成
  のハードウェアになっていますが、オーディオ機能全体に対するミュートやFM/PCM 
  音源などに対するミュートは、オーディオ機器のボリュームのイメージのスライダや
  ツマミで表現するのは適切ではありません。同様に、ON/OFF しかできないレベル調
  整を100 分率の形式で表示するにも無理があります。 またTOWNS では、 録音源のみ
  を選択することができず、 ライン出力へやスピーカ/ベッドホンと同じようにしか扱
  えません。
____________________________________________________
   6 例えば、8bit PCM 音源は、8bit のステレオ音源として使用できますが、ミキサー
     としては、モノラルになります。
   7 プログラム作成の段階で、発生する問題です。プログラムに問題が無ければ、あま
     り問題はありません。
   8 この際、TOWNS のミキサーデバイス・ドライバは、I/O を読みだして、できるだけ
     正確なボリュームレベルを取得しようとします。この操作がうまく行かないとき、
     ボリュームレベルの読み出しだけでボリュームレベルが変化することもあります。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                         6



4      ミキサーデバイスの基本的な操作方法

    ここでは、 Linux でのミキサーデバイスの基本的なプログラムの書き方を示しま
  す。 ミキサーを操作するプログラムを書く場合に必要な部分を列記します。

    ◇ ヘッダーファイルの取り込み

    ◇ ミキサーデバイスのオープン

    ◇ 使用できるチャンネルの取得

    ◇ ボリューム・レベルの取得と設定

    ◇ ミキサーデバイスのクローズ

    ミキサーデバイスは、 他のデバイスと異なりread()/write() システムコールを
  使用しない特殊なデバイスです。 実際の使用する場合は、ioctl()(*9)システムコ
  ールで行います。

    ミキサーデバイスのioctl() で提供される機能には、 以下のものがあります。

    ◇ ボリュームの制御可能なチャンネルのリスト

    ◇ LR 独立ステレオのチャンネルのリスト

    ◇ ボリュームレベルの取得

    ◇ ボリュームレベルの設定



4.1      ヘッダーファイルの取り込み

    ミキサーなどのサウンド機能を使うには、 Linux 標準のヘッダーファイルの
  linux/soundcard.h を使用します。

    この他に使用するシステム・コール(open()/close()/ioctl())に関係するヘッダー
  ファイルも使用します。

       /***********************************************
        *  I/O  制御のためのインクルード・ファイル
        ***********************************************/
       #include  <fcntl.h>
       #include  <sys/types.h>

       /***********************************************
        *  Linux  のサウンド関係インクルード・ファイル
        ***********************************************/
       #include  <linux/soundcard.h>



____________________________________________________
    9 ioctl() システムコールは、可変引数の関数です。詳しくは、オンラインマニ
      ュアルを見て下さい。


◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                         7



4.2      ミキサーデバイスのオープン/クローズ

    ミキサーを始めデバイスを制御する場合は、まず、使用するデバイスをオープン
  して、使用し終ったらデバイスをクローズします。

       int  main(int  argc,  char  **argv)
       {
             int  mixer;

             mixer  =  open("/dev/mixer",  O_RDWR);
              ・
              ・(この部分にミキサーを操作するコードを記述する)
              ・
             close(mixer);
             return(0);
       }



4.3      使用できるチャンネルの取得

    使用できるボリュームの種類を取得するには、

  ioctl(mixer, SOUND_MIXER_READ_DEVMASK, &devices); 

  を使用します。

  使用できるステレオボリュームの種類を取得するには、

  ioctl(mixer, SOUND_MIXER_READ_STEREODEVS, &streoDevices);

  を使用します。


       void  deviceList(int  mixer)
       {
             int  devices;
             int  streoDevices;
             int  counter,  bitCounter;
             static  const  char  *stereoOrMono[]  =  {"mono",  "stero"};
             const  char  *soundDeviceNames[]     =  SOUND_DEVICE_NAMES;
             const  char  *soundDeviceLabels[]   =  SOUND_DEVICE_LABELS;

             if(ioctl(mixer,  SOUND_MIXER_READ_DEVMASK,  &devices)  >=  0  &&
                         ioctl(mixer,  SOUND_MIXER_READ_STEREODEVS,  &streoDevices)  >=  0)  {
                   for(counter  =  0,  bitCounter  =  0x001;
                               counter  <  SOUND_MIXER_NRDEVICES;++counter,  bitCounter  <<=  1)  {
                         printf("%s  %s\n",  soundDeviceNames[counter],
                               stereoOrMono[(streoDevices  &  bitCounter)  !=  0]);
                   }
             }
       }

    ミキサーデバイス内の各チャンネルの名称・ラベルを示す文字列が、
  SOUND_DEVICE_NAMES / SOUND_DEVICE_LABELS として定義されています。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                         8



4.4      ミキサーデバイスの ioctl  システムコール

    ◇ SOUND_MIXER_READ_DEVMASK

       ボリューム制御可能なチャンネルを取得します。
       制御可能なチャンネルは、SOUND_MIXER_xxxと一対一で対応するSOUND_MASK_xxx
       と言う名前のマスクビットの論理和で表される。 (下の表を参照)
       TOWNS では、 全ミュート/ FM 音源 / 8bit PCM 音源/ 16bit PCM 音源(*10) / 
       CD オーディオ / ライン入力 / マイク入力 / モデムカードとなります。


              ioctl(mixer,  SOUND_MIXER_READ_DEVMASK,  &devices);

┏━━━━━━━━━━━┯━━━━━━━━━━┯━━━━━━┯━━━━━━━┓
┃SOUND_MIXER_xxx 識別子│ビットマスクの識別子│ 16 進数値  │TOWNSでの意味 ┃
┠───────────┼──────────┼──────┼───────┨
┃  SOUND_MIXER_VOLUME  │ SOUND_MASK_VOLUME  │   0x0001   │ マスター出力 ┃
┃                      │                    │            │              ┃
┃   SOUND_MIXER_SYNTH  │ SOUND_MASK_SYNTH   │   0x0008   │   FM 音源    ┃
┃                      │                    │            │              ┃
┃    SOUND_MIXER_PCM   │ SOUND_MASK_PCM     │   0x0010   │ 8bit-PCM 音源┃
┃                      │                    │            │              ┃
┃    SOUND_MIXER_LINE  │ SOUND_MASK_LINE    │   0x0040   │  ライン入力  ┃
┃                      │                    │            │              ┃
┃    SOUND_MIXER_MIC   │ SOUND_MASK_MIC     │   0x0080   │  マイク入力  ┃
┃                      │                    │            │              ┃
┃    SOUND_MIXER_CD    │ SOUND_MASK_CD      │   0x0100   │  CD 音声     ┃
┃                      │                    │            │              ┃
┃  SOUND_MIXER_ALTPCM  │SOUND_MASK_ALTPCM   │   0x0400   │16bit-PCM 音原┃
┃                      │                    │            │              ┃
┃   SOUND_MIXER_LINE1  │ SOUND_MASK_LINE1   │   0x4000   │モデム・カード┃
┗━━━━━━━━━━━┷━━━━━━━━━━┷━━━━━━┷━━━━━━━┛
             表3:  TOWNS-Linux でのチャンネルの対象を判定する識別子


       SOUND_MASK_xxx とSOUND_MIXER_xxx(ビットマスクの識別子) の関係は、 以下
       のようになっています。

       #define SOUND_MASK_xxx    (1 << SOUND_MIXER_xxx)


    ◇ SOUND_MIXER_READ_STREODEV

       LR 独立のステレオボリュームが扱えるチャンネルを取得します。
       LR 独立での制御可能なチャンネルは、SOUND_MIXER_xxx と一対一で対応する
       SOUND_MASK_xxx と言う名前のマスクビットの論理和で表される。
       TOWNS では、 CD オーディオ/ ライン入力/ 16bit PCM 音源10となります。

              ioctl(mixer,  SOUND_MIXER_READ_STEREODEVS,  &streoDevices);

       チャンネルの取得形式は、 SOUND_MIXER_READ_DEVMASK と同じ形式です。


    ◇ SOUND_MIXER_READ_RECMASK

       録音可能な音源として選択可能なチャンネルを取得します。
       制御可能なチャンネルは、SOUND_MIXER_xxxと一対一で対応するSOUND_MASK_xxx
       と言う名前のマスクビットの論理和で表される。

       TOWNS では、得に録音のみのON/OFF が可能なチャンネルが無く、常にライン
       出力される音と同じものが録音の対象になります。 このため便宜上、 TOWNS 
       では、 0 を返すことにしています。

       チャンネルの取得形式は、 SOUND_MIXER_READ_DEVMASK と同じ形式です。
____________________________________________________
   10 もちろん搭載機のみですが...

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                         9



    ◇ SOUND_MIXER_READ_RECSRC

       録音用の対象となっているチャンネルを取得します。
       制御可能なチャンネルは、SOUND_MIXER_xxxと一対一で対応するSOUND_MASK_xxx
       と言う名前のマスクビットの論理和で表される。
       これは、 SOUND_MIXER_READ_DEVMASK と同じ形式です。
       TOWNS では、 CD オーディオ/ ライン入力/ マイク入力としています。
       チャンネルの取得形式は、 SOUND_MIXER_READ_DEVMASK と同じ形式です。

    ◇ SOUND_MIXER_WRITE_RECSRC

       録音用の対象となっているチャンネルを設定します。
       TOWNS では、CD オーディオ/ ライン入力/ マイク入力としていて固定です。
       また、TOWNS では、 機器の選択が無能なため、 変更できません。

       チャンネルの取得形式は、 SOUND_MIXER_READ_DEVMASK と同じ形式です。

    ◇ SOUND_MIXER_READ_xxx or MIXER_READ(SOUND_MIXER_xxx)

       ボリューム・レベルの取得
       xxx の部分は、 取得したいチャンネルになります。
       これらのラベルは、 以下のような関係になっています。

              #define SOUND_MIXER_READ_xxx    MIXER_READ(SOUND_MIXER_xxx)

       次で説明します。

    ◇ SOUND_MIXER_WRITE_xxx or MIXER_WRITE(SOUND_MIXER_xxx)

       ボリューム・レベルの設定
       xxx の部分は、 設定したいチャンネルになります。
       これらのラベルは、 以下のような関係になっています。

              #define SOUND_MIXER_WRITE_xxx    MIXER_WRITE(SOUND_MIXER_xxx)

       次で説明します。

    ◇ SOUND_MIXER_CAPS

       ミキサーデバイスの機能を取得します。
       TOWNS は、 もちろんPC/AT 互換機でも、 現在は、 SOUND_CAP_EXCL_INPUT と
       言う情報のみ取得可能です。

       この情報は、録音源として同時に使用できる複数のチャンネルを指定できるか
       を示します。TOWNS では、 録音源のみの選択が不可能ですので余り意味はあり
       ません。 値は、 複数音源が選択可能の SOUND_CAP_EXCL_INPUT になっています。

       (この値を返すのが適当かどうか良くわかりません。 )

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                        10



4.5      ボリューム・レベルの取得と設定

   アプリケーションがボリュームを取得する場合：

       int  volume;

       ioctl(fd,  MIXER_READ(channel_no),  &volume);

    channel_no は、soundcard.h に定義されているチャンネル番号です。ステレオ
  ボリュームのLR の２つのボリューム・レベル値は、 1 つの変数にまとめて戻され
  ます。

   読み込むチャンネルが固定なら、 以下の例のように読み込むことも出来ます。

       ioctl(fd,  SOUND_MIXER_READ_CD,  &volume);

    最下位の8 ビット(bit7-0) は、左のボリューム・レベル値で、そのすぐ上位の8 
  ビット(bit15-8) は、右のボリューム・レベル値です。上位の16 ビット(bit31-16) 
  は、 未定義で、 かつ値は不定です。

    ステレオボリュームの値から左右のボリューム・レベルは、 以下のように取り出
  します。

       int  left  =  volume  &  0x000000ff;
       int  right  =  (volume  &  0x0000ff00)  >>  8;

   左右のボリューム・レベル値を以下のようにステレオボリュームを設定します。

       int  volume  =  (left  &  0xff)  _  ((right  &  0xff)  <<  8);

       ioctl(fd,  MIXER_WRITE(channel_no),  &volume);

  ※モノラルボリュームの場合は、左のボリューム・レベル値にあたる部分が有効に
    なります。しかしながら、 左右のボリューム・レベル値は、 同じ値を設定した
    方が良いでしょう。

   レベル設定をするチャンネルが固定なら、 以下の例のように設定することも出来ます。


       ioctl(fd,  SOUND_MIXER_WRITE_CD,  &volume);

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                        11



4.6      ソフトでのボリューム・レベルとハードのボリューム・レベル

    ミキサーデバイスでは、 ボリューム・レベルを0 〜100 の範囲で表しています。 
  0 がOFF にあたり、100 は、最大音量になります。 しかし、ハードウェアで0〜100 
  までの101 段階のボリューム値が、 厳密に割り当てあてられているわけではありま
  せん。

    TOWNS の電子ボリュームでは、 ハードウェアで66 段階のボリューム・レベルが
  可能になっていてこれを101 段階のボリューム値にから調整して割り当てています。

    また、 FM 音源と8bit PCM 音源、 およびオーディオ出力は、 電子ボリュームに
  よるボリューム・レベルの設定ができません。 しかしながら、 ON/OFF の2 段階の
  設定をミキサーデバイスで行なえるようにします。

┏━━━━━━━━┯━━━━━━━━━━┯━━━━━━━━━┯━━━━━━┓
┃   制御対象     │      識別子        │    変換手法      │ ステップ数 ┃
┠────────┼──────────┼─────────┼──────┨
┃ オーディオ出力 │ SOUND_MIXER_VOLUME │                  │            ┃
┠────────┼──────────┤100 〜50 →0dB,   │            ┃
┃    FM 音源     │  SOUND_MIXER_SYNTH │                  │   2 段階   ┃
┠────────┼──────────┤    49 〜0 →-∞dB│            ┃
┃ 8bit PCM 音原  │   SOUND_MIXER_PCM  │                  │            ┃
┠────────┼──────────┼─────────┼──────┨
┃  ライン入力    │  SOUND_MIXER_LINE  │                  │            ┃
┠────────┼──────────┤                  │            ┃
┃  マイク入力    │   SOUND_MIXER_MIC  │                  │            ┃
┠────────┼──────────┤100〜0→0〜32dB,  │            ┃
┃ CD オーディオ  │   SOUND_MIXER_CD   │                  │  66 段階   ┃
┠────────┼──────────┤  -∞dB(0:5dB単位)│            ┃
┃ 16bit PCM 音原 │ SOUND_MIXER_ALTPCM │                  │            ┃
┠────────┼──────────┤                  │            ┃
┃  モデムカード  │  SOUND_MIXER_LINE1 │                  │            ┃
┗━━━━━━━━┷━━━━━━━━━━┷━━━━━━━━━┷━━━━━━┛

                表4:  TOWNS-Linux での実際のボリューム・レベル

    このことから実際に設定されたボリューム・レベルの値は、 設定しようとした値
  と同じとは限らず少し小さい値をとることがあります。

   これは、 以下のようなことを示します。

       int  volValue;
       int  volume  =  (left  &  0xff)  _  ((right  &  0xff)  <<  8);

       volValue  =  volume;
       ioctl(fd,  MIXER_WRITE(channel_no),  &volValue);

    このようにした場合、 ioctl(fd, MIXER_WRITE(channel_no), &volValue); で
  volValue に格納されている値へのボリュームレベル設定をミキサーデバイスに依頼
  します。

    ミキサー・デバイスドライバ側は、 要求されたレベルに設定しようとしますが、
  ハード的な制約のために希望するレベルにならず、変数volume と変数volValue は、
  値が異なることもあります。

    この操作でioctl() は、設定しようとした値をvolValue に格納して渡し、設定で
  きた値を volValue に戻します。取得した値は、設定直後にMIXER_READ(channel_no)
  で読み出したボリューム値と同じです。

    なお、通常のボリュームでは、設定しようとした値と設定できた値は、あまり差が
  ありませんが、ミュートのみのデバイスでは、この差は大きく違うことが多いので
                ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
  注意して下さい。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                        12



4.7      TOWNS  依存のインクルードファイル

    TOWNS の電子ボリュームでは、 ハードウェア的に66 段階のボリューム・レベル
  が設定可能なのですが、 OSS との互換性のため0 〜100 のボリューム・レベル値に
  変換して取得/設定を行ないます。

    しかしながら、TOWNS だけでボリューム・レベルを扱う場合には、この『66 段階』
  の形式は、減衰量に近い形式で扱うことが出来るので便利です。

    66 段階形式でボリューム・レベルを扱うためには、 linux/townsvol.h のインク
  ルードファイルにあるマクロなどを利用することを進めます。

┏━━━━━━┯━━━━━━━━━┯━━━━━━━┯━━━━━━━━━━━━┓
┃66 段階形式 │      ラベル      │   減衰量     │  デシベルへの変換方法  ┃
┠──────┼─────────┼───────┼────────────┨
┃      0     │MINIMUM_LEVEL_MUTE│   -∞ dB     │     ---例外判定---     ┃
┠──────┼─────────┼───────┼────────────┨
┃      1     │  MINIMUM_LEVEL_1 │  -32.0dB     │                        ┃
┠──────┼─────────┼───────┤                        ┃
┃      2     │  MINIMUM_LEVEL_2 │  -31.5dB     │                        ┃
┠──────┼─────────┼───────┤([66段階値] - 65)÷ 2dB ┃
┃    3〜64   │       ---        │ -31.0〜-0.5dB│                        ┃
┠──────┼─────────┼───────┤                        ┃
┃     65     │   MAXIMUM_LEVEL  │   0.0dB      │                        ┃
┗━━━━━━┷━━━━━━━━━┷━━━━━━━┷━━━━━━━━━━━━┛
                   表5:  66 段階形式のボリュームレベルと減衰量

    linux/townsvol.h  の中には、 他にもTOWNS 依存の情報もあります。なお、ここ
  のマクロでは、USS となっているところは、現在は、OSS と呼ばれるサウンドドライ
  バの昔の名前を元に命名したマクロです。

  リネームした方が良いのかも知れませんが元のままになっています。

           ◇ TOWNS_MUTE_DEVICES 識別子：

              ON/OFF のみ2 段階の設定しかできない、 チャンネルのビットマスク。
              実際には、FM 音源/ 8bit PCM 音源/ オーディオ出力全体のミュート
              機能を指します。

           ◇ USStoTowns66(volume-level ) マクロ：

              ioctl でボリュームの取得/設定のときの値(引数volume-level)を0-65 
              の 66 段階形式に変換します。

           ◇ Towns66toUSS(volume-level ) マクロ：

              0-65 の66 段階形式の音量値(引数volume-level) からioctl でボリュ
              ームの取得/設定のときの値に変換します。

           ◇ USStoTowns2(volume-level ) マクロ：

              ioctl でボリュームの取得/設定のときの値(引数volume-level ) を
              0--1(ミュートON/OFF) の2 段階形式に変換します。 
              (ミュートのみのチャンネル用)

           ◇ Towns2toUSS(volume-level ) マクロ：

              0--1(ミュートON/OFF) の2 段階形式の音量値(引数volume-level) から
              ioctl でボリュームの取得/設定のときの値に変換します。
              (ミュートのみのチャンネル用)

           ◇ TSOUND_DEVICE_LABELS (文字列配列) ：

              linux/soundcard.h の中のSOUND_DEVICE_LABELS をTOWNS 用にしたもの。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                        13



              実際には、 Vol →Mute / Pcm2 →Pcm16 / Line1 →Modem に変えてい
              ます。 TOWNS で使っていないものは、 元のままです。

           ◇ TSOUND_DEVICE_NAMES (文字列配列) ：

              linux/soundcard.h の中のSOUND_DEVICE_NAMES をTOWNS用にしたもの。
              実際には、vol →mute / pcm2 →pcm16 / line1 →modem に変えていま
              す。TOWNS で使っていないものは、 元のままです。

───────────────────────────────────────
        識別子         番号        意味             TOWNS での機能割り当て                     
───────────────────────────────────────
 SOUND_MIXER_VOLUME      0      マスター出力           全体のミュート

  SOUND_MIXER_SYNTH      3  シンセサイザー(FM音源)  FM 音源(ミュートのみ可)

   SOUND_MIXER_PCM       4        PCM 音原          8bit-PCM出力(ミュートのみ)

  SOUND_MIXER_LINE       6       ライン入力             ライン入力

   SOUND_MIXER_MIC       7       マイク入力             マイク入力

   SOUND_MIXER_CD        8      CD オーディオ          CD オーディオ

 SOUND_MIXER_ALTPCM     10      Alternate PCM       16bit-PCM音原(搭載機のみ)

  SOUND MIXER LINE1     14     Input source1(aux1)  モデム・カードに割り当て                   
───────────────────────────────────────
 表6:  ミキサー・デバイスで制御可能なチャンネルや機能とTOWNS-Linux での働き


┏━━━━━━━━━━┯━━━━━━━━━━┯━━━━━━━┯━━━━━━┓
┃      OSS 標準      │  TOWNS 用 ドライバ │              │            ┃
┠─────┬────┼─────┬────┤     役割     │   TOWNS    ┃
┃   名称   │ ラベル │   名称   │ ラベル │              │            ┃
┠─────┼────┼─────┼────┼───────┼──────┨
┃  "vol"   │"Vol "  │ "mute"   │ "Mute "│ マスター出力 │ 全ミュート ┃
┃          │        │          │        │              │            ┃
┃  "bass"  │"Bass " │ "bass"   │ "Bass "│低音レベル設定│  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "treble" │"Trebl" │ "treble" │ "Trebl"│高音レベル設定│  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "synth"  │"Synth" │ "synth"  │ "Synth"│シンセ(FM音源)│  FM音源    ┃
┃          │        │          │        │              │            ┃
┃  "pcm"   │ "Pcm " │ "pcm"    │ "Pcm " │   PCM 音原   │  8bit-PCM  ┃
┃          │        │          │        │              │            ┃
┃"speaker" │"Spkr " │"speaker" │ "Spkr "│ スピーカ出力 │  未使用    ┃
┃          │        │          │        │              │            ┃
┃  "line"  │"Line " │ "line"   │ "Line "│  ライン入力  │ ライン入力 ┃
┃          │        │          │        │              │            ┃
┃  "mic"   │ "Mic " │ "mic"    │ "Mic " │  マイク入力  │ マイク入力 ┃
┃          │        │          │        │              │            ┃
┃  "cd"    │ "CD "  │ "cd"     │ "CD "  │    CD 音声   │  CD 音声   ┃
┃          │        │          │        │              │            ┃
┃  "mix"   │ "Mix " │ "mic"    │ "Mic " │録音時のモニタ│  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "pcm2"   │"Pcm2 " │ "pcm16"  │ "Pcm16"│   代替のPCM  │  16bit-PCM ┃
┃          │        │          │        │              │            ┃
┃  "rec"   │ "Rec " │ "rec"    │ "Rec " │   録音レベル │  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "igain"  │"IGain" │ "igain"  │ "IGain"│入力利得レベル│  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "ogain"  │"OGain" │ "ogain"  │ "OGain"│出力利得レベル│  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "line1"  │"Line1" │ "modem"  │ "Modem"│  入力1(aux1) │モデムカード┃
┃          │        │          │        │              │            ┃
┃ "line2"  │"Line2" │ "line2"  │ "Line2"│  入力2(aux2) │  未使用    ┃
┃          │        │          │        │              │            ┃
┃ "line3"  │"Line3" │ "line3"  │ "Line3"│  入力3(line) │  未使用    ┃
┗━━━━━┷━━━━┷━━━━━┷━━━━┷━━━━━━━┷━━━━━━┛
                      表7:  ミキサー・デバイスのチャンネル名称

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                        14



4.8      TOWNS  用のヘッダーファイルの取り込み

     TOWNS Linux 独自の機能を使うためには、linux/townsvol.h のヘッダーファイ
   ルを取り込みます。以下のようにすると、 TOWNS の識別子が#define されている
   ときのみTOWNS Linux 独自のヘッダーファイルを読み込みます。 これを使用する
   場合でも、Linux 標準の linux/soundcard.h は、使用します。

       #include  <stdio.h>
       #include  <stdlib.h>

       /***********************************************
        *  I/O  制御のためのインクルード・ファイル
        ***********************************************/
       #include  <fcntl.h>
       #include  <sys/types.h>

       /***********************************************
        *  Linux  のサウンド関係インクルード・ファイル
        ***********************************************/
       #include  <linux/soundcard.h>
       #ifdef  TOWNS
       # include  <linux/townsvol.h>
       #endif  /*TOWNS*/

    #define TOWNS でTOWNS の識別子を定義するよりもMakefile/Imakefile などで、
   cc のオプションに -DTOWNS  を指定すると良いでしょう。


4.9      TOWNS  でのチャンネルに関する情報の取得

    TOWNS では、 ミュートのみの機能をもつボリュームの種類を取得するには、
  TOWNS_MUTE_DEVICES を使用できます。
    SOUND_DEVICE_LABELS  などの代わりにTOWNS  独自に割り当てられたチャンネル
  に置き換えた TSOUND_DEVICE_NAMES / TSOUND_DEVICE_LABELS を使用することも出
  来ます。

       void  deviceList(int  mixer)
       {
           int devices;
           int streoDevices;
       #ifdef TOWNS
            int muteDevices = TOWNS_MUTE_DEVICES;
       #endif /*TOWNS*/
           int counter, bitCounter;
           static const char *stereoOrMono[] = {"mono",  "stero"};
       #ifdef TOWNS
           const char *soundDeviceNames[]  = TSOUND_DEVICE_NAMES;
           const char *soundDeviceLabels[] = TSOUND_DEVICE_LABELS;
           static const char *muteType[] =  {"",  "mute"};
       #else
           const char *soundDeviceNames[] = SOUND_DEVICE_NAMES;

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                        15



           const char *soundDeviceLabels[] = SOUND_DEVICE_LABELS;
       #endif  /*TOWNS*/

           if(ioctl(mixer, SOUND_MIXER_READ_DEVMASK, &devices) >= 0 &&
               ioctl(mixer, SOUND_MIXER_READ_STEREODEVS, &streoDevices) >= 0) {
               for(counter = 0, bitCounter = 0x001;
                   counter < SOUND_MIXER_NRDEVICES;++counter, bitCounter <<= 1) {
       #ifdef  TOWNS
                   printf("%s  %s  %s"n",  soundDeviceNames[counter],
                         stereoOrMono[(streoDevices & bitCounter) !=  0],
                             muteType[(muteDevices & bitCounter) != 0]);
       #else
                   printf("%s  %s"n", soundDeviceNames[counter],
                       stereoOrMono[(streoDevices & bitCounter) != 0]);
       #endif  /*TOWNS*/
               }
           }
       }


4.10       TOWNS  独自のデシベル形式でのボリュームレベル取得

    以下は、 ステレオのボリュームでボリュームレベルを取得して、 デシベル形式
  にする方法です。

  モノラルのボリュームでは、 左ボリューム部分のみを使えば良いです。

       ioctl(mixer,  MIXER_READ(channel),  &level);
       left   =  level  &  0x000000ff;
       right  =  (level  &  0x0000ff00)  >>  8;
       gainForTowns( leftString,  USStoTowns66( left));
       gainForTowns(rightString,  USStoTowns66(right));

    上記のサンプルには、gainForTowns() と言う関数を使っています。この関数に
  は、USStoTowns66() マクロを使ってOSS 互換の0〜100 までのボリュームレベルを
  TOWNS のハードウェア仕様に合わせた、 66 段階形式にした値を渡します。

    以下は、66段階形式でのレベルからデシベル形式の文字列にするgainForTowns()
  と言う関数です。


       void gainForTowns(char *string, int volume)
       {
           if(volume > 0) {
                sprintf(string, "%4.1fdB", (volume - 65) / 2.0);
           } else {
               sprintf(string,  "   off");
           }
       }

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
4   ミキサーデバイスの基本的な操作方法                                       16



4.11       TOWNS  独自のデシベル形式でのボリューム操作

    以下は、もっとも単純なTOWNS ハードウェア仕様にそった減衰量の66 段階形式
  をOSS互換の0〜100までのボリュームレベルに変換してレベルを設定する処理です。

       double lLevel = -0.5      /* 左減衰量：-0.5 dB  */
       double rLevel = -0.5      /* 右減衰量：-0.5 dB  */

       volume = Towns66toUSS((int)(lLevel * 2 + MAXIMUM_LEVEL));
       volume = Towns66toUSS((int)(rLevel * 2 + MAXIMUM_LEVEL)) << 8;
       ioctl(mixer, MIXER_WRITE(channel), &volume);

    なお、ボリュームレベルを減衰量の浮動小数点形式で、あらわした場合、OSS
  互換の0 にあたる-∞ dB は、 表せません。 この部分は例外処理が必要です。




◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
5   ミキサー・デバイスドライバ                                                17



5      ミキサー・デバイスドライバ

    ここでは、TOWNS Linux のミキサー・デバイスのドライバが、どのように作られ
  ているかを説明します。


5.1      TOWNS  のサウンド・デバイス

    UNIX でI/O 処理を行うときは、そのデバイス・ファイルをオープンしてread()
  / write() /ioctl() といったシステムコールを使用してデバイスを操作します。 
  サウンド・ドライバでも同様です。デバイスには、キャラクタデバイスとブロック
  デバイスがあり、ブロックデバイスは、主にSCSI などのディスクを扱うために使
  われます。 サウンド・デバイスは、 キャラクタデバイスです。

    デバイス・ファイルは、/dev/ (*11) 配下に置かれています。ls -l で見てもら
  うとわかりますが、デバイス・ファイルには、 2 つの番号が割り当てられていま
  す。 この番号は、 メジャーデバイス番号とマイナーデバイス番号といいます。

    TOWNS Linux でのサウンド・ドライバは、14番号(*12)のメジャーデバイス番号
  が割り当てられています。

    TOWNS のサウンド・ドライバは、Linux 標準のデバイスとTownsOS (*13) との
  互換性を考えて作られたデバイスの2 種類が存在します。このように2 種類があ
  るためマイナーデバイス番号は、独自の構成になっています。

   TOWNS Linux でのサウンド・ドライバのデバイス番号を以下にまとめます。

───────────────────────────────────────
  デバイスファイル  MAJOR   MINOR   データ形式  録／再        再生形式       
───────────────────────────────────────
  /dev/midi           14       0                       (MIDI 出力)

  /dev/midiA          14       0                       (MIDI 出力)

  /dev/midiB          14       1                       (MIDI 出力)

  /dev/seq            14      16                        (SMF 演奏)

  /dev/seqA           14      16                        (SMF 演奏)

  /dev/seqB           14      17                        (SMF 演奏)

  /dev/seqctl         14      32                     (シーケンサ制御)

  /dev/pcm            14      64       SND      再生    8bit, モノラル

  /dev/pcmrec         14      65       SND      録音    8bit, モノラル

  /dev/dsp8stereo     14      66       SB16     再生    8bit, ステレオ

  /dev/audiostereo    14      67       SUN      再生    8bit, ステレオ

  /dev/pcm8stereo     14      68    SND(stereo) 再生    8bit, ステレオ

     _                14      69                        _

  /dev/dsp8mono       14      70       SB16     再生    8bit, モノラル

  /dev/audiomono      14      71       SUN      再生    8bit, モノラル

  /dev/mixer          14      80                (ミキサー制御)

  /dev/pcm16          14     128    SND(16bit)  再生   16bit, ステレオ（※１）

  /dev/pcm16rec       14     129    SND(16bit)  録音   16bit, ステレオ（※１）

  /dev/dsp16          14     130      SB16      再生   16bit, ステレオ（※１）

  /dev/fm             14     240                    (FM/PCM 音源制御)         
───────────────────────────────────────

※１16bit PCM 音源搭載機種のみ

/dev/mixer1, /dev/sequencer, /dev/sndstat は、 特に使われていないようです。
____________________________________________________
  11 他の場所に配置することもできますが、ファイルの配置をわかりやすくするた
     めUNIX では、伝統的に/dev/ 配下に置かれています。
  12 PC/AT 互換機のLinux と同じメジャーデバイス番号です
  13 SND 形式のものがTownsOS 互換のデバイス番号です

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
5   ミキサー・デバイスドライバ                                                18



5.2      サウンド・デバイスとミキサー・デバイスの初期化

    サウンド・デバイスの初期化は、drivers/char/mem.cの中からsoundcard_init()
  を呼び出します。この soundcard_init() で14 番のメジャーデバイス番号に対応
  するI/O の処理ルーチンを登録14します。 また、一部ボリュームレベルの初期化
  を行います。TOWNS のサウンド・デバイスは、マイナーデバイス番号を (*16) で
  区切って大まかに割り当ててあります。

    デバイスの初期化の際に、I/O 処理ルーチンを登録しますが、この登録のときに
  は、以下のfile_operations 構造体を用います。

       struct file_operations {
           int (*lseek)(struct inode *, struct file *, off_t, int);
           int (*read)(struct inode *, struct file *, char *, int);
           int (*write)(struct inode *, struct file *, const char *, int);
           int (*readdir)(struct inode *, struct file *, void *, filldir_t);
           int (*select)(struct inode *, struct file *, int, select_table *);
           int (*ioctl)(struct inode *, struct file *, unsigned int, unsigned long);
           int (*mmap)(struct inode *, struct file *, struct vm_area_struct *);
           int (*open)(struct inode *, struct file *);
           void (*release)(struct inode *, struct file *);
           int (*fsync)(struct inode *, struct file *);
           int (*fasync)(struct inode *, struct file *, int);
           int (*check_media_change)(kdev_t dev);
           int (*revalidate)(kdev_t dev);
       };



____________________________________________________
  14 最初に実装されたのが、MIDI であるため関数名などの識別子は、その関係で
     命名に影響を受けています。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
5   ミキサー・デバイスドライバ                                                19



   TOWNS のサウンドドライバでは、 以下のルーチンが登録されています。

       static struct file_operations fmmidi_fops =  {
           NULL,            /* seek    */
           fmmidi_read,     /* read    */
           fmmidi_write,    /* write   */
           NULL,            /* readdir */
           fmmidi_select,   /* select  */
           fmmidi_ioctl,    /* ioctl   */
           fmmidi_mmap,     /* mmap    */
           fmmidi_open,     /* open    */
           fmmidi_release,  /* release */
           NULL             /* fsync   */
       };



5.3      サウンド・デバイスの構成

    サウンドドライバは、 MIDI/FM 音源/PCM 音源/ミキサーなどデバイスから構成
  されています。

    しかし、 システムコールから呼び出される最初に段階では、 MIDI やPCM など
  と区別されている分けではなく、サウンドデバイスの全てを、ひとまとめにされた
  まま、ドライバのI/O 処理が呼び出されます。

    この呼び出された処理は、 オープンしているデバイスのマイナーデバイス番号
  で対応する処理へ振り分けられています。 中には、 処理自体が必要無いものや
  サポートされない機能もあるため、 各マイナーデバイス毎に対応する処理がある
  か(*15) どうかまとめました。

───────────────────────────────────────
               総合      MIDI  SMF  seqctl  PCM ミキサ  16bitPCM  FM/PCM音源
───────────────────────────────────────
   seek         _                               未使用

   read   fmmidi_read()   ×    ×    ×    ◯    ×        ◯       ◯

  write   fmmidi_write()  ◯    ◯    ×    ◯    ×        ◯       ◯

 readdir        _                               未使用

  select  fmmidi_select() ×    ×    ×    ◯    ×        ◯       ×

  ioctl   fmmidi_ioctl()  ？    ？    ◯    ◯    ◯        ◯       ◯

  mmap    fmmidi_mmap()   ×    ×    ×    ×    ×        ◯       ×

  open    fmmidi_open()   ◯    ◯    ◯    ◯    ◯        ◯       ◯

 release fmmidi_release() ◯    ◯    ×    ◯    ◯        ◯       ◯

  fsync                                          未使用
───────────────────────────────────────
                            表8:  サウンド・ドライバの構成


    実際にサウンド・デバイスのシステムコールによって呼び出される処理の例を
  示します。


       /*  Device  Driver  routines.  */
       static  int  fmmidi_open(  struct  inode  *inode,  struct  file  *file)
       {
             int  dev;
____________________________________________________
  15 ここでは、各処理に対応して呼び出される処理がある場合に、"◯" にしています
     が、サポートされていないことを示すためや、拡張用に準備だけされている場合
     もあります。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
5   ミキサー・デバイスドライバ                                                20



             dev  =  inode->i_rdev;
             dev  =  MINOR(dev);

             switch(dev & FMIDI_MINOR_MASK) {
             case  FMIDI_MIDI:
                   return midi_open(inode, file);
                   break;
             case  FMIDI_SEQ:
                   return seq_open(inode, file);
                   break;
             case  FMIDI_SEQCTL:
                   return 0;
                   break;
             case  FMIDI_PCM:
                   return pcm_open(inode, file);
                   break;
             case  FMIDI_MIXER:
                   return towns_mixer_open(inode, file);
                   break;
             case  FMIDI_PCM16:
                   return pcm16_open(inode, file);
                   break;
             case  FMIDI_FM:
                   return fmpcm_open(inode, file);
                   break;
             }
             return  -ENODEV;
       }


    ここでは、open() システムコールによって呼び出されてくるドライバ側の処理
  の例を示します。ここの処理では、 まずオープンされている16 デバイスのマイナ
  ーデバイス番号を取得します。

    それから、 switch/case でMIDI /PCM などの各処理に振り分けられています。



5.4      サウンド・デバイスとミキサー・デバイスのシステムコール

    ミキサー・デバイスは、read() / write() といった一般的なシステムコールを
  持たず、open() / close() / ioctl() システムコールに対応した処理しか使われ
  ません。

    しかもopen()/close() でも/dev/mixer は、 複数の処理からのオープンを禁止
  (*17)していません。

    そのためミキサー・デバイスでは、 ioctl() システムコールに機能が集中して
  います。 ここで、 4 章に記述した操作を処理するようになっています。



____________________________________________________
  16 この例は、オープン処理なので、オープンされようとしていると表記したの方
     が、適当でしょうが...
  17 必要であれは、ロックできるようにしていますが、#ifdef〜#endif で外しています。

◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
A   参考文献・情報源                                                          21



A       参考文献・情報源

    ◇ 書籍

           -  LINUX マルチメディアガイド
              著者：Jeff Tranter      訳者：山形浩生     ISBN4-900900-31-1

           -  改訂3 販FM TOWNS テクニカルデータブック
              著者：千葉憲昭     ISBN4-7561-0467-3

           -  改訂版UNIX デバイスドライバ
              著者：Janet I. Egan / Thomas J. Teixeira
              監訳：三田典玄 翻訳：野中浩一/ 大西照代

           -  Linux Device Drivers 18
                               (http://www.oreilly.com/catalog/linuxdrive/)
              著者： By Alessandro Rubini


    ◇ JF 文書     (http://epsenewsc.gee.kyoto-u.ac.jp/JF/JF.html)

           -  The Linux Sound HOWTO
              著者：Jeff Tranter      訳者：小島光弘/ 水原文

           -  The Linux Sound Playing HOWTO
              著者：Yoo C. Chung      訳者：藤原輝嘉


    ◇ Open Sound System(OSS) ホームページ     (http://www.4front-tech.com/)


    ◇ Hacker's Guide to VoxWare 2.4(second draft) 19  
       著者：Hannu Savolainen


    ◇ JM project ホームページ
       (http://www.linux.or.jp/projects/jman/JM.html)


    ◇ TOWNS and GNU/Linux
       (http://www.komaba.ecc.u-tokyo.ac.jp/ cc76724/towns.html)

       wmmixer と言うアプリケーションをTOWNS で使用する方法についての情報が
       あります。

    ◇ TOWNS Linux ドキュメント

           -  サウンド関連のドキュメント
              (/usr/src/linux/Documentation/TOWNS/sound.txt)

           -  ミキサーのドキュメント
              (/usr/src/linux/Documentation/TOWNS/mixer.txt)

           -  ミキサー版evol のマニュアル     (man evol)


    ◇ デバイスドライバのソースコード

           -  TOWNS Linux サウンドドライバ   (/usr/src/linux/drivers/tsound)

           -  Linux 標準のサウンドドライバ   (/usr/src/linux/drivers/sound)

____________________________________________________
  18 英語は苦手なので読んでいません。日本語化が期待される書籍ですね。
  19 以前、置いてあったURL に存在しない様なので入手困難だと思います。
◇
　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　‐　◇
◇
A   参考文献・情報源                                                          22



    ◇ TOWNS ミキサー用ボリューム制御アプリケーション

           -  evol-mixer

                   既存のTOWNS 専用のボリューム制御コマンドのevol ミキサー
                   対応に作り直したもの。 以前のevol と共通のオプションが
                   使用できます。 コマンド名は、 通常evol です。

           -  mwxcd(Version 1.23aplha 以降)

                   X11R6 用の CD-Player。ユーザーインターフェースは、旧バー
                   ジョンと同じ。 デフォルトで5 秒おきにレベルを取得する。
           -  tmixer

                   X11R6 用のミキサー操作アプリケーション。ユーザーインター
                   フェースは、mwxcd と同じ。 デフォルトで5 秒おきにレベル
                   変更をチェックする機能を持ちます。

┏━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━┓
┃本 TEXT 版のドキュメントは、TOWNS 用のカーネル配布に添付するため、LaTeX 版┃
┃ドキュメントを dvi2tty でテキスト化したものをテキストエディタで再編集した ┃
┃物です。　　　　　　　　　　　　　　　　　　　　　　　　　　　　　　　　　┃
┃LaTeX/DVI/PostScript版 のドキュメントは、NIFTY SERVE の FTOWNS のデータラ ┃
┃イブラリや http://member.nifty.ne.jp/nmaruichi/ から入手できます。　　　　┃
┗━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━┛
