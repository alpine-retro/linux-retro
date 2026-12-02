■ Ether カード

  イーサネットを使って通信するときに使います。

  インターフェース名： eth0

  対応カード
  ・FM50L186(10BASE5/2) + FMT-192(LTカード接続アダプタ)
  ・FM50L187(10BASE5/T) + FMT-192(LTカード接続アダプタ)
  ・REX-3586(10BASE-T)
  ・FM50L189
  
  設定方法
  ・カードの割り込みレベルを設定する。
    イーサカードの割り込みは INT 4/5/10/11 から選べますが、
      INT  4: MIDI CARD
      INT  5: 内蔵 16bit PCM（ドライバを書き換えれば変更可能）
      INT 10: 拡張I/O BOX （現在は使ってない）
      INT 11: VSYNC
    なので、INT 10 に設定するのがいいでしょう。
    INT 4, 5 を使ってないマシンなら、そっちでも構いません。
  ・/etc/rc.d/rc.0 に 
      /sbin/ifconfig eth0 down
    という行が必要。
    （普通にインストールすれば、予め書かれているはずです）


  カーネル生成：
  ・FM50L186,187 の場合
      Fujitsu FM50L186/7 support  に y と答えます。
  ・REX-3586 の場合
      RATOC REX-3586, Fujitsu FM50L188/9 support に y または m と答えます。
  ・FM50L189 の場合
      RATOC REX-3586, Fujitsu FM50L188/9 support に y と答えます。

1996,6.23.
1996,9.23.
