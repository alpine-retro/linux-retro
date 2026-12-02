■ シリアル・ポート

  通信ソフト等で RS-232C ポートをアクセスするときに使います。

　デバイス名： /dev/ttyS0, /dev/ttyS1, /dev/ttyS2
               /dev/cua0,  /dev/cua1,  /dev/cua2

  内蔵232C ポートが 0 になります。
  TURBO232CT のような拡張ポートも使えます。

  使用例：
  ・xc を使う。
　　  xc -l cua0

  カーネル生成：
    Standard/generic serial support に y と答えます。

1996,5.25.
