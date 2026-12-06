/*
 * m4a_mix.c — the m4a sound engine's mixer (SoundMain, SoundMainRAM and its
 * two ARM loops), translated from the decompilation's ARM assembly; each
 * frame's samples also go to Port_PcmFrame.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), in two
 * rounds (the first was cut off); in review: a sample read that cast the
 * address instead of loading from it, a stray declaration, the frame's
 * buffer position offset also taken at a counter of 1 (it wrote 224 samples
 * past the buffer, over the cry players). The two uncompressed mixing loops
 * (fixed rate and pitched) were rewritten from a plain description by
 * Strata after the register-level version wrote nothing; the reverb pass
 * no longer moves the frame pointer the mixing uses.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "global.h"
#include "gba/m4a_internal.h"
#include <stdint.h>

#ifndef VCOUNT_VBLANK
#define VCOUNT_VBLANK 0x80
#endif
#ifndef TOTAL_SCANLINES
#define TOTAL_SCANLINES 128
#endif
#ifndef TONEDATA_TYPE_REV
#define TONEDATA_TYPE_REV 0x10
#endif
#ifndef TONEDATA_TYPE_CMP
#define TONEDATA_TYPE_CMP 0x20
#endif
#ifndef TONEDATA_TYPE_FIX
#define TONEDATA_TYPE_FIX 0x08
#endif
#ifndef SOUND_CHANNEL_SF_SPECIAL
#define SOUND_CHANNEL_SF_SPECIAL 0x20
#endif
#ifndef SOUND_CHANNEL_SF_ON
#define SOUND_CHANNEL_SF_ON 0xF4
#endif
#ifndef SOUND_CHANNEL_SF_START
#define SOUND_CHANNEL_SF_START 0x80
#endif
#ifndef SOUND_CHANNEL_SF_STOP
#define SOUND_CHANNEL_SF_STOP 0x40
#endif
#ifndef SOUND_CHANNEL_SF_LOOP
#define SOUND_CHANNEL_SF_LOOP 0x10
#endif
#ifndef SOUND_CHANNEL_SF_IEC
#define SOUND_CHANNEL_SF_IEC 0x04
#endif
#ifndef SOUND_CHANNEL_SF_ENV
#define SOUND_CHANNEL_SF_ENV 0x03
#endif
#ifndef SOUND_CHANNEL_SF_ENV_ATTACK
#define SOUND_CHANNEL_SF_ENV_ATTACK 0x03
#endif
#ifndef SOUND_CHANNEL_SF_ENV_DECAY
#define SOUND_CHANNEL_SF_ENV_DECAY 0x02
#endif
#ifndef WAVE_DATA_FLAG_LOOP
#define WAVE_DATA_FLAG_LOOP 0xC0
#endif
#ifndef SoundChannel_size
#define SoundChannel_size 64
#endif

char SoundMainRAM[0x800];


__attribute__((weak)) void Port_PcmFrame(const s8 *left, const s8 *right, int n)
{
    (void)left;
    (void)right;
    (void)n;
}

static s8 sDecodingBuffer[0x40];
static const s8 gDeltaEncodingTable[16] = {
    0, 1, 2, 3, -4, -3, -2, -1,
    8, 7, 6, 5, -8, -7, -6, -5
};

static u32 rotR32(u32 x, u32 n)
{
    n &= 31u;
    if (n == 0u)
        return x;
    return (x >> n) | (x << (32u - n));
}

static u32 load32(const s8 *p)
{
    u32 v;
    memcpy(&v, (const void *)p, 4);
    return v;
}

static void store32(s8 *p, u32 v)
{
    memcpy((void *)p, &v, 4);
}

static u32 getXpi32(struct SoundChannel *c)
{
    u32 v;
    memcpy(&v, (const void *)&c->xpi, 4);
    return v;
}

static void setXpi32(struct SoundChannel *c, u32 v)
{
    memcpy((void *)&c->xpi, &v, 4);
}

static u8 getWaveFlags(const struct WaveData *w)
{
    return (u8)(w->status >> 8);
}

u32 umul3232H32(u32 multiplier, u32 multiplicand)
{
    u64 product = (u64)multiplier * (u64)multiplicand;
    return (u32)(product >> 32);
}

static void SoundMixer(struct SoundInfo *si);
static void SoundMainRAM_Unk1(struct SoundInfo *si, struct SoundChannel *chan,
                              s8 *buffer, u32 samples, u32 loopLen,
                              const s8 *loopStartPtr);
static s32 SoundMainRAM_Unk2(struct SoundChannel *chan, u32 cp);

void SoundMain(void)
{
    struct SoundInfo *si = SOUND_INFO_PTR;

    /* SoundMain_1: ident lock check. */
    if (si->ident != ID_NUMBER)
        return;
    si->ident = ID_NUMBER + 1;

    /* SoundMain_1/2/3: compute the per-channel time budget. */
    u32 limit = si->maxLines;
    if (limit != 0) {
        u32 vcount = REG_VCOUNT;
        if (vcount < VCOUNT_VBLANK)
            vcount += TOTAL_SCANLINES;
        limit += vcount;
    }

    /* Call the sequencer head if present. */
    if (si->MPlayMainHead != 0)
        si->MPlayMainHead(si->musicPlayerHead);

    /* Call CGB sound. */
    if (si->CgbSound != 0)
        si->CgbSound();

    /* SoundMain_5: choose the current PCM DMA buffer half. */
    u32 samples = (u32)si->pcmSamplesPerVBlank;
    s8 *buffer = si->pcmBuffer;

    u8 counter = si->pcmDmaCounter;
    if (counter > 1) {                  /* subs r7, r4, 1; bls: not for 0 or 1 */
        u32 r7 = (u32)(counter - 1);
        u32 r1 = (u32)(si->pcmDmaPeriod - r7);
        buffer += samples * r1;
    }

    /* The assembly tail-calls the RAM copy of SoundMainRAM. */
    SoundMixer(si);
}

