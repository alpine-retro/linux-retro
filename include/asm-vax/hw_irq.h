/*
 * atp March 2002 for linux/irq.h
 * 
 * FIXME: This may be a very good fit for our interrupt regime. 
 *        Better than that of linux 2.2
 */
#ifndef _ASMVAX_HW_IRQ_H
#define _ASMVAX_HW_IRQ_H

/* This may not be apropriate for all machines, we'll see ...  */
static inline void hw_resend_irq(struct hw_interrupt_type *h, unsigned int i)
{
}

#endif /* _ASMVAX_HW_IRQ_H */
