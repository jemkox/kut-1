/*
 * boot_nand.c — the NAND boot ROM (contract §8 step 7, §9): the Zephyr
 * firmware from the SPI NAND into RAM.
 *
 *  1. Wait for RAM_READY. Send HELLO(stage 0) to the ESP32 over UART1 (link
 *     protocol v1, §10: COBS frames, CRC-16, stop-and-wait) every 20 ms
 *     until HELLO_RSP arrives; ACK it. HELLO_RSP carries the boot slot.
 *  2. Only then drive the NAND (CTRL.BUS_EN: the NAND handover, §5.4).
 *  3. In the slot's partition (fw_a / fw_b), skipping factory-bad blocks:
 *     the 64-byte header on the first page, checked (magic, version,
 *     header CRC, type 2, length, load and entry addresses in RAM), then the
 *     payload from the next page on, copied to load_addr with its CRC-32.
 *  4. Jump to entry (M-mode, interrupts disabled).
 * Progress and errors go to UART0: "NAND BOOT slot A gen N, L bytes" ...
 * "NAND BOOT jump", or "NAND BOOT FAIL <reason>" and a halt; the ESP32 then
 * sees no HELLO(stage 2) and counts a failed boot (§9.3).
 * No .data or .bss: everything lives on the stack (the DTCM).
 */
#include <stdint.h>
#include <stddef.h>

#define REG(a)      (*(volatile uint32_t *)(a))
#define UART0       0x10000000u
#define UART1       0x10001000u
#define SYSCTL      0x10005000u
#define NAND        0x10003000u
#define NAND_BUF    0x10008000u
#define RAM_BASE    0x80000000u

/* 16550, registers 4 bytes apart */
#define U_THR 0x00
#define U_RBR 0x00
#define U_DLL 0x00
#define U_DLM 0x04
#define U_FCR 0x08
#define U_LCR 0x0C
#define U_LSR 0x14

/* NAND_CTRL (§5.4) */
#define N_CTRL   0x000
#define N_STATUS 0x004
#define N_CMD    0x008
#define N_ROW    0x00C
#define N_FEAT   0x010
#define N_SPARE  0x100
#define NC_PAGE_READ  1
#define NC_SET_FEAT   6
#define NC_RESET      7

#define PAGE        4096u
#define BLOCK_PAGES 64u
#define PART_BYTES  0x400000u
#define LINK_BAUD   937500u
#define CON_BAUD    115200u

#define T_ACK       0x00
#define T_HELLO     0x01
#define T_HELLO_RSP 0x02

void boot_jump(uint32_t entry);

/* ---- small helpers (no libc) ---- */
static void uart_init(uint32_t u, uint32_t baud)
{
	uint32_t div = (REG(SYSCTL + 0x08) + 8u * baud) / (16u * baud);

	REG(u + U_LCR) = 0x83;                 /* DLAB, 8N1 */
	REG(u + U_DLL) = div & 0xFF;
	REG(u + U_DLM) = div >> 8;
	REG(u + U_LCR) = 0x03;
	REG(u + U_FCR) = 0x07;                 /* FIFOs on and cleared */
}

static void putb(uint32_t u, uint8_t c)
{
	while (!(REG(u + U_LSR) & 0x20))
		;
	REG(u + U_THR) = c;
}

static void puts0(const char *s)
{
	while (*s) {
		putb(UART0, (uint8_t)*s++);
	}
}