/* SoundMainRAM_Unk2: decode one 64-sample delta block and return the sample
   at the low 6 bits of the current pointer. */
static s32 SoundMainRAM_Unk2(struct SoundChannel *chan, u32 cp)
{
    u32 block = cp >> 6;
    u32 xpi = getXpi32(chan);

    if (block != xpi) {
        setXpi32(chan, block);

        const struct WaveData *wav = chan->wav;
        const s8 *src = (const s8 *)((const u8 *)wav + 0x10 + 0x21u * block);

        s8 *dst = sDecodingBuffer;
        s32 current = (s32)(s8)*src++;
        *dst++ = (s8)current;

        u32 remaining = 0x40u;
        u8 byte = (u8)*src++;

        while (remaining > 2u) {
            u32 nibble = (u32)(byte >> 4);
            current += (s32)gDeltaEncodingTable[nibble];
            *dst++ = (s8)current;

            nibble = (u32)(byte & 0xF);
            current += (s32)gDeltaEncodingTable[nibble];
            *dst++ = (s8)current;

            remaining -= 2u;
            if (remaining <= 2u)
                break;

            byte = (u8)*src++;
        }

        /* The final low nibble is handled by the common tail below. */
        if (remaining == 2u) {
            u32 nibble = (u32)(byte & 0xF);
            current += (s32)gDeltaEncodingTable[nibble];
            *dst++ = (s8)current;
        }
    }

    return (s32)(s8)sDecodingBuffer[cp & 0x3Fu];
}

