■ パッド

　TOWNS PAD やジョイスティック（アナログ／デジタル）をアクセスするときに
  使います。
  ２ボタン・パッド、マーティーパッド、６ボタン・パッド、
  アナログ・ジョイスティックに対応しています。

  デバイス名：
    /dev/pad00   左側 ２ボタン・パッド
    /dev/pad01   左側 マーティー・パッド
    /dev/pad02   左側 ６ボタン・パッド
    /dev/pad10   右側 ２ボタン・パッド
    /dev/pad11   右側 マーティー・パッド
    /dev/pad12   右側 ６ボタン・パッド
    /dev/ajoy0   左側 アナログジョイスティック
    /dev/ajoy1   右側 アナログジョイスティック
    /dev/pad03   左側 アナログジョイスティック
    /dev/pad13   右側 アナログジョイスティック

    ・/dev/ajoy? はアナログジョイスティック対応アプリケーションで、
    ・/dev/pad?3 はパッド対応アプリケーションで使用します。
    デジタルモードは、/dev/pad?2(６ボタン・パッド用)で使用できますが、
    ボタン C と D が逆になります。

  アプリ：
    ajoy4acm     ACM をアナログ・ジョイスティックで遊ぶためのアダプタ。
    pad4doom     DOOM（X 用） をパッドで遊ぶためのアダプタ。
    padctl       DOOM（コンソール用）をパッドで遊ぶためのツール。

  カーネル生成：
    Support for user misc device modules に m と答え、
    更に
      Fujitsu TOWNS pad port support
      Fujitsu TOWNS pad support
    に m と答えます。

1996,5.25.