static void putu(uint32_t v)
{
	char b[11];
	int i = 10;

	b[i] = 0;
	do {
		b[--i] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	puts0(&b[i]);
}

static void fail(const char *why)
{
	puts0("NAND BOOT FAIL ");
	puts0(why);
	puts0("\n");
	for (;;)
		__asm__ volatile("wfi");
}

/* mtime (CLINT) in microseconds: 1 MHz (contract §6.3) */
static uint32_t now_us(void)
{
	return REG(0x0200BFF8u);
}

static uint32_t crc32_upd(uint32_t c, uint8_t b)
{
	/* CRC-32/IEEE (reflected 0xEDB88320), four bits at a time */
	static const uint32_t t[16] = {
		0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
		0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
		0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
	};

	c ^= b;
	c = (c >> 4) ^ t[c & 15];
	return (c >> 4) ^ t[c & 15];
}

static uint16_t crc16_upd(uint16_t c, uint8_t b)
{
	/* CRC-16/CCITT-FALSE: poly 0x1021 */
	c ^= (uint16_t)b << 8;
	for (int i = 0; i < 8; i++) {
		c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
	}
	return c;
}

/* ---- the ESP32 link (§10) ---- */
static void send_frame(uint8_t type, uint8_t seq, const uint8_t *p, uint16_t len)
{
	uint8_t raw[4 + 16 + 2], enc[sizeof(raw) + 2];
	uint16_t crc = 0xFFFF;
	size_t n = 0, code_at = 0, o = 1;
	uint8_t code = 1;

	raw[n++] = type;
	raw[n++] = seq;
	raw[n++] = (uint8_t)len;
	raw[n++] = (uint8_t)(len >> 8);
	for (uint16_t i = 0; i < len; i++) {
		raw[n++] = p[i];
	}
	for (size_t i = 0; i < n; i++) {
		crc = crc16_upd(crc, raw[i]);
	}
	raw[n++] = (uint8_t)crc;
	raw[n++] = (uint8_t)(crc >> 8);
	/* COBS */
	for (size_t i = 0; i < n; i++) {
		if (raw[i] == 0) {
			enc[code_at] = code;
			code_at = o++;
			code = 1;
		} else {
			enc[o++] = raw[i];
			if (++code == 0xFF) {
				enc[code_at] = code;
				code_at = o++;
				code = 1;
			}
		}
	}
	enc[code_at] = code;
	for (size_t i = 0; i < o; i++) {
		putb(UART1, enc[i]);
	}
	putb(UART1, 0x00);
}

struct rx {
	uint8_t buf[300];
	size_t n;
};

/* collect bytes until a 0x00 delimiter; decode and check a frame into
 * f[0..len); returns the frame length (type, seq, len, payload) or 0 */
static size_t rx_poll(struct rx *r, uint8_t *f)
{
	while (REG(UART1 + U_LSR) & 0x01) {
		uint8_t c = (uint8_t)REG(UART1 + U_RBR);

		if (c != 0) {
			if (r->n < sizeof(r->buf)) {
				r->buf[r->n++] = c;
			}
			continue;
		}
		/* end of frame: COBS decode */
		size_t i = 0, o = 0, n = r->n;
		int bad = 0;

		r->n = 0;
		while (i < n) {
			uint8_t code = r->buf[i++];

			if (code == 0 || i + code - 1 > n) {
				bad = 1;
				break;
			}
			for (uint8_t k = 1; k < code; k++) {
				f[o++] = r->buf[i++];
			}
			if (code != 0xFF && i < n) {
				f[o++] = 0;
			}
		}
		if (bad || o < 6) {
			continue;
		}
		uint16_t len = (uint16_t)(f[2] | (f[3] << 8)), crc = 0xFFFF;

		if (len > 256 || o != 6u + len) {
			continue;
		}
		for (size_t k = 0; k < 4u + len; k++) {
			crc = crc16_upd(crc, f[k]);
		}
		if (crc != (uint16_t)(f[4 + len] | (f[5 + len] << 8))) {
			continue;
		}
		return 4u + len;
	}
	return 0;
}

/* HELLO(stage 0) until HELLO_RSP; returns the boot slot */
static uint8_t link_hello(void)
{
	struct rx r;
	uint8_t f[300], hello[10];
	uint32_t ver = REG(SYSCTL + 0x04), id = 0x454D4F48u;   /* "HOME" */

	r.n = 0;
	hello[0] = 0;                          /* stage 0: boot ROM */
	for (int i = 0; i < 4; i++) {
		hello[1 + i] = (uint8_t)(ver >> (8 * i));
		hello[5 + i] = (uint8_t)(id >> (8 * i));
	}
	hello[9] = 1;                          /* proto_version */
	for (;;) {
		uint32_t t0 = now_us();

		send_frame(T_HELLO, 0, hello, sizeof(hello));
		while (now_us() - t0 < 20000) {   /* 20 ms, then send it again */
			size_t n = rx_poll(&r, f);

			if (n && f[0] == T_HELLO_RSP && f[2] >= 1) {
				uint8_t ack[2] = {f[1], 0};

				send_frame(T_ACK, 0, ack, 2);
				return f[4];
			}
		}
	}
}

/* ---- NAND ---- */
static void nand_cmd(uint32_t cmd)
{
	REG(NAND + N_STATUS) = 0x0E;           /* clear DONE, FAIL, TIMEOUT */
	REG(NAND + N_CMD) = cmd;
	while (REG(NAND + N_STATUS) & 1)
		;
	if (REG(NAND + N_STATUS) & 0x0C) {
		fail("nand command");
	}
}

static void page_read(uint32_t row)
{
	REG(NAND + N_ROW) = row;
	nand_cmd(NC_PAGE_READ);
	if ((REG(NAND + N_STATUS) >> 4 & 3) == 2) {
		fail("nand ecc");
	}
}

/* the next good block at or after blk; bad = factory mark in spare byte 0
 * or 128 of page 0 (one per chip block of the pair, §9.1) */
static uint32_t good_block(uint32_t blk, uint32_t end)
{
	for (; blk < end; blk++) {
		page_read(blk * BLOCK_PAGES);
		if ((REG(NAND + N_SPARE) & 0xFF) == 0xFF &&
		    (REG(NAND + N_SPARE + 128) & 0xFF) == 0xFF) {
			return blk;
		}
		puts0("NAND BOOT bad block ");
		putu(blk);
		puts0("\n");
	}
	fail("no good block");
	return 0;
}

static uint32_t rd32(uint32_t off)
{
	return REG(NAND_BUF + off);
}

void boot_main(void)
{
	uint32_t ram_bytes, part, end, blk, row, hcrc = 0xFFFFFFFF, crc = 0xFFFFFFFF;
	uint32_t len, load, entry, want_crc, gen, done;

	uart_init(UART0, CON_BAUD);
	while (!(REG(SYSCTL + 0x0C) & 2))      /* RAM_READY */
		;
	puts0("NAND BOOT hello\n");
	uart_init(UART1, LINK_BAUD);
	uint8_t slot = link_hello();

	if (slot > 1) {
		fail("slot is not A or B");
	}
	part = slot ? 0x01100000u : 0x00D00000u;           /* fw_b : fw_a */
	end = (part + PART_BYTES) / (PAGE * BLOCK_PAGES);

	/* the NAND handover: drive the pins only now; SCK = sys_clk / 4,
	 * ECC on and buffer read mode (B0h = 18h, the defaults) */
	REG(NAND + N_CTRL) = 1u | (1u << 8);
	nand_cmd(NC_RESET);
	REG(NAND + N_FEAT) = 0xB0 | (0x18 << 8);
	nand_cmd(NC_SET_FEAT);
	REG(NAND + N_CTRL) = 1u | 2u | (1u << 8);

	/* header */
	blk = good_block(part / (PAGE * BLOCK_PAGES), end);
	row = blk * BLOCK_PAGES;               /* page_read(row) is in the buffer */
	for (uint32_t i = 0; i < 0x3C; i++) {
		hcrc = crc32_upd(hcrc, (uint8_t)(rd32(i & ~3u) >> (8 * (i & 3))));
	}
	len = rd32(0x08);
	want_crc = rd32(0x0C);
	gen = rd32(0x10);
	load = rd32(0x1C);
	entry = rd32(0x20);
	ram_bytes = 0x08000000u;               /* the RAM window, §4 */
	if (rd32(0x00) != 0x4D493157u) {
		fail("bad magic");
	}
	if ((rd32(0x04) & 0xFFFF) != 1 || (rd32(0x04) >> 16) != 2) {
		fail("not a version 1 firmware header");
	}
	if (~hcrc != rd32(0x3C)) {
		fail("header crc");
	}
	if (len == 0 || len > PART_BYTES - PAGE || load < RAM_BASE ||
	    load - RAM_BASE > ram_bytes - len || entry < load || entry - load >= len) {
		fail("bad length or address");
	}
	puts0("NAND BOOT slot ");
	putb(UART0, slot ? 'B' : 'A');
	puts0(" gen ");
	putu(gen);
	puts0(", ");
	putu(len);
	puts0(" bytes\n");

	/* payload: from the next page on, through good blocks only */
	for (done = 0; done < len; done += PAGE) {
		row++;
		if (row % BLOCK_PAGES == 0) {
			blk = good_block(row / BLOCK_PAGES, end);   /* reads page 0 */
			row = blk * BLOCK_PAGES;
		} else {
			page_read(row);
		}
		uint32_t n = len - done < PAGE ? len - done : PAGE;
		volatile uint32_t *dst = (volatile uint32_t *)(load + done);

		for (uint32_t i = 0; i < n; i += 4) {
			uint32_t w = rd32(i);

			dst[i / 4] = w;
			for (uint32_t k = 0; k < 4 && i + k < n; k++) {
				crc = crc32_upd(crc, (uint8_t)(w >> (8 * k)));
			}
		}
	}
	if (~crc != want_crc) {
		fail("payload crc");
	}
	puts0("NAND BOOT jump\n");
	boot_jump(entry);
}
