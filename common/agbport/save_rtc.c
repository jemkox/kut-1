/*
 * save_rtc.c — the cartridge's 128 KB flash (kept in memory and in the file W1_SAVE) and its Seiko RTC (the PC's clock, in BCD), replacing the decompilation's hardware drivers.
 * Written by the local Qwen 3.6 35B-A3B from a spec; two rounds; the clashing names and static public functions fixed in review.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint8_t bool8;

/* Game-visible globals */
u16 (*ProgramFlashByte)(u16 sectorNum, u32 offset, u8 data);
u16 (*ProgramFlashSector)(u16 sectorNum, u8 *src);
u16 (*EraseFlashChip)(void);
u16 (*EraseFlashSector)(u16 sectorNum);
u16 SetFlashTimerIntr(u8 timerNum, void (**intrFunc)(void));
u16 IdentifyFlash(void);
void ReadFlash(u16 sectorNum, u32 offset, u8 *dest, u32 size);
u32 VerifyFlashSector(u16 sectorNum, u8 *src);
u32 ProgramFlashSectorAndVerify(u16 sectorNum, u8 *src);

u16 gFlashNumRemainingBytes;
u8 gFlashTimeoutFlag;
const void *gFlash;
const u16 *gFlashMaxTime;

/* Flash storage */
static u8 sFlash[0x20000];
static u16 Flash_EraseSector(u16 sectorNum);

/* RTC storage. The clock: the PC's; on the watch (PORT_RV), for now, a fixed
 * date that runs with the frames (port_rv.c's port_seconds) */
#ifdef PORT_RV
extern uint32_t port_seconds(void);
#define PORT_NOW() ((time_t)1767268800 + (time_t)port_seconds())   /* 2026-01-01 12:00 UTC */
#else
#define PORT_NOW() time(NULL)
#endif
static int64_t sOffset = 0;

/* Helper: BCD encode/decode */
static u8 bcd_encode(u8 val) {
    return (val / 10) * 16 + (val % 10);
}

static u8 bcd_decode(u8 val) {
    return (val / 16) * 10 + (val % 16);
}

/* Path helper */
static const char *SavePath(void) {
    static char path[4096];
    const char *env = getenv("W1_SAVE");
    if (env && strlen(env) < sizeof(path)) {
        strcpy(path, env);
    } else {
        strcpy(path, "pokeemerald.sav");
    }
    return path;
}

/* Sector write helper */
static void SaveSector(u16 sector) {
#ifdef PORT_RV
    (void)sector;                       /* the watch keeps the save in memory for now */
    return;
#endif
    static int failed = 0;
    const char *path = SavePath();
    FILE *fp = fopen(path, "r+b");
    if (!fp) {
        fp = fopen(path, "w+b");
        if (fp) {
            static u8 zero_ff[0x20000];
            memset(zero_ff, 0xFF, sizeof(zero_ff));
            fwrite(zero_ff, 1, 0x20000, fp);
            fclose(fp);
            fp = fopen(path, "r+b");
        }
    }
    if (fp) {
        if (fseek(fp, sector * 0x1000, SEEK_SET) == 0) {
            if (fwrite(&sFlash[sector * 0x1000], 1, 0x1000, fp) != 0x1000) {
                if (!failed) {
                    fprintf(stderr, "save_rtc: write error\n");
                    failed = 1;
                }
            }
        }
        fclose(fp);
    }
}

/* Flash implementations */

static u16 Flash_ProgramByte(u16 sectorNum, u32 offset, u8 data) {
    u32 addr = (u32)sectorNum * 0x1000 + offset;
    if (addr < 0x20000) {
        sFlash[addr] &= data;
        SaveSector(sectorNum);
    }
    return 0;
}

static u16 Flash_ProgramSector(u16 sectorNum, u8 *src) {
    Flash_EraseSector(sectorNum);
    u32 addr = (u32)sectorNum * 0x1000;
    memcpy(&sFlash[addr], src, 0x1000);
    SaveSector(sectorNum);
    return 0;
}

static u16 Flash_EraseChip(void) {
    memset(sFlash, 0xFF, 0x20000);
    u16 i;
    for (i = 0; i < 32; i++) {
        SaveSector(i);
    }
    return 0;
}

static u16 Flash_EraseSector(u16 sectorNum) {
    u32 addr = (u32)sectorNum * 0x1000;
    memset(&sFlash[addr], 0xFF, 0x1000);
    SaveSector(sectorNum);
    return 0;
}

u16 SetFlashTimerIntr(u8 timerNum, void (**intrFunc)(void)) {
    (void)timerNum;
    (void)intrFunc;
    return 0;
}

u16 IdentifyFlash(void) {
    memset(sFlash, 0xFF, 0x20000);
    
#ifndef PORT_RV
    const char *path = SavePath();
    FILE *fp = fopen(path, "rb");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long fsize = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (fsize == 0x20000) {
            fread(sFlash, 1, 0x20000, fp);
        }
        fclose(fp);
    }
