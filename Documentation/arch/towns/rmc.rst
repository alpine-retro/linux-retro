■ ワイヤレスコマンダ

　ワイヤレスコマンダを使用する時に使います。

  デバイス名：
    /dev/rmc0  左側ワイヤレスコマンダ
    /dev/rmc1  右側ワイヤレスコマンダ

  ユーティリティ：
    battery   バッテリ・チェック、ROMバージョン確認
  
  アプリ：
    preset    プリセットコマンド送信
    getlearn  学習データ受信
    setlearn  学習データ送信

  カーネル生成：
    Support for user misc device modules に y と答えます。
    更に、
      Fujitsu TOWNS pad port support
      Fujitsu TOWNS rmc support
    の２つとも m と答えます。

1996,5.25.