/* SoundMainRAM_Unk1: compressed / reversed channel mixer. */
static void SoundMainRAM_Unk1(struct SoundInfo *si, struct SoundChannel *chan,
                              s8 *buffer, u32 samples, u32 loopLen,
                              const s8 *loopStartPtr)
{
    const struct WaveData *wav = chan->wav;
    u8 flags = chan->statusFlags;

    /* _081DD2B4 entry: one-time pointer setup for CMP/REV channels. */
    if ((flags & SOUND_CHANNEL_SF_SPECIAL) == 0) {
        flags |= SOUND_CHANNEL_SF_SPECIAL;
        chan->statusFlags = flags;

        if (chan->type & TONEDATA_TYPE_REV) {
            u32 size = wav->size;
            u32 wavAddr = (u32)(uintptr_t)(const void *)wav;
            u32 cp = (u32)(uintptr_t)(const void *)chan->currentPointer;
            u32 r1 = size + (wavAddr << 1) + 0x20u;
            cp = r1 - cp;
            chan->currentPointer = (s8 *)(uintptr_t)cp;
        }

        if (wav->type != 0) {
            u32 wavAddr = (u32)(uintptr_t)(const void *)wav;
            u32 cp = (u32)(uintptr_t)(const void *)chan->currentPointer;
            cp = cp - wavAddr - 0x10u;
            chan->currentPointer = (s8 *)(uintptr_t)cp;
        }
    }

    /* _081DD2B4: local state. */
    u32 r8;
    if (chan->type & TONEDATA_TYPE_FIX)
        r8 = 0x800000u;
    else
        r8 = (u32)si->divFreq * chan->frequency;

    u32 r9 = chan->fw;
    u32 r10 = (u32)chan->envelopeVolumeRight << 16;
    u32 r11 = (u32)chan->envelopeVolumeLeft << 16;
    u32 r2 = chan->count;
    u32 r3 = (u32)(uintptr_t)(const void *)chan->currentPointer;
    s8 *r5 = buffer;

    if (wav->type == 0) {
        /* _081DD468: reverse uncompressed. */
        if ((chan->type & TONEDATA_TYPE_REV) == 0)
            return;

        const s8 *cp = (const s8 *)(uintptr_t)r3;
        u32 processed = 0;

        while (samples > 0u) {
            u32 leftAcc = load32(r5);
            u32 rightAcc = load32(r5 + PCM_DMA_BUF_SIZE);

            cp -= 1;
            s32 s0 = (s32)(s8)*cp++;
            s32 s1 = (s32)(s8)*cp;
            s32 delta = s1 - s0;

            for (int i = 0; i < 4; i++) {
                s32 lr = (s32)r9 * delta;
                s32 sample = s0 + (lr >> 23);

                u32 prod = (u32)r10 * (u32)sample;
                prod &= ~0xFF0000u;
                leftAcc = prod + rotR32(leftAcc, 8);

                prod = (u32)r11 * (u32)sample;
                prod &= ~0xFF0000u;
                rightAcc = prod + rotR32(rightAcc, 8);

                r9 += r8;
                u32 step = r9 >> 23;
                if (step == 0u) {
                    processed++;
                    continue;
                }

                r9 &= ~0x3F800000u;
                if (r2 <= step) {
                    r2 = 0u;
                    if (loopLen != 0u) {
                        cp = loopStartPtr;
                        processed++;
                        continue;
                    }
                    break;
                }

                r2 -= step;
                if (step == 1u)
                    s0 += delta;

                if (step > 1u)
                    cp -= step - 1;

                cp -= step - 1;
                s0 = (s32)(s8)*cp++;
                s1 = (s32)(s8)*cp;
                delta = s1 - s0;
                processed++;
            }

            if (processed < 4u) {
                u32 shift = (3u - processed) * 8u;
                leftAcc = rotR32(leftAcc, shift);
                rightAcc = rotR32(rightAcc, shift);

                store32(r5, leftAcc);
                store32(r5 + PCM_DMA_BUF_SIZE, rightAcc);
                r5 += 4;
                samples = 0u;
                break;
            }

            store32(r5, leftAcc);
            store32(r5 + PCM_DMA_BUF_SIZE, rightAcc);
            r5 += 4;
            samples -= 4u;
        }

        chan->currentPointer = (s8 *)(uintptr_t)(const void *)cp;
        chan->fw = r9;
        chan->count = r2;
        return;
    }

    /* Compressed path. */
    setXpi32(chan, 0xFF000000u);

    if ((chan->type & TONEDATA_TYPE_REV) == 0) {
        /* _081DD3C0 forward compressed. */
        s32 s0 = SoundMainRAM_Unk2(chan, r3);
        r3 += 1u;
        s32 s1 = SoundMainRAM_Unk2(chan, r3);
        s32 delta = s1 - s0;

        u32 loopStartSample = wav->loopStart;

        while (samples > 0u) {
            u32 leftAcc = load32(r5);
            u32 rightAcc = load32(r5 + PCM_DMA_BUF_SIZE);
            u32 processed = 0;

            for (int i = 0; i < 4; i++) {
                s32 lr = (s32)r9 * delta;
                s32 sample = s0 + (lr >> 23);

                u32 prod = (u32)r10 * (u32)sample;
                prod &= ~0xFF0000u;
                leftAcc = prod + rotR32(leftAcc, 8);

                prod = (u32)r11 * (u32)sample;
                prod &= ~0xFF0000u;
                rightAcc = prod + rotR32(rightAcc, 8);

                r9 += r8;
                u32 step = r9 >> 23;
                if (step == 0u) {
                    processed++;
                    continue;
                }

                r9 &= ~0x3F800000u;
                if (r2 <= step) {
                    r2 = 0u;
                    if (loopLen != 0u) {
                        r3 = loopStartSample;
                        processed++;
                        continue;
                    }
                    break;
                }

                r2 -= step;
                if (step == 1u)
                    s0 += delta;

                if (step > 1u)
                    r3 += step - 1;

                s0 = SoundMainRAM_Unk2(chan, r3);
                r3 += 1u;
                s1 = SoundMainRAM_Unk2(chan, r3);
                delta = s1 - s0;
                processed++;
            }

            if (processed < 4u) {
                u32 shift = (3u - processed) * 8u;
                leftAcc = rotR32(leftAcc, shift);
                rightAcc = rotR32(rightAcc, shift);

                store32(r5, leftAcc);
                store32(r5 + PCM_DMA_BUF_SIZE, rightAcc);
                r5 += 4;
                samples = 0u;
                break;
            }

            store32(r5, leftAcc);
            store32(r5 + PCM_DMA_BUF_SIZE, rightAcc);
            r5 += 4;
            samples -= 4u;
        }

        chan->currentPointer = (s8 *)(uintptr_t)r3;
        chan->fw = r9;
        chan->count = r2;
        return;
    }

    /* _081DD3C0 reverse compressed. */
    r3 -= 1u;
    s32 s0 = SoundMainRAM_Unk2(chan, r3);
    r3 -= 1u;
    s32 s1 = SoundMainRAM_Unk2(chan, r3);
    s32 delta = s1 - s0;

    u32 loopStartSample = wav->loopStart;

    while (samples > 0u) {
        u32 leftAcc = load32(r5);
        u32 rightAcc = load32(r5 + PCM_DMA_BUF_SIZE);
        u32 processed = 0;

        for (int i = 0; i < 4; i++) {
            s32 lr = (s32)r9 * delta;
            s32 sample = s0 + (lr >> 23);

            u32 prod = (u32)r10 * (u32)sample;
            prod &= ~0xFF0000u;
            leftAcc = prod + rotR32(leftAcc, 8);

            prod = (u32)r11 * (u32)sample;
            prod &= ~0xFF0000u;
            rightAcc = prod + rotR32(rightAcc, 8);

            r9 += r8;
            u32 step = r9 >> 23;
            if (step == 0u) {
                processed++;
                continue;
            }

            r9 &= ~0x3F800000u;
            if (r2 <= step) {
                r2 = 0u;
                if (loopLen != 0u) {
                    r3 = loopStartSample;
                    processed++;
                    continue;
                }
                break;
            }

            r2 -= step;
            if (step == 1u)
                s0 += delta;

            if (step > 1u)
                r3 -= step - 1;

            r3 -= step - 1;
            s0 = SoundMainRAM_Unk2(chan, r3);
            r3 -= 1u;
            s1 = SoundMainRAM_Unk2(chan, r3);
            delta = s1 - s0;
            processed++;
        }

        if (processed < 4u) {
            u32 shift = (3u - processed) * 8u;
            leftAcc = rotR32(leftAcc, shift);
            rightAcc = rotR32(rightAcc, shift);

            store32(r5, leftAcc);
            store32(r5 + PCM_DMA_BUF_SIZE, rightAcc);
            r5 += 4;
            samples = 0u;
            break;
        }

        store32(r5, leftAcc);
        store32(r5 + PCM_DMA_BUF_SIZE, rightAcc);
        r5 += 4;
        samples -= 4u;
    }

    r3 += 2u;
    chan->currentPointer = (s8 *)(uintptr_t)r3;
    chan->fw = r9;
    chan->count = r2;
}

