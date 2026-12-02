■ Floppy ドライブ

  TOWNS 内蔵 及び 外付けの floppy drive をアクセスする時に使います。
　扱えるメディアのフォーマットは
  ・2DD(720K)
  ・japanese2HD(1232KB, 1024byte/sector)
  ・2HC(1200KB, 512byte/sector)
  ・2HD(1440KB) 
  です。
  2HD(1440KB) に書き込めるのは３モード・ドライブ搭載機種のみです。

  デバイス名          Major Minor    フォーマット
    /dev/fd[0〜3]        2  0〜3      自動識別
    /dev/fd[0〜3]h1200   2  8〜11     5 inch 2HD (1200K)
    /dev/fd[0〜3]h720    2  24〜27    5 inch, 3.5 inch 2DD
    /dev/fd[0〜3]H1440   2  28〜31    3.5 inch 2HD (1440K)
    /dev/fd[0〜3]J2HD    2  48〜51    5 inch, 3.5 inch 2HD (1232K)
             ↑
   　　　　ここの数字が「ドライブ」を表します。
    　　　　0,1 は内蔵ドライブで, 2,3 は外付けドライブです。

  ユーティリティ：
    フォーマッタ	fdformat  デバイス名
	fd[0-4] は、auto-detect 用のデバイスですから、このデバイスでは
        フォーマットはできません。
	フォーマットには Minor番号（上述）が ４以上のデバイスを使います。

    パラメータ設定
	setfdprm [ -p ] dev name
	setfdprm [ -p ] dev size sect heads tracks stretch gap rate \
			spec1 fmt_gap
	setfdprm [ -c | -y | -n ] dev

	size:	フォーマット後の ディスクの容量。単位は 512yte。
	sect:	512byte 換算の トラック当たりのセクタ数。
	hds:	ヘッド数。通常は２。
	trk:	トラック数。というよりはシリンダ数。
	stre:	ストレッチの指定。５インチ２Ｄのディスクを読む時
		１を指定する。通常は０。
	gap:	gap1 のサイズ。詳細は、その手の資料を探してください。
	reta:	転送レート。専ら ７６５系の石で使われます。towns版
		では、２ＤＤ と ２ＨＤの clock 切替えに 使います。
		今回のドライバから各 bit が若干拡張されました。
		bit7:	使っていない
		bit6:	perpendicular mode の指定。(towns 版は意味無し)
		bit5:	-+ この 3bit でセクタ当たりのバイト数を指定します
		bit4:	 + 000 で 512、 001 で 1024、010 で 2048 の様に
		bit3:	-+ なります。
		bit2:	-+ この 3bit で 転送スピードを決めます。
		bit1:	 + ２ＨＤ(1.2 1.44 共)で 000、２ＤＤで 001
		bit0:	-+ になります。
	spec1:	pc の方ではもう使っていませんが towns では、1.2M と 1.44M
		を区別するのに使います。0xDF で 1.2M、0xCF で 1.44M に
		なります。
	fmt_gap:gap3の長さです。これもその手の資料を探すとのっています。

　使用例：
　・/dev/fd0 に入っている DOS の floppy を mount する。
  　　mount -t msdos /dev/fd0 /mnt

  ・/dev/fd0 に入っているフロッピーを Japanese2HD（1232KB）に物理フォー
    マットする。
      fdformat /dev/fd0J2HD

  ・/dev/fd0 に入っている japanese2HD（1232KB）に msdos-fs を作成し
    mount する。
　  　mformat a:
      mount -t msdos /dev/fd0 /mnt

  ・/dev/fd1 に入っているフロッピーを 2HD（1440KB）に物理フォーマット
    する。
      fdformat /dev/fd1H1440

  ・/dev/fd1 に入っている 2HD（1440KB）に minix-fs を作成し mount する。
　  　mkfs -c /dev/fd1
      mount /dev/fd1 /mnt

  ・/dev/fd0 をファイルにベタコピーする。
　　　dd if=/dev/fd0 of=/tmp/fd0.dat bs=1500k

　カーネル生成：
    Normal floppy disk support に y または m と答えます。


［注意］
　　　アクセス中、mount 中はメディアを取り出さないで下さい。
　　Linux ではファイルをアクセスしただけで（つまり ls しただけで）
　　タイムスタンプを更新するためにディレクトリを書き戻します。
    万が一の事態に備え、大事な floppy は必ずバックアップをとるか、
    プロテクトして mount のオプションに「-r」(read only)を指定して
    mount して下さい。

    1440KB をサポートしてない機種でも read だけはできます。が 書き
    込み時におかしなデータを書き込みますので、必ずライトプロテクト
    して使ってください。

    また、ab 等のプログラムで、ウエイトを減らしていると書き込みが
    うまくできない例が報告されています。floppy を使う際には必ず通
    常のウエイトに戻してください。

1996,5.25.
