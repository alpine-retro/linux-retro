#ifndef _ASM_VAX_MODULE_H
#define _ASM_VAX_MODULE_H
/*
 * This file contains the vax architecture specific module code.
 */

#define module_map(x)		vmalloc(x)
#define module_unmap(x)		vfree(x)
#define module_arch_init(x)	(0)
#define arch_init_modules(x)	do { } while (0)

/* Maybe we need stuff here, but I don't think so. */
struct mod_arch_specific
{
};

/* VAX is a 32bit ELF target */
#define Elf_Shdr Elf32_Shdr
#define Elf_Sym Elf32_Sym
#define Elf_Ehdr Elf32_Ehdr

#endif /* _ASM_VAX_MODULE_H */
