/*
 * port_hw.c — the GBA's hardware for the PC port: its memory at the GBA's
 * addresses, a SIGALRM that interrupts the game once a line the way the GBA's
 * interrupts do (228 lines drawn by AGB2D's model, the VBlank / HBlank /
 * VCount handlers and timed DMAs at their lines), the BIOS's VBlankIntrWait,
 * scripted buttons, and frames written as PNG.
 * Written by the local Qwen 3.6 35B-A3B from a spec (the third, smaller cut of
 * the job; declarations, the IF acknowledge and a stray re-entry guard fixed in
 * review); one line per signal and the start-up RAM reset by the big brother,
 * Strata (Qwen3.8-Flash-Next coder).
 * SPDX-License-Identifier: Apache-2.0
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <sys/time.h>
#include <sys/mman.h>
#include <unistd.h>
#include <errno.h>
#include <time.h>
#include <sys/prctl.h>

#include "agb2d.h"

/* Memory Map Constants */
#define EWRAM_ADDR  0x02000000
#define EWRAM_SIZE  0x40000
#define IWRAM_ADDR  0x03000000
#define IWRAM_SIZE  0x8000
#define IO_ADDR     0x04000000
#define IO_SIZE     0x1000
#define PALETTE_ADDR 0x05000000
#define PALETTE_SIZE 0x1000
#define VRAM_ADDR   0x06000000
#define VRAM_SIZE 0x18000
#define OAM_ADDR    0x07000000
#define OAM_SIZE    0x1000
#define ROM_GPIO_ADDR 0x08000000
#define ROM_GPIO_SIZE 0x1000
#define FLASH_ADDR  0x0E000000
#define FLASH_SIZE  0x20000

/* Register Offsets */
#define REG_DISPCNT 0x000
#define REG_DISPSTAT 0x004
#define REG_VCOUNT  0x006
#define REG_KEYINPUT 0x130
#define REG_IE      0x200
#define REG_IF      0x202
#define REG_IME     0x208
#define REG_INTR_CHECK 0x03007FF8

/* Interrupt Bits */
#define INTR_VBLANK 0x0001
#define INTR_HBLANK 0x0002
#define INTR_VCOUNT 0x0004
#define INTR_SERIAL 0x0080
#define INTR_TIMER3 0x0040
#define INTR_TIMER0 0x0008
#define INTR_TIMER1 0x0010
#define INTR_TIMER2 0x0020
#define INTR_DMA0   0x0100
#define INTR_DMA1   0x0200
#define INTR_DMA2   0x0400
#define INTR_DMA3   0x0800
#define INTR_KEYPAD 0x1000
#define INTR_GAMEPAK 0x2000

/* Helper Macros */
#define IO16(off) (*(volatile uint16_t *)(0x04000000 + (off)))

/* Forward Declarations */
extern void AgbMain(void);
extern void (*gIntrTable[14])(void);
void Port_DmaTimed(int timing);
void Port_TimersLine(void);
#include "port_live.h"
int Port_LiveOpen(const char *path);
int Port_LiveActive(void);
void Port_LiveFrame(const uint16_t *pix);
uint16_t Port_LiveKeys(void);
void Port_InstallFaultHandler(void);
void RegisterRamReset(uint32_t flags);
#include "png.h"

/* Global State */
static struct agb2d gModel;
static uint16_t gFrame[160][240];
static volatile uint16_t sPending = 0;
static volatile uint16_t sLastRef[0x58 / 2];
static volatile int sFrame = 0;
static volatile int sQuiet = 0;
static volatile int sFramesLimit = 0;
static volatile int sDumpEvery = 1;
static volatile int sDumpAtCount = 0;
static volatile int sDumpAt[256];
static volatile int sInputCount = 0;
static volatile int sInputIndex = 0;
static int sPeriodUs = 16743;
static const char *sDumpDir;
static void end_of_frame(void);

struct InputEntry {
    int frame;
    uint16_t held;
};
static struct InputEntry *sInputEntries = NULL;