/* MixFixed: fixed-rate mixing, one source sample per output sample.
   Handles end-of-sound looping or stopping, then stores channel state. */
static void MixFixed(struct SoundChannel *chan, s8 *out, u32 n, u32 loopLen, const s8 *loopStart)
{
    const s8 *p = chan->currentPointer;
    s32 count = (s32)chan->count;
    u8 volA = chan->envelopeVolumeRight;
    u8 volB = chan->envelopeVolumeLeft;

    for (u32 i = 0; i < n; i++) {
        s32 v = (s32)*p++;
        out[i] = (s8)(u8)(out[i] + (((s32)volA * v) >> 8));
        out[i + PCM_DMA_BUF_SIZE] = (s8)(u8)(out[i + PCM_DMA_BUF_SIZE] + (((s32)volB * v) >> 8));

        count -= 1;
        if (count == 0) {
            if (loopLen != 0) {
                p = loopStart;
                count = (s32)loopLen;
            } else {
                chan->statusFlags = 0;
                return;
            }
        }
    }

    chan->currentPointer = p;
    chan->count = (u32)count;
    chan->fw = chan->fw;
}

/* MixPitched: pitched mixing with linear interpolation and 23-bit fixed point.
   Handles end-of-sound looping or stopping, then stores channel state. */
