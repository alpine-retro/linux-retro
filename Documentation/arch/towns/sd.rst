■ SCSI HDD, MO ドライブ

  SCSI 接続の HD や MO 等をアクセスするときに使います。
  HD や MO の区画（partition）ごとに /dev/sd?? のようなデバイス名が割り当て
　られます。
　すなわち、各デバイス名が一つの区画（partition）に対応します。

　デバイス名： /dev/sd[a〜g]{[1〜10]}

   （例） /dev/sdb2
                 ^^
    　 　       「b」がドライブを、「2」が区画を表す。
　　　ドライブ：　On Line（接続され、かつ、POWER ON）のドライブ（HD,MO）の
　　　　　　　　　SCSI-IDの若い順に  a b c d e f g
      区画　　：　そのドライブ内のLinux区画の、区画番号が若い順に 
              　　    1 2 3 ・・・・
      　　　　　　　　（DOS区画は飛ばして数える）
　　　　　　　　　続いて、そのドライブ内の DOS区画の、区画番号が若い順に
　　　　　　　　　数える。
　　　　　（例）ドライブ /dev/sdb に Linux区画が３つ、DOS区画が２つある場合
　　　　　　　　　　/dev/sdb1, /dev/sdb2, /dev/sdb3 が Linux区画
　　　　　　　　　　/dev/sdb4, /dev/sdb5 が DOS区画

  区画を作らないでメディア全体を使う場合は /dev/sd[a〜g] です。
   （例） /dev/sdb


　［注意］ デバイス名の変動について
    　上の「ドライブ」の説明からわかるように、Linux での SCSI device の
　　デバイス名は SCSI-ID から一意には決まりません。
　　OnLine の SCSI device の SCSI-ID の若い順に決まります。
    よって、不要な MO や HDD の電源を切って運用している時と、電源を入れて
　　いる時とでは、その device よりも SCSI-ID が大きいデバイスのデバイス名
　　は変わってしまいます。
    （例）　
            SCSI-ID  電源      デバイス名
           -------------------------------
　　          0       ON       /dev/sda1
　　          1       ON       /dev/sdb1
　　          2       ON       /dev/sdc1
　　          3       OFF
　　          4       ON       /dev/sdd1

            SCSI-ID   電源     デバイス名
           --------------------------------
　　          0       ON       /dev/sda1
　　          1       OFF
　　          2       ON       /dev/sdb1
　　          3       OFF
　　          4       ON       /dev/sdc1

　　　　　（注）この例では、単純化するために各ドライブにはそれぞれ１区画
　　　　　　　　しかないものとしています。

  ユーティリティ：
    メディアのイジェクト    eject
      eject コマンドで MO 等のメディアをイジェクト出来ます。
      MO を root file system にしている場合でも、/etc/rc.d/rc.0 の最後に
      eject コマンドを書いておけば OK です。

　使用例：
  ・/dev/sdb1（DOS区画とする）を mount する。
　　　mount -t msdos /dev/sdb1 /mnt

　・/dev/sda1（ext2-fs とする）を mount する。
      mount -t ext2 /dev/sda1 /mnt

　・/dev/sde9 を ext2-fs 用にフォーマットする。
      mke2fs -c /dev/sde9

  ・/dev/sdd（3.5" 640MB MO とする）を ext2-fs 用にフォーマットする。
      mke2fs -b 2048 -c /dev/sdd

　・/dev/sde を EJECT する。
      eject /dev/sde

　［注意］
      MO の場合 mount 中は DOOR LOCK されます。メディア交換は umount して
    から行って下さい。
    HDD や MO の物理フォーマッティング用ソフトはありません。
　　HDD や MO の spin up 中（Ready になる前）にアクセスするとシステムが
　　panic してハングアップする場合があります。MO のメディアを交換した後は、
    ドライブが Ready になるまでアクセスしないで下さい。

  カーネル生成：
    SCSI support に y、
    SCSI disk support に y と答えます。

1996,5.25.
1996,9.25.
1997,1.26.