#endif

    ProgramFlashByte = Flash_ProgramByte;
    ProgramFlashSector = Flash_ProgramSector;
    EraseFlashChip = Flash_EraseChip;
    EraseFlashSector = Flash_EraseSector;

    return 0;
}

void ReadFlash(u16 sectorNum, u32 offset, u8 *dest, u32 size) {
    u32 addr = (u32)sectorNum * 0x1000 + offset;
    if (addr + size <= 0x20000) {
        memcpy(dest, &sFlash[addr], size);
    }
}

u32 VerifyFlashSector(u16 sectorNum, u8 *src) {
    u32 addr = (u32)sectorNum * 0x1000;
    u32 i;
    for (i = 0; i < 0x1000; i++) {
        if (sFlash[addr + i] != src[i]) {
            return i + 1;
        }
    }
    return 0;
}

u32 ProgramFlashSectorAndVerify(u16 sectorNum, u8 *src) {
    u32 result = 0;
    u32 i;
    for (i = 0; i < 3; i++) {
        ProgramFlashSector(sectorNum, src);
        result = VerifyFlashSector(sectorNum, src);
        if (result == 0) {
            return 0;
        }
    }
    return result;
}

/* RTC implementations */

struct SiiRtcInfo {
    u8 year, month, day, dayOfWeek, hour, minute, second, status, alarmHour, alarmMinute;
};

void SiiRtcUnprotect(void) {
    /* Do nothing */
}

void SiiRtcProtect(void) {
    /* Do nothing */
}

u8 SiiRtcProbe(void) {
    return 1;
}

bool8 SiiRtcReset(void) {
    sOffset = 0;
    return 1;
}

bool8 SiiRtcGetStatus(struct SiiRtcInfo *rtc) {
    rtc->status = 0x40;
    return 1;
}

bool8 SiiRtcSetStatus(struct SiiRtcInfo *rtc) {
    (void)rtc;
    return 1;
}

bool8 SiiRtcGetDateTime(struct SiiRtcInfo *rtc) {
    time_t now = PORT_NOW() + sOffset;
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    
    rtc->year = bcd_encode(tm_info.tm_year % 100);
    rtc->month = bcd_encode(tm_info.tm_mon + 1);
    rtc->day = bcd_encode(tm_info.tm_mday);
    rtc->dayOfWeek = tm_info.tm_wday;
    rtc->hour = bcd_encode(tm_info.tm_hour);
    rtc->minute = bcd_encode(tm_info.tm_min);
    rtc->second = bcd_encode(tm_info.tm_sec);
    rtc->status = 0x40;
    rtc->alarmHour = 0;
    rtc->alarmMinute = 0;
    return 1;
}

bool8 SiiRtcSetDateTime(struct SiiRtcInfo *rtc) {
    int year = bcd_decode(rtc->year) + 2000;
    int month = bcd_decode(rtc->month);
    int day = bcd_decode(rtc->day);
    int hour = bcd_decode(rtc->hour);
    int minute = bcd_decode(rtc->minute);
    int second = bcd_decode(rtc->second);
    
    struct tm tm_info;
    memset(&tm_info, 0, sizeof(tm_info));
    tm_info.tm_year = year - 1900;
    tm_info.tm_mon = month - 1;
    tm_info.tm_mday = day;
    tm_info.tm_hour = hour;
    tm_info.tm_min = minute;
    tm_info.tm_sec = second;
    tm_info.tm_isdst = -1;
    
    time_t t = mktime(&tm_info);
    if (t == (time_t)-1) {
        return 0;
    }
    
    time_t now = PORT_NOW();
    sOffset = t - now;
    return 1;
}

bool8 SiiRtcGetTime(struct SiiRtcInfo *rtc) {
    time_t now = PORT_NOW() + sOffset;
    struct tm tm_info;
    localtime_r(&now, &tm_info);
    
    rtc->hour = bcd_encode(tm_info.tm_hour);
    rtc->minute = bcd_encode(tm_info.tm_min);
    rtc->second = bcd_encode(tm_info.tm_sec);
    return 1;
}

bool8 SiiRtcSetTime(struct SiiRtcInfo *rtc) {
    int hour = bcd_decode(rtc->hour);
    int minute = bcd_decode(rtc->minute);
    int second = bcd_decode(rtc->second);
    
    struct tm tm_info;
    memset(&tm_info, 0, sizeof(tm_info));
    time_t now = PORT_NOW();
    struct tm now_tm;
    localtime_r(&now, &now_tm);
    
    tm_info.tm_year = now_tm.tm_year;
    tm_info.tm_mon = now_tm.tm_mon;
    tm_info.tm_mday = now_tm.tm_mday;
    tm_info.tm_hour = hour;
    tm_info.tm_min = minute;
    tm_info.tm_sec = second;
    tm_info.tm_isdst = -1;
    
    time_t t = mktime(&tm_info);
    if (t == (time_t)-1) {
        return 0;
    }
    
    time_t current = PORT_NOW();
    sOffset = t - current;
    return 1;
}
