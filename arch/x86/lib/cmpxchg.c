/* SPDX-License-Identifier: GPL-2.0 */
/*
 * cmpxchg*() fallbacks for CPUs not supporting these instructions
 * (80386 and compatibles).
 */

#include <linux/kernel.h>
#include <linux/smp.h>
#include <linux/module.h>
#include <linux/irqflags.h>
#include <linux/atomic.h>

#include <asm/cmpxchg.h>

#ifndef CONFIG_X86_CMPXCHG
unsigned long cmpxchg_386_u8(volatile void *ptr, u8 old, u8 new)
{
	u8 prev;
	unsigned long flags;

	/* Poor man's cmpxchg for 386. Unsuitable for SMP */
	local_irq_save(flags);
	prev = *(u8 *)ptr;
	if (prev == old)
		*(u8 *)ptr = new;
	local_irq_restore(flags);
	return prev;
}
EXPORT_SYMBOL(cmpxchg_386_u8);

unsigned long cmpxchg_386_u16(volatile void *ptr, u16 old, u16 new)
{
	u16 prev;
	unsigned long flags;

	/* Poor man's cmpxchg for 386. Unsuitable for SMP */
	local_irq_save(flags);
	prev = *(u16 *)ptr;
	if (prev == old)
		*(u16 *)ptr = new;
	local_irq_restore(flags);
	return prev;
}
EXPORT_SYMBOL(cmpxchg_386_u16);

unsigned long cmpxchg_386_u32(volatile void *ptr, u32 old, u32 new)
{
	u32 prev;
	unsigned long flags;

	/* Poor man's cmpxchg for 386. Unsuitable for SMP */
	local_irq_save(flags);
	prev = *(u32 *)ptr;
	if (prev == old)
		*(u32 *)ptr = new;
	local_irq_restore(flags);
	return prev;
}
EXPORT_SYMBOL(cmpxchg_386_u32);

/*
 * Per-CPU cmpxchg for a kernel that supports the 80386: use the native
 * instruction on 486+ and the IRQ-safe software fallback on a real 386.
 */
unsigned long percpu_cmpxchg_386(volatile void *ptr, int size,
				 unsigned long old, unsigned long new)
{
	if (likely(boot_cpu_data.x86 > 3)) {
		switch (size) {
		case 1:
			return __cmpxchg_local((u8 *)ptr, old, new, 1);
		case 2:
			return __cmpxchg_local((u16 *)ptr, old, new, 2);
		case 4:
			return __cmpxchg_local((u32 *)ptr, old, new, 4);
		}
	}
	return cmpxchg_386(ptr, old, new, size);
}
EXPORT_SYMBOL(percpu_cmpxchg_386);

/*
 * Per-CPU xadd for a kernel that supports the 80386: XADD exists on
 * 486+, a real 386 needs the IRQ-safe read/add/write sequence instead.
 * Returns the new value, like the native instruction.
 */
unsigned long percpu_add_return_386(volatile void *ptr, int size,
				    unsigned long val)
{
	unsigned long flags, old, new;

	if (likely(boot_cpu_data.x86 > 3)) {
		switch (size) {
		case 1:
			old = __xadd((u8 *)ptr, val, "");
			new = (u8)(old + val);
			break;
		case 2:
			old = __xadd((u16 *)ptr, val, "");
			new = (u16)(old + val);
			break;
		case 4:
			old = __xadd((u32 *)ptr, val, "");
			new = (u32)(old + val);
			break;
		default:
			return val;
		}
		return new;
	}

	local_irq_save(flags);
	switch (size) {
	case 1:
		*(u8 *)ptr += (u8)val;
		new = *(u8 *)ptr;
		break;
	case 2:
		*(u16 *)ptr += (u16)val;
		new = *(u16 *)ptr;
		break;
	case 4:
		*(u32 *)ptr += (u32)val;
		new = *(u32 *)ptr;
		break;
	default:
		new = val;
	}
	local_irq_restore(flags);
	return new;
}
EXPORT_SYMBOL(percpu_add_return_386);
#endif

#ifdef CONFIG_M386
/*
 * XADD arrived with the 486.  A CONFIG_M386 kernel still runs on a real
 * 80386, so arch_atomic_add_return() and arch_atomic_fetch_add() check
 * x86_cpu_level (set in identify_boot_cpu()) and call the irq-disabled
 * fallbacks below.  They live here rather than in asm/atomic.h because
 * that header is pulled in through the irqflags include cycle, where the
 * raw irq helpers are not available yet.
 */
int arch_atomic_add_return_386(int i, atomic_t *v)
{
	unsigned long flags;
	int old;

	local_irq_save(flags);
	old = arch_atomic_read(v);
	arch_atomic_set(v, old + i);
	local_irq_restore(flags);
	return old + i;
}
EXPORT_SYMBOL(arch_atomic_add_return_386);

int arch_atomic_fetch_add_386(int i, atomic_t *v)
{
	unsigned long flags;
	int old;

	local_irq_save(flags);
	old = arch_atomic_read(v);
	arch_atomic_set(v, old + i);
	local_irq_restore(flags);
	return old;
}
EXPORT_SYMBOL(arch_atomic_fetch_add_386);
#endif
