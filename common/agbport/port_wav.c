/*
 * port_wav.c — the PC port's sound out: each frame's mixed samples from the
 * m4a mixer (m4a_mix.c calls Port_PcmFrame) handed to the live window if
 * there is one (port_live.c) and appended to the WAV file named
 * by W1_WAV, 8-bit stereo at the mixer's own rate (samples a frame x 59.7275).
 * Only write(2): it runs inside the frame signal. The header's sizes are
 * filled in at exit.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int sFd = -2;                    /* -2: not opened yet, -1: no W1_WAV */
static uint32_t sBytes, sRate;

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void header(void)
{
    uint8_t h[44];
    memcpy(h, "RIFF\0\0\0\0WAVEfmt ", 16);
    put32(h + 4, 36 + sBytes);
    put32(h + 16, 16);
    h[20] = 1; h[21] = 0;                /* PCM */
    h[22] = 2; h[23] = 0;                /* stereo */
    put32(h + 24, sRate);
    put32(h + 28, sRate * 2);
    h[32] = 2; h[33] = 0;                /* bytes a frame */
    h[34] = 8; h[35] = 0;                /* bits */
    memcpy(h + 36, "data", 4);
    put32(h + 40, sBytes);
    if (lseek(sFd, 0, SEEK_SET) == 0 && write(sFd, h, 44) != 44)
        return;
    lseek(sFd, 0, SEEK_END);
}

static void finish(void)
{
    if (sFd >= 0)
        header();
}

void Port_LiveAudio(const int8_t *left, const int8_t *right, int n);

void Port_PcmFrame(const int8_t *left, const int8_t *right, int n)
{
    uint8_t buf[2 * 1024];
    Port_LiveAudio(left, right, n);         /* the live window's sound (port_live.c) */
    if (sFd == -2) {
        const char *path = getenv("W1_WAV");
        sFd = path ? open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644) : -1;
        if (sFd < 0)
            return;
        sRate = (uint32_t)(n * 597275 / 10000);
        header();
        atexit(finish);
    }
    if (sFd < 0 || n <= 0 || n > 1024)
        return;
    for (int i = 0; i < n; i++) {        /* WAV's 8-bit samples are unsigned */
        buf[2 * i] = (uint8_t)(left[i] + 128);
        buf[2 * i + 1] = (uint8_t)(right[i] + 128);
    }
    if (write(sFd, buf, 2 * n) == 2 * n)
        sBytes += 2 * n;
}
