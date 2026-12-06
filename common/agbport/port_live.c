/*
 * port_live.c — the game's side of the live window: frames, keys and sound
 * through the file the viewer (viewer/pokeview.c) maps (port_live.h).
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), from a
 * spec; <sys/mman.h> and mmap's protection argument fixed in review.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "port_live.h"

static struct PortLive *pl = NULL;
static int pl_fd = -1;

static void pl_write_stderr(const char *msg)
{
    size_t n = 0;
    while (msg[n])
        ++n;
    (void)write(2, msg, n);
}

int Port_LiveOpen(const char *path)
{
    if (pl)
        return 0;

    if (!path) {
        pl_write_stderr("port_live: no path given\n");
        return -1;
    }

    int fd = open(path, O_RDWR);
    if (fd < 0) {
        pl_write_stderr("port_live: open failed: ");
        pl_write_stderr(strerror(errno));
        pl_write_stderr("\n");
        return -1;
    }

    struct stat st;
    if (fstat(fd, &st) == 0 && (uint64_t)st.st_size < (uint64_t)sizeof(struct PortLive)) {
        if (ftruncate(fd, (off_t)sizeof(struct PortLive)) < 0) {
            pl_write_stderr("port_live: ftruncate failed: ");
            pl_write_stderr(strerror(errno));
            pl_write_stderr("\n");
            close(fd);
            return -1;
        }
    }

    void *m = mmap(NULL, (size_t)sizeof(struct PortLive), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) {
        pl_write_stderr("port_live: mmap failed: ");
        pl_write_stderr(strerror(errno));
        pl_write_stderr("\n");
        close(fd);
        return -1;
    }

    pl_fd = fd;
    pl = (struct PortLive *)m;
    pl->magic = PORT_LIVE_MAGIC;
    return 0;
}

int Port_LiveActive(void)
{
    return pl ? 1 : 0;
}

void Port_LiveFrame(const uint16_t *pix)
{
    if (!pl)
        return;

    memcpy(&pl->pix[0][0], pix, sizeof(pl->pix));
    __sync_synchronize();
    ++pl->frame;

    if (pl->quit)
        _exit(0);
}

uint16_t Port_LiveKeys(void)
{
    if (!pl)
        return 0;
    return (uint16_t)(pl->keys & 0x3FFu);
}

void Port_LiveAudio(const int8_t *left, const int8_t *right, int n)
{
    if (!pl || n <= 0)
        return;

    if (pl->audioRate == 0) {
        uint32_t rate = (uint32_t)n * 597275u / 10000u;
        *(volatile uint32_t *)&pl->audioRate = rate;
    }

    uint32_t w = pl->audioWrite;
    for (int i = 0; i < n; ++i) {
        uint32_t idx = (w + (uint32_t)i) & (PORT_LIVE_AUDIO - 1u);
        pl->audio[idx][0] = left[i];
        pl->audio[idx][1] = right[i];
    }

    __sync_synchronize();
    pl->audioWrite = w + (uint32_t)n;
}
