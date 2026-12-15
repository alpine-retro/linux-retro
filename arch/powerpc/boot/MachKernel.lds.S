ENTRY(start)
PHDRS {
 kernel PT_LOAD FLAGS(7); /* RWX */
}
OUTPUT_ARCH(powerpc:common)
SECTIONS
{
  .text    :
  {
    *(.text)
    *(.fixup)

    _end_of_code = .;
    PROVIDE (end_of_code = .);
  } : kernel
  _etext = .;
  PROVIDE (etext = .);

  . = ALIGN(4096);
  .data.substitute    :
  {
    *(.rodata*)
    *(.data*)
    PROVIDE (_SDA_BASE_ = .);
    *(.sdata)
    PROVIDE (_SDA2_BASE_ = .);
    *(.sdata2)
    __got2_start = .;
    *(.got2)
    __got2_end = .;
  }
  _edata  =  .;
  PROVIDE (edata = .);

  . = ALIGN(4096);
  .dtbs    :
  {
    . = ALIGN(4096);
    _start_dt_PM  =  .;
    PROVIDE (start_dt_PM = .);
    *(.NuBusPowerMac)
    _end_dt_PM  =  .;
    PROVIDE (end_dt_PM = .);

    . = ALIGN(4096);
    _start_dt_PFM  =  .;
    PROVIDE (start_dt_PFM = .);
    *(.NuBusPerforma)
    _end_dt_PFM  =  .;
    PROVIDE (end_dt_PFM = .);

    . = ALIGN(4096);
    _start_dt_PB  =  .;
    PROVIDE (start_dt_PB = .);
    *(.NuBusPowerBook)
    _end_dt_PB  =  .;
    PROVIDE (end_dt_PB = .);
  }

  . = ALIGN(4096);
  _kernel_img_start = .;
  PROVIDE (kernel_img_start = .);
  .vmlinux.strip.gz    :
  {
    *(.vmlinux.strip.gz)
    _kernel_img_end = .;
    PROVIDE (kernel_img_end = .);
    LONG(0);
    LONG(0);
    LONG(0);
    LONG(0);
    LONG(0);
    LONG(0);
    LONG(0);
    LONG(0);
  }

  . = ALIGN(4096);
  __bss_start = .;
  .bss    :
  {
    *(.sbss)
    *(.bss)
  }
  . = ALIGN(4096);
  _end = . ;
  PROVIDE (end = .);

  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
