/* custom_isa.h — Watch 1 Xw1game v1.0 custom instructions (contract §18).
 *
 * Packed 2 x 16-bit vectors: bits [15:0] are lane 0 (x), bits [31:16] lane 1
 * (y), each a signed 16-bit value. Use w1_pack16() / w1_x16() / w1_y16().
 *
 *   w1_padd16(a, b)          lane-wise a + b (wrapping)
 *   w1_psub16(a, b)          lane-wise a - b (wrapping)
 *   w1_pmul16_shr(a, b, sh)  lane-wise (a * b) >> sh, sh a constant 0..15
 *                            (8: Q8.8, 15: Q15); exact product, arithmetic
 *                            shift, low 16 bits kept
 *   w1_dist_approx(a, b)     about |a - b|: max + min/4 + min/8 of the lane
 *                            distances, -2.8 % .. +6.8 % of the true value
 *
 * Xw1ai (rev 1.13): packed 4 x int8 vectors, byte i in bits [8i+7:8i].
 *
 *   w1_dot4(a, b)            sum of the four signed byte products, as a
 *                            signed 32-bit value (the inner step of int8
 *                            neural-network layers: four multiply-adds)
 *
 * The w1_ref_* functions are the C reference model: they define the results
 * (the ISS and the RTL are checked against them). On a RISC-V build the
 * w1_* names emit the instructions; elsewhere, or with W1_NO_XGAME defined
 * (a CPU without Xw1game), they are the reference model.
 *
 * Encoding: R-type, opcode custom-0 (0x0B); funct3 0 PADD16, 1 PSUB16,
 * 2 PMUL16_SHR (funct7 = sh), 3 DIST_APPROX (funct7 = 0), 4 DOT4 (funct7 = 0).
 */
#ifndef W1_CUSTOM_ISA_H
#define W1_CUSTOM_ISA_H

#include <stdint.h>

/* ---- packing ---- */
static inline uint32_t w1_pack16(int16_t x, int16_t y)
{
	return (uint32_t)(uint16_t)x | ((uint32_t)(uint16_t)y << 16);
}
static inline int16_t w1_x16(uint32_t v) { return (int16_t)(uint16_t)v; }
static inline int16_t w1_y16(uint32_t v) { return (int16_t)(uint16_t)(v >> 16); }

/* ---- C reference model ---- */
static inline uint32_t w1_ref_padd16(uint32_t a, uint32_t b)
{
	return w1_pack16((int16_t)(uint16_t)(w1_x16(a) + w1_x16(b)),
			 (int16_t)(uint16_t)(w1_y16(a) + w1_y16(b)));
}

static inline uint32_t w1_ref_psub16(uint32_t a, uint32_t b)
{
	return w1_pack16((int16_t)(uint16_t)(w1_x16(a) - w1_x16(b)),
			 (int16_t)(uint16_t)(w1_y16(a) - w1_y16(b)));
}

static inline uint16_t w1_ref_mul16_shr_lane(int16_t a, int16_t b, unsigned sh)
{
	int32_t p = (int32_t)a * (int32_t)b;     /* exact: fits in 31 bits + sign */
	/* arithmetic shift written without relying on >> of a negative value */
	uint32_t u = (uint32_t)p >> sh;
	if (p < 0 && sh)
		u |= ~(UINT32_MAX >> sh);
	return (uint16_t)u;
}

static inline uint32_t w1_ref_pmul16_shr(uint32_t a, uint32_t b, unsigned sh)
{
	return (uint32_t)w1_ref_mul16_shr_lane(w1_x16(a), w1_x16(b), sh & 15u) |
	       ((uint32_t)w1_ref_mul16_shr_lane(w1_y16(a), w1_y16(b), sh & 15u) << 16);
}

static inline uint32_t w1_ref_dist_approx(uint32_t a, uint32_t b)
{
	int32_t dx = (int32_t)w1_x16(a) - w1_x16(b);
	int32_t dy = (int32_t)w1_y16(a) - w1_y16(b);
	uint32_t ax = (uint32_t)(dx < 0 ? -dx : dx);
	uint32_t ay = (uint32_t)(dy < 0 ? -dy : dy);
	uint32_t mx = ax > ay ? ax : ay;
	uint32_t mn = ax > ay ? ay : ax;
	return mx + (mn >> 2) + (mn >> 3);
}

static inline int32_t w1_ref_dot4(uint32_t a, uint32_t b)
{
	int32_t s = 0;

	for (int i = 0; i < 32; i += 8)
		s += (int32_t)(int8_t)(uint8_t)(a >> i) * (int32_t)(int8_t)(uint8_t)(b >> i);
	return s;
}

/* pack four int8 values into a word for w1_dot4 */
static inline uint32_t w1_pack8(int8_t b0, int8_t b1, int8_t b2, int8_t b3)
{
	return (uint32_t)(uint8_t)b0 | ((uint32_t)(uint8_t)b1 << 8) |
	       ((uint32_t)(uint8_t)b2 << 16) | ((uint32_t)(uint8_t)b3 << 24);
}

/* ---- instructions ---- */
#if defined(__riscv) && !defined(W1_NO_XGAME)
#define W1_HAVE_XGAME 1

static inline uint32_t w1_padd16(uint32_t a, uint32_t b)
{
	uint32_t r;
	__asm__(".insn r 0x0B, 0, 0, %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
	return r;
}

static inline uint32_t w1_psub16(uint32_t a, uint32_t b)
{
	uint32_t r;
	__asm__(".insn r 0x0B, 1, 0, %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
	return r;
}

/* sh must be a compile-time constant 0..15 (it is part of the encoding) */
#define w1_pmul16_shr(a, b, sh) __extension__({                                \
	_Static_assert((sh) >= 0 && (sh) <= 15, "w1_pmul16_shr: sh is 0..15");  \
	uint32_t w1_r_;                                                         \
	__asm__(".insn r 0x0B, 2, %3, %0, %1, %2"                               \
		: "=r"(w1_r_) : "r"((uint32_t)(a)), "r"((uint32_t)(b)), "n"(sh)); \
	w1_r_; })

static inline uint32_t w1_dist_approx(uint32_t a, uint32_t b)
{
	uint32_t r;
	__asm__(".insn r 0x0B, 3, 0, %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
	return r;
}

static inline int32_t w1_dot4(uint32_t a, uint32_t b)
{
	int32_t r;
	__asm__(".insn r 0x0B, 4, 0, %0, %1, %2" : "=r"(r) : "r"(a), "r"(b));
	return r;
}

#else
#define W1_HAVE_XGAME 0
#define w1_padd16(a, b)          w1_ref_padd16((a), (b))
#define w1_psub16(a, b)          w1_ref_psub16((a), (b))
#define w1_pmul16_shr(a, b, sh)  w1_ref_pmul16_shr((a), (b), (sh))
#define w1_dist_approx(a, b)     w1_ref_dist_approx((a), (b))
#define w1_dot4(a, b)            w1_ref_dot4((a), (b))
#endif

#endif /* W1_CUSTOM_ISA_H */
