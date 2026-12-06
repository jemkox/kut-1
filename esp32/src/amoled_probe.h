/* amoled_probe.h — the Waveshare AMOLED's register 0xDA, read at start-up */
#ifndef AMOLED_PROBE_H
#define AMOLED_PROBE_H

/* 0x86: SH8601; another value: CO5300; -1: not probed */
int w1_amoled_probe_id(void);

/* bring-up: read n bytes of register reg bit-banged, sampling D0 (line 0)
 * or D1 (line 1); takes the QSPI pins from the SPI driver, which must
 * reapply its pins afterwards. -ENOTSUP without probe-id */
#include <stdint.h>
int w1_amoled_bb_read(uint8_t reg, int line, uint8_t *v, int n);

#endif
