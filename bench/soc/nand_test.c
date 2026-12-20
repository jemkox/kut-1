/* nand_test.c — the SPI NAND through NAND_CTRL on the SoC (contract §5.4):
 * reset, ID, unprotect, ECC and buffer mode, a factory bad-block scan of the first 16
 * blocks, then erase, program and read back one page on one line and on
 * four, through the page buffer (NAND_BUF) and the spare window. Prints the
 * timings, then "NAND PASS", or "NAND FAIL <what>". */
#include <stdint.h>
#include "soc_bench.h"

#define NC        0x10003000u
#define NBUF      0x10008000u
#define REG(o)    (*(volatile uint32_t *)(NC + (o)))
#define BUFW(i)   (*(volatile uint32_t *)(NBUF + 4 * (i)))
#define SPAREW(i) (*(volatile uint32_t *)(NC + 0x100 + 4 * (i)))

enum { CTRL = 0x00, STATUS = 0x04, CMD = 0x08, ROW = 0x0C, FEAT = 0x10, ID = 0x14 };
enum { OP_READ = 1, OP_PROGRAM = 2, OP_ERASE = 3, OP_ID = 4, OP_GETF = 5, OP_SETF = 6,
       OP_RESET = 7 };
#define ST_FAIL 0x04u

static int fails;

static void hex(uint32_t v, int digits)
{
	for (int i = 4 * (digits - 1); i >= 0; i -= 4)
		soc_putc("0123456789ABCDEF"[(v >> i) & 15]);
}

static void fail(const char *what)
{
	if (fails++ == 0) {
		soc_puts("NAND FAIL ");
		soc_puts(what);
		soc_putc('\n');
	}
}

/* run a command and wait for DONE; returns STATUS */
static uint32_t op(uint32_t c)
{
	uint32_t st;

	REG(CMD) = c;
	do
		st = REG(STATUS);
	while ((st & 1) || !(st & 2));
	REG(STATUS) = 0x0E;
	return st;
}

static uint32_t feature(uint32_t a, int set, uint32_t v)
{
	REG(FEAT) = a | (v << 8);
	op(set ? OP_SETF : OP_GETF);
	return (REG(FEAT) >> 16) & 0xFF;
}

static uint32_t pat(uint32_t row, uint32_t w)
{
	uint32_t x = row * 0x9E3779B1u ^ w * 0x85EBCA77u;

	return x ^ (x >> 15);
}

static void fill(uint32_t row)
{
	for (uint32_t w = 0; w < 1024; w++)
		BUFW(w) = pat(row, w);
	for (uint32_t w = 0; w < 64; w++)
		SPAREW(w) = pat(row, 1024 + w);
}

static uint32_t check(uint32_t row)
{
	uint32_t bad = 0;

	for (uint32_t w = 0; w < 1024; w++)
		bad += BUFW(w) != pat(row, w);
	for (uint32_t w = 0; w < 64; w++)
		bad += SPAREW(w) != pat(row, 1024 + w);
	return bad;
}

int main(void)
{
	uint32_t st, id, nbad = 0, row = 3 * 64 + 5;
	uint32_t t0 = soc_cycles(), t_prog, t_rd1, t_rd4;

	soc_puts("NAND test\n");
	REG(CTRL) = 1;                          /* BUS_EN, SCK = sys / 2, one line */
	if (op(OP_RESET) & ST_FAIL)
		fail("reset");
	op(OP_ID);
	id = REG(ID) & 0xFFFF;
	soc_puts("ID ");
	hex(id, 4);
	soc_putc('\n');
	if (id != 0xAAEF)                       /* Winbond W25N04KV */
		fail("ID");
	feature(0xA0, 1, 0x00);                 /* unprotect the whole array */
	feature(0xB0, 1, 0x18);                 /* ECC on, buffer read (the defaults) */
	if (feature(0xA0, 0, 0) != 0x00 || feature(0xB0, 0, 0) != 0x18)
		fail("features");

	/* factory bad-block marks: spare byte 0 of page 0 in either of the
	 * block's two chip blocks (spare bytes 0 and 128) */
	for (uint32_t b = 0; b < 16; b++) {
		REG(ROW) = b * 64;
		op(OP_READ);
		if ((SPAREW(0) & 0xFF) != 0xFF || (SPAREW(32) & 0xFF) != 0xFF) {
			nbad++;
			soc_puts("bad block ");
			hex(b, 3);
			soc_putc('\n');
		}
	}

	/* erase, program on one line, read back on four */
	REG(ROW) = row;
	if (op(OP_ERASE) & ST_FAIL)
		fail("erase");
	fill(row);
	t_prog = soc_cycles();
	if (op(OP_PROGRAM) & ST_FAIL)
		fail("program");
	t_prog = soc_cycles() - t_prog;
	for (uint32_t w = 0; w < 1024; w++)
		BUFW(w) = 0;
	REG(CTRL) = 3;                          /* four lines */
	t_rd4 = soc_cycles();
	st = op(OP_READ);
	t_rd4 = soc_cycles() - t_rd4;
	if (check(row))
		fail("read x4");
	if (((st >> 4) & 3) == 2)
		fail("ECC uncorrectable");
	/* read back on one line */
	REG(CTRL) = 1;
	t_rd1 = soc_cycles();
	op(OP_READ);
	t_rd1 = soc_cycles() - t_rd1;
	if (check(row))
		fail("read x1");
	/* the next page is still erased */
	REG(ROW) = row + 1;
	op(OP_READ);
	if (BUFW(0) != 0xFFFFFFFFu || SPAREW(63) != 0xFFFFFFFFu)
		fail("erased page");

	if (!fails) {
		soc_puts("NAND: ");
		soc_putu(nbad);
		soc_puts(" bad blocks in 16; page read ");
		soc_putu(t_rd4);
		soc_puts(" cycles on four lines, ");
		soc_putu(t_rd1);
		soc_puts(" on one; program ");
		soc_putu(t_prog);
		soc_puts("; total ");
		soc_putu(soc_cycles() - t0);
		soc_puts("\nNAND PASS\n");
	}
	for (;;)
		;
}