static void MixPitched(struct SoundChannel *chan, s8 *out, u32 n, u32 step, u32 loopLen, const s8 *loopStart)
{
    const s8 *p = chan->currentPointer;
    s32 s0 = (s32)p[0];
    s32 s1 = (s32)p[1];
    p += 1;
    s32 d = s1 - s0;
    u32 fw = chan->fw;
    s32 count = (s32)chan->count;
    u8 volA = chan->envelopeVolumeRight;
    u8 volB = chan->envelopeVolumeLeft;

    for (u32 i = 0; i < n; i++) {
        s32 v = s0 + ((s32)(fw * (u32)d) >> 23);
        out[i] = (s8)(u8)(out[i] + (((s32)volA * v) >> 8));
        out[i + PCM_DMA_BUF_SIZE] = (s8)(u8)(out[i + PCM_DMA_BUF_SIZE] + (((s32)volB * v) >> 8));

        fw += step;
        u32 k = fw >> 23;
        if (k == 0) {
            continue;
        }

        fw &= 0x7FFFFF;
        count -= (s32)k;

        if (count <= 0) {
            if (loopLen == 0) {
                chan->statusFlags = 0;
                return;
            }

            s32 over = -count;
            s32 loopLenS = (s32)loopLen;
            while (count <= 0) {
                count += loopLenS;
                if (count <= 0) {
                    over -= loopLenS;
                }
            }

            p = loopStart + over;
            s0 = (s32)p[0];
            s1 = (s32)p[1];
            p += 1;
            d = s1 - s0;
        } else {
            if (k == 1) {
                s0 = s1;
            } else {
                s0 = (s32)p[k - 1];
                p += k - 1;
            }
            s1 = (s32)p[1];
            p += 1;
            d = s1 - s0;
        }
    }

    chan->currentPointer = p - 1;
    chan->fw = fw;
    chan->count = (u32)count;
}

