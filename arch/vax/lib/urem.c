
typedef signed int		SItype  __attribute__ ((mode (SI)));
typedef unsigned int		USItype __attribute__ ((mode (SI)));
typedef signed long long	DItype	__attribute__ ((mode (DI)));
typedef unsigned long long	UDItype	__attribute__ ((mode (DI)));

/*
 * This could probably be done better, but without clobbering r[2-4], gcc
 * re-used the MSB longword of the dividend, most probably because I
 * haven't told him correctly that this is a DItype...
 *
 * Also, keep an eye on where 'ret' gets allocated to. We want to keep
 * r0 unsused up to this point so gcc will schedult r0 for output which
 * will save another MOVL.
 */
USItype
__urem (USItype dividend, USItype divisor)
{
	USItype ret;
	USItype quotient;

	__asm__ (
	"	movl	%3, %%r2		\n"	/* r[23] = dividend	*/
	"	clrl	%%r3			\n"	/*			*/
	"	movl	%2, %%r4		\n"	/* r4 = divisor		*/
	"	ediv	%%r4, %%r2, %1, %0	\n"	/* %0 = dividend % divisor */
	: "=g" (ret),
	  "=g" (quotient)
	: "g" (divisor),
	  "g" (dividend)
	: "r2", "r3", "r4");

	return ret;
}

