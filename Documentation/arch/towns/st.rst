■ SCSI TAPE ドライブ

　SCSI 接続のテープ・ドライブをアクセスするときに使います。

　デバイス名：
　　/dev/st0    rewind する     
    /dev/nst0   rewind しない　

　使用例：
　・テープに /usr/local 以下を tar で書き込む。
  　　cd /usr/local
      tar cvf /dev/st0 .
　・テープから読み出す。
      tar xvf /dev/st0

  カーネル生成：
    SCSI support に y、
    SCSI tape support に y または m と答えます。

1996,5.25.
1996,9.25.