/* Interrupt Bit Table (Priority Order) */
static const uint16_t sIntrBit[14] = {
    INTR_VCOUNT,   /* 0 */
    INTR_SERIAL,   /* 1 */
    INTR_TIMER3,   /* 2 */
    INTR_HBLANK,   /* 3 */
    INTR_VBLANK,   /* 4 */
    INTR_TIMER0,   /* 5 */
    INTR_TIMER1,   /* 6 */
    INTR_TIMER2,   /* 7 */
    INTR_DMA0,     /* 8 */
    INTR_DMA1,     /* 9 */
    INTR_DMA2,     /* 10 */
    INTR_DMA3,     /* 11 */
    INTR_KEYPAD,   /* 12 */
    INTR_GAMEPAK   /* 13 */
};

/* Zero-filled array for IntrMain symbol */
const uint32_t IntrMain[0x200] = {0};

/* Signal Handler State */
static struct sigaction sNewSigaction;

/* Input Parsing */
static void parse_input_file(const char *filename) {
    FILE *f = fopen(filename, "r");
    if (!f) return;

    int capacity = 16;
    sInputEntries = malloc(capacity * sizeof(struct InputEntry));
    sInputCount = 0;

    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        /* Skip whitespace */
        while (*p == ' ' || *p == '\t') p++;
        /* Skip comments */
        if (*p == '#') continue;
        /* Skip blank lines */
        if (*p == '\n' || *p == '\0') continue;

        int frame;
        char keys[64];
        if (sscanf(p, "%d %63s", &frame, keys) != 2) continue;

        if (sInputCount >= capacity) {
            capacity *= 2;
            sInputEntries = realloc(sInputEntries, capacity * sizeof(struct InputEntry));
        }

        sInputEntries[sInputCount].frame = frame;
        sInputEntries[sInputCount].held = 0;

        char *token = strtok(keys, "+");
        while (token) {
            if (strcmp(token, "A") == 0) sInputEntries[sInputCount].held |= (1 << 0);
            else if (strcmp(token, "B") == 0) sInputEntries[sInputCount].held |= (1 << 1);
            else if (strcmp(token, "SELECT") == 0) sInputEntries[sInputCount].held |= (1 << 2);
            else if (strcmp(token, "START") == 0) sInputEntries[sInputCount].held |= (1 << 3);
            else if (strcmp(token, "RIGHT") == 0) sInputEntries[sInputCount].held |= (1 << 4);
            else if (strcmp(token, "LEFT") == 0) sInputEntries[sInputCount].held |= (1 << 5);
            else if (strcmp(token, "UP") == 0) sInputEntries[sInputCount].held |= (1 << 6);
            else if (strcmp(token, "DOWN") == 0) sInputEntries[sInputCount].held |= (1 << 7);
            else if (strcmp(token, "R") == 0) sInputEntries[sInputCount].held |= (1 << 8);
            else if (strcmp(token, "L") == 0) sInputEntries[sInputCount].held |= (1 << 9);
            token = strtok(NULL, "+");
        }
        sInputCount++;
    }
    fclose(f);
}

static void apply_input(int frame) {
    while (sInputIndex < sInputCount && sInputEntries[sInputIndex].frame <= frame) {
        uint16_t held = sInputEntries[sInputIndex].held;
        /* KEYINPUT is active low */
        IO16(REG_KEYINPUT) = 0x03FF & ~held;
        sInputIndex++;
    }
}

/* Interrupt Handling */
void Port_RaiseIrq(uint16_t bit) {
    sPending |= bit;
}

static void raise_irq(uint16_t bit) {
    Port_RaiseIrq(bit);
}

static void dispatch(void) {
    /* the game acknowledges by writing bits to IF, which here is plain RAM */
    sPending &= ~IO16(REG_IF);
    IO16(REG_IF) = 0;
    if (!(IO16(REG_IME) & 1)) return;

    while (1) {
        uint16_t pending_ie = sPending & IO16(REG_IE);
        if (pending_ie == 0) break;

        /* Find first index i whose bit is in pending_ie */
        int i = -1;
        uint16_t bit = 0;
        for (int j = 0; j < 14; j++) {
            if (pending_ie & sIntrBit[j]) {
                i = j;
                bit = sIntrBit[j];
                break;
            }
        }
        if (i == -1) break;

        /* Clear bit from sPending */
        sPending &= ~bit;

        /* Call handler */
        if (gIntrTable[i]) {
            gIntrTable[i]();
        }
    }
}

