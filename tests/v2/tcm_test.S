/* tcm_test.S — ITCM / DTCM on the v2 core (bare harness map: ITCM at
 * 0x2000_0000, DTCM at 0x2001_0000, 8 KB each). Run on the RTL and on the
 * ISS (--tcm); every register write is compared (make CPU=v2 tcm_test).
 *  1. DTCM fill and sum (fast path, load-use)
 *  2. misaligned and word-crossing stores and loads (slow path, local port)
 *  3. a store then loads of the same word right behind it
 *  4. a function copied into the ITCM (data-side writes), FENCE.I, called
 *     there; it loops over DTCM data
 *  5. data-side ITCM reads (the fetch port is borrowed) and byte writes
 *  6. the unpopulated upper half of each window: access faults
 */
	.option norvc
	.globl _start
_start:
	la	t0, trap
	csrw	mtvec, t0
	li	s0, 0x20010000		/* DTCM */
	li	s1, 0x20000000		/* ITCM */

	/* 1. fill 64 words, sum them back */
	li	t1, 0
	li	t4, 64
1:	slli	t2, t1, 2
	add	t2, s0, t2
	li	t3, 0x01010101
	mul	t3, t3, t1
	xor	t3, t3, t1
	sw	t3, 0(t2)
	addi	t1, t1, 1
	blt	t1, t4, 1b
	li	t1, 0
	li	a0, 0
2:	slli	t2, t1, 2
	add	t2, s0, t2
	lw	t3, 0(t2)
	add	a0, a0, t3
	lhu	t5, 2(t2)
	add	a0, a0, t5
	lb	t5, 1(t2)
	add	a0, a0, t5
	addi	t1, t1, 1
	blt	t1, t4, 2b

	/* 2. misaligned and word-crossing */
	li	t0, 0x11223344
	sw	t0, 0x108(s0)
	sw	t0, 0x10c(s0)
	li	t1, 0xAABBCCDD
	sw	t1, 0x10a(s0)		/* crosses 0x10c */
	sh	t1, 0x107(s0)		/* crosses 0x108 */
	sh	t0, 0x105(s0)		/* inside a word, misaligned */
	lw	a1, 0x109(s0)
	lw	a2, 0x10a(s0)
	lh	a3, 0x10b(s0)
	lhu	a4, 0x10f(s0)		/* crosses 0x110 */
	lb	a5, 0x10d(s0)
	lw	a6, 0x104(s0)
	lw	a7, 0x108(s0)
	lw	s2, 0x10c(s0)

	/* 3. store, then the same word right behind it */
	sw	a1, 0x200(s0)
	lw	s3, 0x200(s0)
	add	s4, s3, s3
	sb	s4, 0x201(s0)
	lw	s5, 0x200(s0)
	lbu	s6, 0x201(s0)
	sh	s5, 0x202(s0)
	lw	s7, 0x200(s0)
	sw	s7, 0x204(s0)
	lw	s8, 0x202(s0)		/* crosses 0x204, right after the store */

	/* 4. copy fn into the ITCM, run it there */
	la	t0, fn
	la	t1, fn_end
	addi	t2, s1, 0x100
3:	lw	t3, 0(t0)
	sw	t3, 0(t2)
	addi	t0, t0, 4
	addi	t2, t2, 4
	bltu	t0, t1, 3b
	fence.i
	addi	t2, s1, 0x100
	li	a0, 12
	jalr	ra, 0(t2)
	mv	s9, a0
	addi	t2, s1, 0x100
	li	a0, 7
	jalr	ra, 0(t2)
	add	s9, s9, a0

	/* 5. data-side ITCM reads and byte writes */
	lw	a1, 0x100(s1)
	lh	a2, 0x102(s1)
	lbu	a3, 0x105(s1)
	lw	a4, 0x103(s1)		/* crosses 0x104 */
	sb	s9, 0x1f1(s1)
	sh	s9, 0x1f6(s1)
	lw	a5, 0x1f0(s1)
	lw	a6, 0x1f4(s1)

	/* 6. unpopulated halves: the handler skips the access, keeps mcause */
	li	s10, 0
	lw	a7, 0x7f0(s0)		/* populated (0x2001_07f0) */
	li	t0, 0x2000
	add	t1, s0, t0
	lw	a7, 0(t1)		/* DTCM hole: load fault */
	add	t1, s1, t0
	sw	a7, 4(t1)		/* ITCM hole: store fault */
	lw	a7, 8(t1)
	li	t0, 1
	csrw	0x3ff, t0		/* halt (test harness and ISS) */
4:	j	4b

trap:
	csrr	t6, mepc
	addi	t6, t6, 4
	csrw	mepc, t6
	csrr	t5, mcause
	add	s10, s10, t5
	mret

	/* position independent: runs in the ITCM; sum of i + DTCM[i] */
fn:
	li	t0, 0
	mv	t1, a0
5:	slli	t2, t1, 2
	add	t2, s0, t2
	lw	t3, 0(t2)
	add	t0, t0, t3
	add	t0, t0, t1
	addi	t1, t1, -1
	bnez	t1, 5b
	mv	a0, t0
	ret
fn_end:
