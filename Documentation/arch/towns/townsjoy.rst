■ joystick 互換 パッドドライバ

  AT 用 Linux の joystick 互換ドライバーです。
  ２ボタン・パッド、マーティーパッド、６ボタン・パッド、
  アナログ・ジョイスティックに対応しています(と思う)。

  デバイス名：
    /dev/input/js0, /dev/input/js1

    /dev/input/js? がない場合は次のようにして作成して下さい。
	cd /dev
	mkdir input
	mknod input/js0 c 13 0
	mknod input/js1 c 13 1


    古い /dev/js? が必要ない方は以下のようにして下さい。
	cd /dev
	rm js*
	ln -s input/js0 js0
	ln -s input/js1 js1

  組み込み方法
    現在モジュールとしてのみ使用可能です。
	modprobe joydev
	modprobe townsjoy townsjoy=1,0
    のようにしてください。

    "townsjoy=" に与えるパラメータは以下の様に指定して下さい。
	townsjoy=左,右

    左、右に与える数字の意味は以下のとおりです。
	0 : なし (パッド以外のものの時も)
	1 : 2 ボタンパッド
	2 : 6 ボタンパッド
	3 : MARTY パッド
	4 : アナログジョイティック (パッドとして使用)
	5 : アナログジョイティック (アナログジョイティックとして使用)

    例えば左ポートにマウス、右ポートに6 ボタンパッドが接続されている時は
	modprobe townsjoy townsjoy=0,2
    とします。


  対応アプリケーション:
    AT 用の linux の joystick 対応になっているものなら変更なしで動くと
    思います。
	http://atrey.karlin.mff.cuni.cz/~vojtech/joystick/
	http://artax.karlin.mff.cuni.cz/~vojtech/joystick/
	http://www.trylinux.com/projects/joystick/
    を参考にして下さい。


  カーネル生成方法:
    現在モジュールしか対応していないので
	Enable loadable module support		CONFIG_MODULES
	Kernel module loader			CONFIG_KMOD
    を有効にした後
	Joystick support				CONFIG_JOYSTICK
	FM-TOWNS PAD(joystick compatible) support	CONFIG_INPUT_TOWNSJOY
    に m と答えてください。

  チェック方法
	http://atrey.karlin.mff.cuni.cz/~vojtech/joystick/
	http://artax.karlin.mff.cuni.cz/~vojtech/joystick/
	http://www.trylinux.com/projects/joystick/
    にある joystick パッケージ (joystick-...gz) に含まれる
	jstest
    というプログラムで動作を確認して下さい。
    使用方法などはパッケージに含まれる README を参照して下さい。

2000/08/26