void VBlankIntrWait(void) {
    /* INTR_CHECK &= ~1 */
    *(volatile uint16_t *)REG_INTR_CHECK &= ~1;
    
    /* Block SIGALRM */
    sigset_t mask, old_mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGALRM);
    sigprocmask(SIG_BLOCK, &mask, &old_mask);
    
    while ((*(volatile uint16_t *)REG_INTR_CHECK & 1) == 0) {
        sigsuspend(&old_mask);
    }
    
    /* Restore mask */
    sigprocmask(SIG_SETMASK, &old_mask, NULL);
}

__attribute__((noreturn)) void Port_SoftReset(uint32_t flags) {
    (void)flags;
    fprintf(stderr, "soft reset\n");
    exit(0);
}

/* Sync Model */
static void sync_model(void) {
    for (int off = 0; off < 0x58; off += 2) {
        uint16_t v = IO16(off);
        /* Check if it's an affine reference point register */
        int is_ref = 0;
        if ((off >= 0x28 && off <= 0x2E) || (off >= 0x38 && off <= 0x3E)) {
            is_ref = 1;
        }
        
        if (is_ref) {
            int idx = off / 2;
            if (v != sLastRef[idx]) {
                agb2d_write_io(&gModel, off, v);
                sLastRef[idx] = v;
            }
        } else {
            gModel.io[off / 2] = v;
        }
    }
    /* Copy Palette and OAM */
    memcpy(gModel.pal, (void *)0x05000000, 1024);
    memcpy(gModel.oam, (void *)0x07000000, 1024);
}

/* POSIX timer state */
static timer_t sTimer = (timer_t)-1;
static struct timespec sLinePeriod;

/* An absolute schedule: line n is due at start + n periods, so the frame
 * rate is the GBA's on average however long each line's work takes (a
 * relative re-arm added it up: about 4 % slow, and the sound ran dry). If
 * the game falls more than a frame behind, the schedule restarts from now
 * rather than firing back to back and starving it. */
static struct timespec sNextLine;
static void arm_line_timer(void) {
    struct timespec now;
    struct itimerspec its;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (sNextLine.tv_sec == 0 && sNextLine.tv_nsec == 0)
        sNextLine = now;
    sNextLine.tv_nsec += sLinePeriod.tv_nsec;
    sNextLine.tv_sec += sLinePeriod.tv_sec + sNextLine.tv_nsec / 1000000000L;
    sNextLine.tv_nsec %= 1000000000L;
    long long behind = (long long)(now.tv_sec - sNextLine.tv_sec) * 1000000000LL + (now.tv_nsec - sNextLine.tv_nsec);
    if (behind > (long long)sLinePeriod.tv_nsec * 228)
        sNextLine = now;
    its.it_value = sNextLine;
    its.it_interval.tv_sec = 0;
    its.it_interval.tv_nsec = 0;
    timer_settime(sTimer, TIMER_ABSTIME, &its, NULL);
}

/* Signal Handler */
static int sLine = 0;

