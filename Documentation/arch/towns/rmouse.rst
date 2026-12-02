■ FMRマウス

  Linux Input Driver 仕様の FMRマウスドライバです。
  FMRマウス(キーボード横のコネクタに接続するタイプのマウス)をアクセス
  する時に使います。X Window System 等で使えます。

  デバイス名： 
    /dev/input/mouseX	最初にロードしたものから X=0, 1,... となる。
    /dev/input/mice	全てのマウス

	mknod /dev/input/mouse0 c 13 32
	mknod /dev/input/mouse1 c 13 33
	mknod /dev/input/mice c 13 63
      などとして作成してください。

  ドライバ作成：
	Character devices - FM-TOWNS drivers - FM-TOWNS Keyboad Extention support
	Input device support - TOWNS FMR-Mouse support
    を有効にしてください。
    モジュール名は fmrmouse です。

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

1998,1,19.
2004,7,18.
