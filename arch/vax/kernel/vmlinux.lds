jiffies = jiffies_64;
SECTIONS
{
  . = 0x80000000 + 0x100000;
  _text = .;
  __kernel_start = .;
  .text : {
 *(.boot.text)
 *(.boot.data)
 *(.text)
 . = ALIGN(0); __sched_text_start = .; *(.sched.text) __sched_text_end = .;;
 *(.fixup)
 *(.gnu.warning)
 } = 0x9090
  .text.lock : { *(.text.lock) }
  _etext = .;
  .rodata : { *(.rodata) }
  .kstrtab : { *(.kstrtab) }
  . = ALIGN(16);
  __start___ex_table = .;
  __ex_table : { *(__ex_table) }
  __stop___ex_table = .;
  __start___ksymtab = .;
  __ksymtab : { *(__ksymtab) }
  __stop___ksymtab = .;
  __start___gpl_ksymtab = .;
  __gpl_ksymtab : { *(__gpl_ksymtab) }
  __stop___gpl_ksymtab = .;
  __start___kallsyms = .;
  __kallsyms : { *(__kallsyms) }
  __stop___kallsyms = .;
  .data : {
 *(.data)
 CONSTRUCTORS
 }
  _edata = .;
  . = ALIGN(THREAD_SIZE); __start_init_stack = .; init_thread_union = .; init_stack = .; KEEP(*(.data..init_task)) KEEP(*(.data..init_thread_info)) . = __start_init_stack + THREAD_SIZE; __end_init_stack = .;
  . = ALIGN(4096);
  __init_begin = .;
  .init.text : {
 _sinittext = .;
 *(.init.text)
 _einittext = .;
  }
  .init.data : { *(.init.data) }
  . = ALIGN(16);
  __setup_start = .;
  .init.setup : { *(.init.setup) }
  __setup_end = .;
  __start___param = .;
  __param : { *(__param) }
  __stop___param = .;
  __initcall_start = .;
  .initcall.init : {
 *(.initcall1.init)
 *(.initcall2.init)
 *(.initcall3.init)
 *(.initcall4.init)
 *(.initcall5.init)
 *(.initcall6.init)
 *(.initcall7.init)
  }
  __initcall_end = .;
  __init_cpumatch_start = .;
  .init.cpumatch : { *(.init.cpumatch) }
  __init_cpumatch_end = .;
  . = ALIGN(4096);
  .init.ramfs : {
 __initramfs_start = .;
 *(.init.ramfs)
 __initramfs_end = .;
  }
  . = ALIGN(8);
  .con_initcall.init : {
 __con_initcall_start = .;
 *(.con_initcall.init)
 __con_initcall_end = .;
  }
  . = ALIGN(4096);
  __init_end = .;
  __bss_start = .;
  .bss : {
 *(.bss)
 }
  _end = .;
  /DISCARD/ : {
        *(.exit.text)
        *(.exit.data)
        *(.exitcall.exit)
        }
  .stab 0 : { *(.stab) }
  .stabstr 0 : { *(.stabstr) }
  .stab.excl 0 : { *(.stab.excl) }
  .stab.exclstr 0 : { *(.stab.exclstr) }
  .stab.index 0 : { *(.stab.index) }
  .stab.indexstr 0 : { *(.stab.indexstr) }
  .comment 0 : { *(.comment) }
}