static void sigalrm_handler(int sig) {
    (void)sig;
    int line = sLine;

    if (line == 0) {
        /* Copy VRAM */
        memcpy(gModel.vram, (void *)0x06000000, 0x18000);
    }

    Port_TimersLine();

    /* Set VCOUNT */
    IO16(REG_VCOUNT) = line;
    
    /* Set DISPSTAT */
    /* DISPSTAT = (DISPSTAT & 0xFFF8) | (line >= 160 && line <= 226 ? 1 : 0)
       | (line == (DISPSTAT >> 8) ? 4 : 0) */
    uint16_t dispstat = IO16(REG_DISPSTAT);
    uint16_t new_dispstat = (dispstat & 0xFFF8);
    if (line >= 160 && line <= 226) {
        new_dispstat |= 1;
    }
    /* Check if line matches VCount match (bit 8-9 of DISPSTAT) */
    /* The spec says: (line == (DISPSTAT >> 8) ? 4 : 0) */
    /* But DISPSTAT >> 8 is the VCount match value? */
    /* In GBA, DISPSTAT bit 8-9 is VCount match value. */
    /* So we check if line == (IO16(REG_DISPSTAT) >> 8) */
    /* But we are updating DISPSTAT. So we should use the old value? */
    /* The spec says: "DISPSTAT = ... | (line == (DISPSTAT >> 8) ? 4 : 0)" */
    /* This implies using the current DISPSTAT value. */
    /* But we just updated DISPSTAT? No, we are computing new value. */
    /* Let's use the old DISPSTAT value for the check. */
    uint16_t old_dispstat = IO16(REG_DISPSTAT);
    uint16_t vcount_match = old_dispstat >> 8;
    if (line == vcount_match) {
        new_dispstat |= 4;
    }
    IO16(REG_DISPSTAT) = new_dispstat;
    
    /* Check VCount interrupt */
    if ((IO16(REG_DISPSTAT) & 4) && (IO16(REG_DISPSTAT) & 0x20)) {
        raise_irq(INTR_VCOUNT);
        dispatch();
    }
    
    /* VBlank start */
    if (line == 160) {
        agb2d_vblank(&gModel);
        if (IO16(REG_DISPSTAT) & 0x8) {
            raise_irq(INTR_VBLANK);
        }
        Port_DmaTimed(1);
        dispatch();
        end_of_frame();
    }
    
    /* Render Line */
    if (line < 160) {
        sync_model();
        agb2d_render_line(&gModel, line, gFrame[line]);
    }
    
    /* HBlank */
    IO16(REG_DISPSTAT) |= 2;
    if (IO16(REG_DISPSTAT) & 0x10) {
        raise_irq(INTR_HBLANK);
    }
    if (line < 160) {
        Port_DmaTimed(2);
    }
    dispatch();
    IO16(REG_DISPSTAT) &= ~2;

    sLine = (sLine + 1) % 228;
    arm_line_timer();
}


/* End of Frame */
static void end_of_frame(void) {
    static char path[256];
    
    /* Check if frame should be dumped */
    int dump = 0;
    if (sDumpAtCount > 0) {
        for (int i = 0; i < sDumpAtCount; i++) {
            if (sFrame == sDumpAt[i]) {
                dump = 1;
                break;
            }
        }
    } else {
        if (sDumpEvery > 0 && sFrame % sDumpEvery == 0) {
            dump = 1;
        }
    }
    
    if (dump && sDumpDir) {
        snprintf(path, sizeof(path), "%s/frame_%06d.png", sDumpDir, sFrame);
        png_write_bgr555(path, gFrame[0], 240, 160);
    }
    
    sFrame++;

    /* the live window: this frame out, the keys held in */
    if (Port_LiveActive()) {
        Port_LiveFrame(&gFrame[0][0]);
        IO16(REG_KEYINPUT) = 0x03FF & ~Port_LiveKeys();
    }
    
    /* Check frames limit */
    if (sFramesLimit > 0 && sFrame >= sFramesLimit) {
        exit(0);
    }
    
    /* Print progress */
    if (!sQuiet && sFrame % 600 == 0) {
        char buf[64];
        int len = snprintf(buf, sizeof(buf), "frame %d\n", sFrame);
        write(2, buf, len);
    }
    
    /* Apply input */
    apply_input(sFrame);
}