/* SoundMainRAM: the mixer body. */
static void SoundMixer(struct SoundInfo *si)
{
    u32 samples = (u32)si->pcmSamplesPerVBlank;
    s8 *buffer = si->pcmBuffer;
    s8 *frameLeft = buffer;
    s8 *frameRight = buffer + PCM_DMA_BUF_SIZE;

    /* Rebuffer offset calculation from SoundMain_5. */
    u8 counter = si->pcmDmaCounter;
    if (counter > 1) {                  /* subs r7, r4, 1; bls: not for 0 or 1 */
        u32 r7 = (u32)(counter - 1);
        u32 r1 = (u32)(si->pcmDmaPeriod - r7);
        buffer += samples * r1;
        frameLeft = buffer;
        frameRight = buffer + PCM_DMA_BUF_SIZE;
    }

    /* SoundMainRAM_Reverb. */
    if (si->reverb != 0) {
        s8 *r7;
        if (counter == 2)
            r7 = si->pcmBuffer;
        else
            r7 = buffer + samples;

        u32 n = samples;
        s8 *rv = buffer;                    /* its own pointer: the mixing below starts at buffer */
        while (n-- > 0u) {
            s32 r0 = (s32)(s8)rv[PCM_DMA_BUF_SIZE];
            s32 r1 = (s32)(s8)rv[0];
            r0 += r1;

            r1 = (s32)(s8)r7[PCM_DMA_BUF_SIZE];
            r0 += r1;

            r1 = (s32)(s8)r7[0];
            r7 += 1;
            r0 += r1;

            r1 = r0 * (s32)si->reverb;
            r0 = r1 >> 9;
            if (r0 & 0x80)
                r0 += 1;

            rv[PCM_DMA_BUF_SIZE] = (s8)r0;
            rv[0] = (s8)r0;
            rv += 1;
        }
    } else {
        /* SoundMainRAM_NoReverb: zero the current frame, in 4-byte chunks. */
        u32 zeroCount = samples & ~3u;
        for (u32 i = 0; i < zeroCount; i++) {
            buffer[i] = 0;
            buffer[i + PCM_DMA_BUF_SIZE] = 0;
        }
    }

    /* _081DCF36: channel loop. */
    u32 remaining = si->maxChans;
    struct SoundChannel *chan = si->chans;
    u32 limit = si->maxLines;

    while (1) {
        /* Per-channel time check. */
        if (limit != 0) {
            u32 vcount = REG_VCOUNT;
            if (vcount < VCOUNT_VBLANK)
                vcount += TOTAL_SCANLINES;
            if (vcount >= limit)
                break;
        }

        /* _081DCF60: status/envelope update. */
        u8 flags = chan->statusFlags;
        u8 envVol;

        if ((flags & SOUND_CHANNEL_SF_ON) == 0) {
            chan = (struct SoundChannel *)((u8 *)chan + SoundChannel_size);
            if (remaining == 0)
                break;
            remaining--;
            if (remaining == 0)
                break;
            continue;
        }

        if (flags & SOUND_CHANNEL_SF_START) {
            if (flags & SOUND_CHANNEL_SF_STOP) {
                chan->statusFlags = 0;
                chan = (struct SoundChannel *)((u8 *)chan + SoundChannel_size);
                if (remaining == 0)
                    break;
                remaining--;
                if (remaining == 0)
                    break;
                continue;
            }

            flags = SOUND_CHANNEL_SF_ENV_ATTACK;
            chan->statusFlags = flags;
            chan->currentPointer = chan->wav->data + chan->count;
            chan->count = chan->wav->size - chan->count;
            chan->envelopeVolume = 0;
            chan->fw = 0;
            envVol = 0;

            if ((getWaveFlags(chan->wav) & WAVE_DATA_FLAG_LOOP) != 0) {
                flags |= SOUND_CHANNEL_SF_LOOP;
                chan->statusFlags = flags;
            }

            u32 tmp = (u32)envVol + chan->attack;
            if (tmp > 0xFFu) {
                tmp = 0xFFu;
                flags = (u8)(flags - 1);
                chan->statusFlags = flags;
            }
            envVol = (u8)tmp;
        } else {
            envVol = chan->envelopeVolume;

            if (flags & SOUND_CHANNEL_SF_IEC) {
                u8 len = (u8)(chan->pseudoEchoLength - 1);
                chan->pseudoEchoLength = len;
                if (len != 0) {
                    /* store */
                } else {
                    chan->statusFlags = 0;
                    chan = (struct SoundChannel *)((u8 *)chan + SoundChannel_size);
                    if (remaining == 0)
                        break;
                    remaining--;
                    if (remaining == 0)
                        break;
                    continue;
                }
            } else if (flags & SOUND_CHANNEL_SF_STOP) {
                u32 tmp = ((u32)envVol * chan->release) >> 8;
                if (tmp > chan->pseudoEchoVolume) {
                    envVol = (u8)tmp;
                } else {
                    envVol = chan->pseudoEchoVolume;
                    if (envVol == 0) {
                        chan->statusFlags = 0;
                        chan = (struct SoundChannel *)((u8 *)chan + SoundChannel_size);
                        if (remaining == 0)
                            break;
                        remaining--;
                        if (remaining == 0)
                            break;
                        continue;
                    }
                    flags |= SOUND_CHANNEL_SF_IEC;
                    chan->statusFlags = flags;
                }
            } else {
                u8 envBits = flags & SOUND_CHANNEL_SF_ENV;
                if (envBits == SOUND_CHANNEL_SF_ENV_DECAY) {
                    u32 tmp = ((u32)envVol * chan->decay) >> 8;
                    if (tmp > chan->sustain) {
                        envVol = (u8)tmp;
                    } else {
                        envVol = chan->sustain;
                        if (envVol == 0) {
                            chan->statusFlags = 0;
                            chan = (struct SoundChannel *)((u8 *)chan + SoundChannel_size);
                            if (remaining == 0)
                                break;
                            remaining--;
                            if (remaining == 0)
                                break;
                            continue;
                        }
                        flags = (u8)(flags - 1);
                        chan->statusFlags = flags;
                    }
                } else if (envBits == SOUND_CHANNEL_SF_ENV_ATTACK) {
                    u32 tmp = (u32)envVol + chan->attack;
                    if (tmp > 0xFFu) {
                        tmp = 0xFFu;
                        flags = (u8)(flags - 1);
                        chan->statusFlags = flags;
                    }
                    envVol = (u8)tmp;
                }
            }
        }

        /* _081DD006: store envelope volume and scale by master volume. */
        chan->envelopeVolume = envVol;

        u32 scaled = (u32)envVol * (u32)(si->masterVolume + 1);
        scaled >>= 4;

        chan->envelopeVolumeRight = (u8)(((u32)chan->rightVolume * scaled) >> 8);
        chan->envelopeVolumeLeft = (u8)(((u32)chan->leftVolume * scaled) >> 8);

        /* Loop setup. */
        u32 loopLen = 0;
        const s8 *loopStartPtr = 0;
        if (flags & SOUND_CHANNEL_SF_LOOP) {
            loopLen = chan->wav->size - chan->wav->loopStart;
            loopStartPtr = chan->wav->data + chan->wav->loopStart;
        }

        /* _081DD044: choose mixer path. */
        if (chan->type & (TONEDATA_TYPE_CMP | TONEDATA_TYPE_REV))
            SoundMainRAM_Unk1(si, chan, buffer, samples, loopLen, loopStartPtr);
        else if (chan->type & TONEDATA_TYPE_FIX)
            MixFixed(chan, buffer, samples, loopLen, loopStartPtr);           /* _081DD07C */
        else
            MixPitched(chan, buffer, samples, si->divFreq * chan->frequency,  /* _081DD19C */
                       loopLen, loopStartPtr);

        chan = (struct SoundChannel *)((u8 *)chan + SoundChannel_size);
        if (remaining == 0)
            break;
        remaining--;
        if (remaining == 0)
            break;
    }

    /* _081DD24A: unlock ident and hand the frame to the port hook. */
    si->ident = ID_NUMBER;
    /* the first half is mixed with the right volume: it is the right channel */
    Port_PcmFrame(frameRight, frameLeft, (int)samples);
}
