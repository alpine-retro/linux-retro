■ マウス

  Linux Input Driver 仕様のマウスドライバです。
  TOWNSマウスをアクセスするときに使います。
　X Window System や selection（cut & paste) で使います。

  デバイス名： 
    /dev/input/mouseX	最初にロードしたものから X=0, 1,... となる。
    /dev/input/mice	全てのマウス

	mknod /dev/input/mouse0 c 13 32
	mknod /dev/input/mouse1 c 13 33
	mknod /dev/input/mice c 13 63
      などとして作成してください。

  ドライバ作成：
	Character devices - FM-TOWNS drivers - Fujitsu TOWNS pad port support
	Input device support - TOWNS mouse
    を有効にしてください。
    モジュール名は townsmouse0(左), townsmouse1(右) です。

  設定:
    XF86Configのマウス関連の部分を
Section "Pointer"
    Protocol   "PS/2"
    Device     "/dev/input/mice"
    Emulate3Buttons 2
    Emulate3Timeout    50
EndSection
   などの様に書き換えてください。

  詳細は linux/Documentation/input/input.txt を参照してください。


1996,5.25.
1996,7,18.
2004,7,18.
