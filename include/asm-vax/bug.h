#ifndef _ASMVAX_BUG_H
#define _ASMVAX_BUG_H

#define BUG() do { \
        printk("kernel BUG at %s:%d!\n", __FILE__, __LINE__); \
        __asm__ __volatile__("bugw $0"); \
} while (0)

#define PAGE_BUG(page) do { \
        BUG(); \
} while (0)

#endif /* _ASMVAX_BUG_H */
