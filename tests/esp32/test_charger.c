/*
 * test_charger.c — the BQ25180 driver (esp32/w1esp/w1_charger.c) against a
 * register model of the chip: the reset values (SLUSE99C 8.5.1), the
 * device ID, read-to-clear flags, the I2C watchdog (on by default: 160 s
 * after the last transfer every setting goes back), a chip reset seen by
 * the poll, and a register that does not take its value. Part of
 * `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_charger.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct {
	uint8_t r[16];
	bool present, stuck;      /* stuck: ICHG_CTRL ignores writes */
	uint8_t id;
	uint32_t now, last;       /* s */
	int writes, first_reg;
} M;

static void defaults(void)
{
	static const uint8_t def[13] = {0x00, 0x00, 0x00, 0x46, 0x05, 0x2C, 0x56, 0x84,
					0x4D, 0x11, 0x40, 0x00, 0xC0};

	memset(M.r, 0, sizeof(M.r));
	memcpy(M.r, def, sizeof(def));
	M.r[0x0C] = (uint8_t)(0xC0 | M.id);
}

/* the watchdog (IC_CTRL[1:0] = 00): 160 s after the last transfer, the
 * charger parameters go back to their defaults */
static void tick(uint32_t s)
{
	M.now += s;
	if ((M.r[0x07] & 3) == 0 && M.now - M.last >= 160) {
		uint8_t st0 = M.r[0], st1 = M.r[1], f0 = M.r[2];

		defaults();
		M.r[0] = st0; M.r[1] = st1; M.r[2] = f0;
	}
}

static int m_write(void *c, uint8_t reg, uint8_t v)
{
	(void)c;
	if (!M.present || reg > 0x0C) {
		return -EIO;
	}
	M.last = M.now;
	if (M.writes++ == 0) {
		M.first_reg = reg;
	}
	if (reg <= 0x02 || (reg == 0x04 && M.stuck)) {
		return 0;                    /* status: read only */
	}
	if (reg == 0x0C) {
		v = (uint8_t)((v & 0xF0) | M.id);
	}
	M.r[reg] = v;
	return 0;
}

static int m_read(void *c, uint8_t reg, uint8_t *v)
{
	(void)c;
	if (!M.present || reg > 0x0C) {
		return -EIO;
	}
	M.last = M.now;
	*v = M.r[reg];
	if (reg == 0x02) {
		M.r[2] = 0;                  /* FLAG0: read clears */
	} else if (reg == 0x01) {
		M.r[1] &= (uint8_t)~0x07;    /* STAT1's flags */
	}
	return 0;
}

static const struct w1_charger_ops ops = {NULL, m_write, m_read};

static void fresh(void)
{
	memset(&M, 0, sizeof(M));
	M.present = true;
	M.first_reg = -1;
	defaults();
}

int main(void)
{
	struct w1_charger c;
	struct w1_charger_status s;

	/* no chip */
	fresh();
	M.present = false;
	CHECK(w1_charger_init(&c, &ops) == -EIO);
	CHECK(!c.ready);

	/* another chip answering at 6Ah (device ID 1) */
	fresh();
	M.id = 1;
	defaults();
	CHECK(w1_charger_init(&c, &ops) == -ENODEV);
	CHECK(M.writes == 0);

	/* the watch's settings, the watchdog off first */
	fresh();
	CHECK(w1_charger_init(&c, &ops) == 0);
	CHECK(c.ready);
	CHECK(M.first_reg == 0x07);
	CHECK((M.r[0x07] & 0x80) == 0x80);       /* TS function on: the cell's NTC */
	CHECK(M.r[0x03] == 0x46);                /* 4.20 V, the A10 Li-Po */
	CHECK((M.r[0x07] & 3) == 3);             /* watchdog off */
	CHECK(M.r[0x04] == 0x25);                /* 100 mA, charging enabled */
	CHECK(40 + ((M.r[0x04] & 0x7F) - 31) * 10 == 100);
	CHECK(350 + (M.r[0x03] & 0x7F) == 420);  /* 4.20 V, in 10 mV */
	CHECK(((M.r[0x05] >> 4) & 3) == 2);      /* termination 10 % */
	CHECK(((M.r[0x05] >> 2) & 3) == 1);      /* VINDPM 4.5 V */
	CHECK((M.r[0x06] & 0x04) == 0);          /* charge state interrupt on */
	CHECK(((M.r[0x06] >> 6) & 3) == 1);      /* discharge limit 1 A */
	CHECK(((M.r[0x09] >> 3) & 3) == 0);      /* no long-press action */
	CHECK((M.r[0x09] & 0x61) == 0);          /* no ship mode, no pushbutton */

	/* settings survive more than 160 s without I2C */
	tick(600);
	CHECK(M.r[0x04] == 0x25);

	/* charging in constant current, VINDPM, TS_FAULT, and the safety timer */
	M.r[0x00] = 0x21;                        /* CHG_STAT 01, VIN_PGOOD */
	M.r[0x02] = 0x90;                        /* TS_FAULT | VINDPM_ACTIVE_FLAG */
	M.r[0x01] = 0x04;                        /* SAFETY_TMR_FAULT_FLAG */
	CHECK(w1_charger_poll(&c, &s) == 0);
	CHECK(s.vin_good && s.state == W1_CHG_CC);
	CHECK(s.faults == (W1_CHG_F_TS | W1_CHG_F_VINDPM | W1_CHG_F_TIMER));
	CHECK(!s.restored);
	CHECK(w1_charger_poll(&c, &s) == 0);     /* the flags were cleared by reading */
	CHECK(s.faults == 0);

	/* done, then unplugged */
	M.r[0x00] = 0x61;
	CHECK(w1_charger_poll(&c, &s) == 0 && s.state == W1_CHG_DONE && s.vin_good);
	M.r[0x00] = 0x00;
	CHECK(w1_charger_poll(&c, &s) == 0 && s.state == W1_CHG_OFF && !s.vin_good);

	/* the chip reset (the cell reconnected): the poll puts the settings back */
	defaults();
	CHECK(w1_charger_poll(&c, &s) == 0);
	CHECK(s.restored);
	CHECK(M.r[0x04] == 0x25 && (M.r[0x07] & 3) == 3);
	CHECK(w1_charger_poll(&c, &s) == 0 && !s.restored);

	/* the I2C goes away */
	M.present = false;
	CHECK(w1_charger_poll(&c, &s) == -EIO);
	M.present = true;

	/* a setting that does not take */
	fresh();
	M.stuck = true;
	CHECK(w1_charger_init(&c, &ops) == -EINVAL);
	CHECK(!c.ready);

	if (fails == 0) {
		printf("charger: %d checks; TEST PASSED\n", checks);
		return 0;
	}
	printf("charger: %d of %d checks failed; TEST FAILED\n", fails, checks);
	return 1;
}
