
#include <linux/init.h>

#include <asm/mv.h>

void __init boot_putchar(unsigned int c)
{
	mv->pre_vm_putchar(c);
}

void __init boot_crlf(void)
{
	boot_putchar('\n');
	boot_putchar('\r');
}

void __init boot_printspace(void)
{
	boot_putchar(' ');
}

void __init boot_printstr(char *s)
{
	while (*s) {
		boot_putchar(*s);
		s++;
	}
}

void __init boot_printchar(unsigned int c)
{
	if ((c >= 0x20) && (c <= 0x7e)) {
		boot_putchar(c);
	} else {
		boot_putchar('.');
	}
}

void __init boot_printint(unsigned int x)
{
	int i;
	int d;
	for (i = 28; i>= 0; i -= 4) {
		d = (x >> i) & 0x0f;
		if (d > 9) {
			boot_putchar(d - 10 + 'A');
		} else {
			boot_putchar(d + '0');
		}
	}
}

void boot_memzero(unsigned char *addr, unsigned int size)
{
	while (size) {
		*addr = 0;
		addr++;
		size--;
	}
}