/* Main */
int main(int argc, char **argv) {
    /* Parse Arguments */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--frames") == 0) {
            sFramesLimit = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--dump") == 0) {
            sDumpDir = argv[++i];
        } else if (strcmp(argv[i], "--dump-every") == 0) {
            sDumpEvery = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--dump-at") == 0) {
            sDumpAtCount = 0;
            char *token = strtok(argv[++i], ",");
            while (token && sDumpAtCount < 256) {
                sDumpAt[sDumpAtCount++] = atoi(token);
                token = strtok(NULL, ",");
            }
        } else if (strcmp(argv[i], "--input") == 0) {
            parse_input_file(argv[++i]);
        } else if (strcmp(argv[i], "--period-us") == 0) {
            sPeriodUs = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--live") == 0) {
            /* the viewer's shared file: frames, keys and sound (port_live.h) */
            if (Port_LiveOpen(argv[++i]) != 0)
                exit(1);
        } else if (strcmp(argv[i], "--quiet") == 0) {
            sQuiet = 1;
        }
    }
    
    /* Map Memory */
    #ifndef MAP_FIXED_NOREPLACE
    #define MAP_FIXED_NOREPLACE 0x100000
    #endif
    
    /* the game's EWRAM_DATA is linked at 0x02000000 (it compares buffer
     * addresses with the GBA's RAM ranges): map fresh zero pages over it, as
     * the GBA's EWRAM, which is never loaded, starts out. The same memory is
     * mapped again right after it, as the GBA mirrors EWRAM every 256 KB: the
     * game reads past the end now and then (a blank save's checksums) */
    {
        int fd = memfd_create("ewram", 0);
        if (fd < 0 || ftruncate(fd, EWRAM_SIZE) != 0
         || mmap((void *)EWRAM_ADDR, EWRAM_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED|MAP_SHARED, fd, 0) == MAP_FAILED
         || mmap((void *)(EWRAM_ADDR + EWRAM_SIZE), EWRAM_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_SHARED, fd, 0) == MAP_FAILED) {
            fprintf(stderr, "EWRAM: %s\n", strerror(errno));
            exit(1);
        }
        close(fd);
    }
    if (mmap((void *)IWRAM_ADDR, IWRAM_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "IWRAM: %s\n", strerror(errno));
        exit(1);
    }
    if (mmap((void *)IO_ADDR, IO_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "IO: %s\n", strerror(errno));
        exit(1);
    }
    if (mmap((void *)PALETTE_ADDR, PALETTE_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "Palette: %s\n", strerror(errno));
        exit(1);
    }
    if (mmap((void *)VRAM_ADDR, VRAM_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "VRAM: %s\n", strerror(errno));
        exit(1);
    }
    if (mmap((void *)OAM_ADDR, OAM_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "OAM: %s\n", strerror(errno));
        exit(1);
    }
    if (mmap((void *)ROM_GPIO_ADDR, ROM_GPIO_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "ROM GPIO: %s\n", strerror(errno));
        exit(1);
    }
    if (mmap((void *)FLASH_ADDR, FLASH_SIZE, PROT_READ|PROT_WRITE, MAP_FIXED_NOREPLACE|MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED) {
        fprintf(stderr, "Flash: %s\n", strerror(errno));
        exit(1);
    }
    
    /* Memset Flash */
    memset((void *)FLASH_ADDR, 0xFF, FLASH_SIZE);
    
    /* Set KEYINPUT */
    IO16(REG_KEYINPUT) = 0x03FF;
    
    apply_input(0);

    /* Reset AGB2D */
    agb2d_reset(&gModel);
    
    /* Install Signal Handler */
    sNewSigaction.sa_handler = sigalrm_handler;
    sigemptyset(&sNewSigaction.sa_mask);
    sNewSigaction.sa_flags = SA_RESTART;
    sigaction(SIGALRM, &sNewSigaction, NULL);
    
    /* Create POSIX timer */
    struct sigevent sev;
    memset(&sev, 0, sizeof(sev));
    sev.sigev_notify = SIGEV_SIGNAL;
    sev.sigev_signo = SIGALRM;
    if (timer_create(CLOCK_MONOTONIC, &sev, &sTimer) != 0) {
        fprintf(stderr, "timer_create: %s\n", strerror(errno));
        exit(1);
    }
    
    /* Compute line period in nanoseconds */
    long long period_ns = (long long)sPeriodUs * 1000 / 228;
    if (period_ns <= 0) period_ns = 1;
    sLinePeriod.tv_sec = period_ns / 1000000000LL;
    sLinePeriod.tv_nsec = period_ns % 1000000000LL;
    
    /* Arm timer */
    arm_line_timer();
    
    /* Reduce kernel timer slack so short sleeps are not rounded up */
    prctl(PR_SET_TIMERSLACK, 1);
    
    /* Start-up as the GBA's start-up code does */
    Port_InstallFaultHandler();
    RegisterRamReset(0xFF);
    
    /* Run Game */
    AgbMain();
    
    return 0;
}
