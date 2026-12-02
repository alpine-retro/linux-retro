■ IC-CARD ドライブ

  IC MEMORY CARD をアクセスするときに使います。

  デバイス名： /dev/iccard

  使用例：
　・DOS フォーマットの ICカードを mount する。
　　　mount -t msdos /dev/iccard /mnt

  ・IC MEMORY CARD（2MB）を ext2-fs を作成し、mount する。
　　　mke2fs -c /dev/iccard 2048
      mount -t ext2 /dev/iccard /mnt

  ・IC MEMORY CARD（8MB）を SWAPに使う。
　　　mkswap -c /dev/iccard 8192
      swapon /dev/iccard

  ・IC MEMORY CARDの容量を指定してモジュールを組み込む。
    (1MBytesのカードの場合)
	modprobe fmiccard size=1024

  カーネル生成：
    IC memory card support に y または m と答えます。


　［注意］
　　アクセス中、mount 中はメディアを取り出さないで下さい。

2001.04.04
