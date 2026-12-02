■ フレームバッファ

  画面（CRTC、VRAM、カラーパレット、ビデオカード）をアクセスするときに
  使います。 X window、SVGALIB 等で使います。

　デバイス名： /dev/fb
		devfs で使用する時は /dev/towns_oldfb を /dev/fb に
		シンボリックリンクして下さい。

  カーネル生成：
    Fujitsu TOWNS FrameBuffer support に y と答えます。

2001.01.09
