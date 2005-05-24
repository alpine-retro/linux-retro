
typedef	signed int	SItype	__attribute__ ((mode (SI)));
typedef	unsigned int	USItype	__attribute__ ((mode (SI)));

USItype
__udiv (USItype dividend, USItype divisor)
{
	USItype ret;

	__asm__ (
	"	divl3	%2, %1, %0		\n"
	: "=g" (ret)
	: "g" (dividend),
	  "g" (divisor));

	return ret;
}

