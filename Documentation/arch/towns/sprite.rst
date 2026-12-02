■ スプライト・パターン RAM

  スプライト・パターン RAM をアクセスするときに使います。
  RAMDISK として使うこともできます。サイズは 128KB です。

  デバイス名： /dev/pat

  使用例：
  ・ext2-fs を作成し、mount する。
　　　mke2fs /dev/pat 128
      mount -t ext2 /dev/pat /mnt

  ・SWAP に使う。
　　　mkswap -c /dev/pat 128
      swapon /dev/pat

1996,5.25.
