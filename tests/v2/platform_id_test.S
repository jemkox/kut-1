/* platform_id_test.S — the platform ID in custom read-only CSR 0xFC0:
 * read it with csrr (no write), and halt; the RTL and the ISS must agree on
 * every register write (make CPU=v2 platform_id_test).
 */
	.option norvc
	.globl _start
_start:
	csrr	a0, 0xfc0
	li	a1, 0x5EA15EA1
	sub	a2, a0, a1		/* 0 on this platform */
	srli	a3, a0, 16
	andi	a4, a0, 0x7ff
	csrr	a5, 0xfc0
	li	t0, 1
	csrw	0x3ff, t0		/* halt (test harness and ISS) */
1:	j	1b
