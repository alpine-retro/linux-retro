■ 内蔵 CD-ROM ドライブ

　TOWNS 内蔵 CD-ROM のアクセス及び CD-DA 再生に使います。

  デバイス名： /dev/cdrom

  アプリケーション：
    CD プレーヤ  cdp
    CD プレーヤ  xcdplay
    CD プレーヤ  mwxcd
    CD プレーヤ  xtownscd

  使用例：
  ・CD-ROM を mount する。
      mount -t iso9660 /dev/cdrom /mnt

  ・CD の第３トラックを再生する。
　　　cdp 3

　・CD の TOC(Table Of Contents)を表示する。
　　　cdp -t

  ・トレイを引き出す
      cdp -o

  カーネル生成：
    Fujitsu TOWNS CDROM driver support に y または m と答えます。

  ［注意］
   ・mount 中は CD を取り替えないで下さい。
     ドア・ロックが出来る機種ではマウント中はロックされます。
   ・TOWNS の初代モデルで CD-ROM 制御部の交換サービスを受けていないマ
     シンで使う場合は以下の設定が必要です。
      a) モジュール化した場合
         組み込み時に polling=1 を指定します
         （例）insmod towns_cd.o polling=1
      b) 組み込んだ場合
         dosboot5 で起動する時に townscd=polling を指定します。
        （例） dosboot5 -i zimage townscd=polling root=/dev/sda1

  ［補足説明］
   ・CD-DA を聴くだけなら mount する必要はありません。
   ・CD-ROM driver では初期化時に CD-ROM をリセットしていますが、これ
     をやめる事が出来ます。
      a) モジュール化した場合
         組み込み時に reset=0 を指定します
      b) 組み込んだ場合
         dosboot5 で起動する時に townscd=noreset を指定します。

1996,5.25.
1996,7,18.
