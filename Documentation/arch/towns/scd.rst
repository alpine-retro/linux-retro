■ SCSI CD-ROM ドライブ

　SCSI 接続の CD-ROM をアクセスするときに使います。

　デバイス名： /dev/scd[0〜1]
                        ↑
　　　　      　　　ここの数字が「ドライブ」を表します。
　                  On Line（接続され、かつ、POWER ON）の CD-ROM の
  　　　　　　　　　SCSI-IDが若い順に 0 1 です。
  使用例：
　・/dev/scd0 に入っている CD-ROM を mount する。
  　　mount -rt iso9660 /dev/scd0 /mnt

  カーネル生成：
    SCSI support に y、
    SCSI CDROM support に y または m と答えます。

1996,5.25.
1996,9.25.
