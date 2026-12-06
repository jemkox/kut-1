/*
 * m4a_seq.c — the m4a sound engine's sequencer (MPlayMain, the ply_* commands,
 * ply_note, m4aSoundVSync...), translated from the decompilation's ARM
 * assembly (m4a_1.s); the C half of the engine is the game's own m4a.c.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), in three
 * parts (the first answer looped); in review: SoundMainBTM zeroes its 64
 * bytes, m4aSoundVSync uses 32-bit DMA words and a 32-bit counter compare,
 * a duplicate draft of the volume / pitch update removed, MidiKeyToFreq's
 * argument order, the seams between the parts, MPlayJumpTableCopy reading
 * every second entry, MPlayMain's track loops visiting one track too many,
 * its command loop reading on while a track waited or after it ended, and
 * ply_voice and ply_note copying single bytes where the assembly copies
 * words (the instrument, the velocity, the envelope).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "global.h"
#include "gba/m4a_internal.h"

/*
 * Translation of m4a_sequencer.s.
 *
 * The jump table is SoundInfo->MPlayJumpTable.  The game may replace slots
 * with C functions, so all command dispatch goes through that table.
 *
 * Helper names from the assembly:
 *   ld_r3_tp_adr_i      -> ld_r3_tp_adr_i
 *   ld_r3_tp_adr_i_unchecked -> ld_r3_tp_adr_i_unchecked
 *   chk_adr_r2          -> chk_adr_r2
 *   ldrb_r3_r2          -> ldrb_r3_r2
 *   call_r3             -> call_r3
 */

static u32 chk_adr_r2(u32 addr)
{
    /*
     * On GBA this rejects BIOS-area reads except the jump-table template.
     * On PC/RISC-V there is no BIOS ROM, so always read the byte.
     */
    return *(const u8 *)(uintptr_t)addr;
}



static u32 ld_r3_tp_adr_i(struct MusicPlayerTrack *track)
{
    u8 *r2 = track->cmdPtr;
    u32 r3 = chk_adr_r2((u32)(uintptr_t)r2);
    track->cmdPtr = (u8 *)(uintptr_t)((u32)(uintptr_t)r2 + 1u);
    return r3;
}

static u32 ld_r3_tp_adr_i_unchecked(struct MusicPlayerTrack *track)
{
    u8 *r2 = track->cmdPtr;
    u32 r3 = *(const u8 *)(uintptr_t)r2;
    track->cmdPtr = (u8 *)(uintptr_t)((u32)(uintptr_t)r2 + 1u);
    return r3;
}

static u32 read_u32_le(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}


/* SoundMainBTM: zero the 64 bytes at the pointer it is given (r0). The
 * header declares it without arguments (it is called through the jump
 * table with one), so the C body has its own name and SoundMainBTM is an
 * alias of it. */
static void Clear64Bytes(void *p)
{
    u32 *w = p;
    for (int i = 0; i < 16; i++)
        w[i] = 0;
}
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattribute-alias"
void SoundMainBTM(void) __attribute__((alias("Clear64Bytes")));
#pragma GCC diagnostic pop

/* RealClearChain */
void RealClearChain(void *x)
{
    struct SoundChannel *chan = (struct SoundChannel *)x;
    struct MusicPlayerTrack *track;
    struct SoundChannel *next;
    struct SoundChannel *prev;

    track = chan->track;
    if (track == NULL)
        return;

    next = (struct SoundChannel *)chan->nextChannelPointer;
    prev = (struct SoundChannel *)chan->prevChannelPointer;

    if (prev == NULL)
        track->chan = next;
    else
        prev->nextChannelPointer = next;

    if (next != NULL)
        next->prevChannelPointer = prev;

    chan->track = NULL;
}

/* ply_fine */
void ply_fine(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    struct SoundChannel *chan;

    (void)mplayInfo;

    chan = track->chan;
    if (chan != NULL)
    {
        do
        {
            if (chan->statusFlags & SOUND_CHANNEL_SF_ON)
                chan->statusFlags |= SOUND_CHANNEL_SF_STOP;

            RealClearChain(chan);
            chan = (struct SoundChannel *)chan->nextChannelPointer;
        } while (chan != NULL);
    }

    track->flags = 0;
}

/* MPlayJumpTableCopy */
void MPlayJumpTableCopy(MPlayFunc *mplayJumpTable)
{
    int i;
    extern void *const gMPlayJumpTableTemplate[];
    void *const *src = gMPlayJumpTableTemplate;

    for (i = 0; i < 0x24; i++)              /* 36 entries; no BIOS to guard against */
        mplayJumpTable[i] = (MPlayFunc)src[i];
}

/* ply_goto */
void ply_goto(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 addr;

    (void)mplayInfo;

    addr = read_u32_le(track->cmdPtr);
    track->cmdPtr = (u8 *)(uintptr_t)addr;
}

/* ply_patt */
void ply_patt(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;

    if (track->patternLevel >= 3)
    {
        ply_fine(mplayInfo, track);
        return;
    }

    track->patternStack[track->patternLevel] =
        (u8 *)(uintptr_t)((u32)(uintptr_t)track->cmdPtr + 4u);
    track->patternLevel++;
    ply_goto(mplayInfo, track);
}

/* ply_pend */
void ply_pend(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    (void)mplayInfo;

    if (track->patternLevel != 0)
    {
        track->patternLevel--;
        track->cmdPtr = track->patternStack[track->patternLevel];
    }
}

/* ply_rept */
void ply_rept(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;
    u32 r12;

    (void)mplayInfo;

    r3 = *(const u8 *)(uintptr_t)track->cmdPtr;
    if (r3 == 0)
    {
        track->cmdPtr = (u8 *)(uintptr_t)((u32)(uintptr_t)track->cmdPtr + 1u);
        ply_goto(mplayInfo, track);
        return;
    }

    r12 = track->repN;
    r3 = r12 + 1u;
    track->repN = (u8)r3;

    r3 = ld_r3_tp_adr_i(track);
    if (r12 >= r3)
    {
        track->repN = 0;
        track->cmdPtr = (u8 *)(uintptr_t)((u32)(uintptr_t)track->cmdPtr + 5u);
        return;
    }

    ply_goto(mplayInfo, track);
}

/* ply_prio */
void ply_prio(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->priority = (u8)r3;
}

/* ply_tempo */
void ply_tempo(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)track;

    r3 = ld_r3_tp_adr_i(track);
    r3 = (r3 << 1) & 0xFFFFu;
    mplayInfo->tempoD = (u16)r3;

    r3 = (r3 * (u32)mplayInfo->tempoU) >> 8;
    mplayInfo->tempoI = (u16)r3;
}

/* ply_keysh */
void ply_keysh(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->keyShift = (s8)r3;
    track->flags |= 0xC;
}

/* ply_voice */
void ply_voice(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;
    u32 r2;
    struct ToneData *tone;

    (void)mplayInfo;

    r3 = *(const u8 *)(uintptr_t)track->cmdPtr;
    track->cmdPtr = (u8 *)(uintptr_t)((u32)(uintptr_t)track->cmdPtr + 1u);

    r2 = r3 * 12u;
    tone = (struct ToneData *)((u8 *)mplayInfo->tone + r2);

    /* three word copies in the assembly: all 12 bytes of the ToneData */
    memcpy(&track->tone, tone, sizeof(struct ToneData));
}

/* ply_vol */
void ply_vol(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->vol = (u8)r3;
    track->flags |= MPT_FLG_VOLCHG;
}

/* ply_pan */
void ply_pan(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->pan = (s8)(r3 - C_V);
    track->flags |= MPT_FLG_VOLCHG;
}

/* ply_bend */
void ply_bend(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->bend = (s8)(r3 - C_V);
    track->flags |= MPT_FLG_PITCHG;
}

/* ply_bendr */
void ply_bendr(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->bendRange = (u8)r3;
    track->flags |= MPT_FLG_PITCHG;
}

/* ply_lfodl */
void ply_lfodl(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->lfoDelay = (u8)r3;
}

/* ply_modt */
void ply_modt(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    if (track->modT != (u8)r3)
    {
        track->modT = (u8)r3;
        track->flags |= (MPT_FLG_VOLCHG | MPT_FLG_PITCHG);
    }
}

/* ply_tune */
void ply_tune(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;

    (void)mplayInfo;

    r3 = ld_r3_tp_adr_i(track);
    track->tune = (s8)(r3 - C_V);
    track->flags |= MPT_FLG_PITCHG;
}

/* ply_port */
void ply_port(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 r3;
    u8 *r2;
    u8 *r0;

    (void)mplayInfo;

    r2 = track->cmdPtr;
    r3 = *(const u8 *)(uintptr_t)r2;
    r2 = (u8 *)(uintptr_t)((u32)(uintptr_t)r2 + 1u);
    track->cmdPtr = r2;

    r0 = (u8 *)(uintptr_t)(REG_SOUND1CNT_L + r3);
    *r0 = (u8)r3;
}

/* m4aSoundVSync */
void m4aSoundVSync(void)
{
    struct SoundInfo *si = SOUND_INFO_PTR;
    vu32 *dma = (vu32 *)REG_ADDR_DMA1;      /* DMA1 at +0, DMA2 at +0xC (3 words each) */

    if (si->ident - ID_NUMBER > 1u)         /* neither ID_NUMBER nor ID_NUMBER + 1 */
        return;

    {
        int count = si->pcmDmaCounter - 1;  /* ldrb, subs: a 32-bit compare */
        si->pcmDmaCounter = count;
        if (count > 0)
            return;
    }
    si->pcmDmaCounter = si->pcmDmaPeriod;

    /* a DMA still in repeat mode: one more 4-word transfer at once */
    if ((dma[2] << 7) & 0x80000000u)
        dma[2] = ((DMA_ENABLE | DMA_START_NOW | DMA_32BIT | DMA_SRC_INC | DMA_DEST_FIXED) << 16) | 4;
    if ((dma[5] << 7) & 0x80000000u)
        dma[5] = ((DMA_ENABLE | DMA_START_NOW | DMA_32BIT | DMA_SRC_INC | DMA_DEST_FIXED) << 16) | 4;

    /* off, then on again in direct-sound FIFO mode */
    ((vu16 *)dma)[5] = DMA_32BIT;
    ((vu16 *)dma)[11] = DMA_32BIT;
    ((vu16 *)dma)[5] = DMA_ENABLE | DMA_START_SPECIAL | DMA_32BIT | DMA_REPEAT;
    ((vu16 *)dma)[11] = DMA_ENABLE | DMA_START_SPECIAL | DMA_32BIT | DMA_REPEAT;
}

/* from m4a.c and m4a_tables.c */
u32 MidiKeyToFreq(struct WaveData *wav, u8 key, u8 fineAdjust);
extern const u8 gClockTable[];

/*
 * part2.c is appended to part1.c.
 *
 * It continues the C translation of the m4a sequencer assembly:
 *   MPlayMain
 *   TrackStop
 *   ChnVolSetAsm
 *
 * The assembly uses r4/r5 implicitly for ChnVolSetAsm.  In C we pass those
 * pointers explicitly, while preserving the same operations.
 */

static void ChnVolSetAsm(struct SoundChannel *chan, struct MusicPlayerTrack *track)
{
    s32 velocity;
    s32 pan;
    s32 rightPanWeight;
    s32 leftPanWeight;
    s32 rightVolume;
    s32 leftVolume;

    velocity = (s32)chan->velocity;
    pan = (s32)(s8)chan->rhythmPan;

    rightPanWeight = 0x80 + pan;
    rightVolume = velocity * rightPanWeight;
    rightVolume *= (s32)track->volMR;
    rightVolume >>= 14;

    if (rightVolume > 0xFF)
        rightVolume = 0xFF;

    chan->rightVolume = (u8)rightVolume;

    leftPanWeight = 0x7F - pan;
    leftVolume = velocity * leftPanWeight;
    leftVolume *= (s32)track->volML;
    leftVolume >>= 14;

    if (leftVolume > 0xFF)
        leftVolume = 0xFF;

    chan->leftVolume = (u8)leftVolume;
}

static void MPlayMainTrackGateTime(struct MusicPlayerTrack *track)
{
    struct SoundChannel *chan;
    u8 statusFlags;
    u8 gateTime;

    chan = track->chan;

    while (chan != NULL)
    {
        statusFlags = chan->statusFlags;

        if (statusFlags & SOUND_CHANNEL_SF_ON)
        {
            gateTime = chan->gateTime;

            if (gateTime != 0)
            {
                gateTime--;
                chan->gateTime = gateTime;

                if (gateTime == 0)
                {
                    statusFlags |= SOUND_CHANNEL_SF_STOP;
                    chan->statusFlags = statusFlags;
                }
            }
        }
        else
        {
            ClearChain(chan);
        }

        chan = (struct SoundChannel *)chan->nextChannelPointer;
    }
}

static void MPlayMainTrackStart(struct MusicPlayerTrack *track)
{
    Clear64byte(track);

    track->flags = MPT_FLG_EXIST;
    track->bendRange = 0x2;
    track->volX = 0x40;
    track->lfoSpeed = 0x16;
    track->tone.type = 0x1;
}

static void MPlayMainTrackCommand(struct MusicPlayerInfo *mplayInfo,
                                  struct MusicPlayerTrack *track,
                                  struct SoundInfo *soundInfo)
{
    u8 command;
    u8 *cmdPtr;
    MPlayFunc commandFunc;
    PlyNoteFunc noteFunc;

    cmdPtr = track->cmdPtr;
    command = *cmdPtr;

    if (command < 0x80)
    {
        command = track->runningStatus;
    }
    else
    {
        cmdPtr++;
        track->cmdPtr = cmdPtr;

        if (command >= 0xBD)
            track->runningStatus = command;
    }

    if (command >= 0xCF)
    {
        noteFunc = soundInfo->plynote;
        noteFunc(command - 0xCF, mplayInfo, track);
        return;
    }

    if (command > 0xB0)
    {
        mplayInfo->cmd = command - 0xB1;
        commandFunc = soundInfo->MPlayJumpTable[command - 0xB1];
        commandFunc(mplayInfo, track);

        if (track->flags == 0)
            return;
    }
    else
    {
        track->wait = gClockTable[command - 0x80];
    }
}

static void MPlayMainTrackWait(struct MusicPlayerTrack *track)
{
    u8 wait;
    u8 lfoSpeed;
    u8 modDepth;
    u8 lfoDelayCounter;
    u8 lfoCounter;
    s32 lfoWave;
    s32 modulated;
    u8 oldModM;
    u8 flags;

    wait = track->wait;

    if (wait == 0)
        return;

    wait--;
    track->wait = wait;

    lfoSpeed = track->lfoSpeed;
    if (lfoSpeed == 0)
        return;

    modDepth = track->mod;
    if (modDepth == 0)
        return;

    lfoDelayCounter = track->lfoDelayC;

    if (lfoDelayCounter != 0)
    {
        lfoDelayCounter--;
        track->lfoDelayC = lfoDelayCounter;
        return;
    }

    lfoCounter = track->lfoSpeedC;
    lfoCounter = (u8)(lfoCounter + lfoSpeed);
    track->lfoSpeedC = lfoCounter;

    if (lfoCounter >= 0x40 && lfoCounter <= 0xBF)
    {
        lfoWave = 0x80 - lfoCounter;
    }
    else
    {
        lfoWave = (s8)lfoCounter;
    }

    modulated = (s32)modDepth * lfoWave;
    modulated >>= 6;

    oldModM = track->modM;

    if (((u8)(oldModM ^ modulated)) == 0)
        return;

    track->modM = (u8)modulated;

    flags = track->flags;

    if (track->modT == 0)
        flags |= MPT_FLG_PITCHG;
    else
        flags |= MPT_FLG_VOLCHG;

    track->flags = flags;
}

static void MPlayMainTrackVolPit(struct MusicPlayerInfo *mplayInfo,
                                 struct MusicPlayerTrack *track,
                                 struct SoundInfo *soundInfo,
                                 struct SoundChannel *chan);

static void MPlayMainTrackVolPitLoop(struct MusicPlayerInfo *mplayInfo,
                                     struct MusicPlayerTrack *track,
                                     struct SoundInfo *soundInfo)
{
    struct SoundChannel *chan;
    u8 trackFlags;

    trackFlags = track->flags;

    if ((trackFlags & MPT_FLG_EXIST) == 0)
        return;

    if ((trackFlags & (MPT_FLG_VOLCHG | MPT_FLG_PITCHG)) == 0)
        return;

    TrkVolPitSet(mplayInfo, track);

    chan = track->chan;

    while (chan != NULL)
    {
        MPlayMainTrackVolPit(mplayInfo, track, soundInfo, chan);
        chan = (struct SoundChannel *)chan->nextChannelPointer;
    }

    track->flags &= 0xF0;
}

static void MPlayMainTrackVolPit(struct MusicPlayerInfo *mplayInfo,
                                 struct MusicPlayerTrack *track,
                                 struct SoundInfo *soundInfo,
                                 struct SoundChannel *chan)
{
    u8 statusFlags;
    u8 cgbType;
    u8 trackFlags;
    u8 key;
    s32 pitchKey;
    u8 pitchModifier;
    u32 frequency;

    statusFlags = chan->statusFlags;

    if ((statusFlags & SOUND_CHANNEL_SF_ON) == 0)
    {
        ClearChain(chan);
        return;
    }

    cgbType = chan->type & TONEDATA_TYPE_CGB;
    trackFlags = track->flags;

    if ((trackFlags & MPT_FLG_VOLCHG) != 0)
    {
        ChnVolSetAsm(chan, track);

        if (cgbType != 0)
            ((struct CgbChannel *)chan)->modify |= CGB_CHANNEL_MO_VOL;
    }

    trackFlags = track->flags;

    if ((trackFlags & MPT_FLG_PITCHG) == 0)
        return;

    key = chan->key;
    pitchKey = key + (s8)track->keyM;

    if (pitchKey < 0)
        pitchKey = 0;

    pitchModifier = track->pitM;

    if (cgbType != 0)
    {
        frequency = soundInfo->MidiKeyToCgbFreq(cgbType, (u8)pitchKey, pitchModifier);
        ((struct CgbChannel *)chan)->frequency = frequency;
        ((struct CgbChannel *)chan)->modify |= CGB_CHANNEL_MO_PIT;
    }
    else
    {
        frequency = MidiKeyToFreq(chan->wav, (u8)pitchKey, pitchModifier);
        chan->frequency = frequency;
    }
}

void MPlayMain(struct MusicPlayerInfo *mplayInfo)
{
    struct SoundInfo *soundInfo;
    u32 existingTrackMask;
    u32 currentTrackBit;
    u32 trackIndex;
    struct MusicPlayerTrack *track;
    u16 tempoCounter;

    if (mplayInfo->ident != ID_NUMBER)
        return;

    mplayInfo->ident = ID_NUMBER + 1u;

    if (mplayInfo->MPlayMainNext != NULL)
        mplayInfo->MPlayMainNext(mplayInfo->musicPlayerNext);

    if ((s32)mplayInfo->status < 0)
        goto done;

    soundInfo = SOUND_INFO_PTR;

    FadeOutBody(mplayInfo);

    if ((s32)mplayInfo->status < 0)
        goto done;

    tempoCounter = (u16)(mplayInfo->tempoC + mplayInfo->tempoI);

    while (1)
    {
        mplayInfo->tempoC = tempoCounter;

        if (tempoCounter >= 150)
        {
            existingTrackMask = 0;
            currentTrackBit = 1;
            track = mplayInfo->tracks;
            trackIndex = mplayInfo->trackCount;

            while (1)
            {
                if ((track->flags & MPT_FLG_EXIST) != 0)
                {
                    currentTrackBit = currentTrackBit;
                    existingTrackMask |= currentTrackBit;

                    MPlayMainTrackGateTime(track);

                    if ((track->flags & MPT_FLG_START) != 0)
                        MPlayMainTrackStart(track);

                    /* _081DD938: read commands while the track has no wait;
                     * a command that ends the track (flags 0) skips the rest;
                     * then the wait counts down once */
                    while (track->wait == 0)
                    {
                        MPlayMainTrackCommand(mplayInfo, track, soundInfo);
                        if (track->flags == 0)
                            break;
                    }
                    if (track->flags != 0)
                        MPlayMainTrackWait(track);
                }

                /* subs r6, 1; ble: exactly trackCount tracks */
                if (--trackIndex == 0)
                    break;

                track = (struct MusicPlayerTrack *)
                    ((u8 *)track + sizeof(struct MusicPlayerTrack));
                currentTrackBit <<= 1;
            }

            mplayInfo->clock++;

            if (existingTrackMask == 0)
            {
                mplayInfo->status = 0x80000000u;
                goto done;
            }

            mplayInfo->status = existingTrackMask;
            tempoCounter = (u16)(tempoCounter - 150);
            continue;
        }

        track = mplayInfo->tracks;
        trackIndex = mplayInfo->trackCount;

        while (1)
        {
            MPlayMainTrackVolPitLoop(mplayInfo, track, soundInfo);

            if (--trackIndex == 0)          /* subs r2, 1; ble */
                break;

            track = (struct MusicPlayerTrack *)
                ((u8 *)track + sizeof(struct MusicPlayerTrack));
        }

        break;
    }

done:
    mplayInfo->ident = ID_NUMBER;
}

void TrackStop(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    struct SoundChannel *chan;
    struct SoundChannel *nextChan;
    u8 cgbType;
    u8 statusFlags;

    (void)mplayInfo;

    if ((track->flags & MPT_FLG_EXIST) == 0)
        return;

    chan = track->chan;

    if (chan == NULL)
    {
        track->chan = NULL;
        return;
    }

    while (chan != NULL)
    {
        statusFlags = chan->statusFlags;

        if (statusFlags != 0)
        {
            cgbType = chan->type & TONEDATA_TYPE_CGB;

            if (cgbType != 0)
                SOUND_INFO_PTR->CgbOscOff(cgbType);

            chan->statusFlags = 0;
        }

        chan->track = NULL;
        nextChan = (struct SoundChannel *)chan->nextChannelPointer;
        chan = nextChan;
    }

    track->chan = NULL;
}
extern const u8 gClockTable[];
extern u32 MidiKeyToFreq(struct WaveData *wav, u8 key, u8 pitM);

static void clear_modM(struct MusicPlayerTrack *track)
{
    u8 modT;

    track->modM = 0;
    track->lfoSpeedC = 0;

    modT = track->modT;
    if (modT != 0)
        track->flags |= MPT_FLG_VOLCHG;
    else
        track->flags |= MPT_FLG_PITCHG;
}

void ply_lfos(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 lfoSpeed;

    (void)mplayInfo;

    lfoSpeed = ld_r3_tp_adr_i_unchecked(track);
    track->lfoSpeed = (u8)lfoSpeed;

    if (lfoSpeed == 0)
        clear_modM(track);
}

void ply_mod(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 modValue;

    (void)mplayInfo;

    modValue = ld_r3_tp_adr_i_unchecked(track);
    track->mod = (u8)modValue;

    if (modValue == 0)
        clear_modM(track);
}

void ply_endtie(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u8 *cmdPtr;
    u8 key;
    u32 activeMask;
    u32 stoppedMask;
    struct SoundChannel *chan;

    (void)mplayInfo;

    cmdPtr = track->cmdPtr;
    key = *cmdPtr;

    if (key < 0x80u)
    {
        track->key = key;
        cmdPtr++;
        track->cmdPtr = cmdPtr;
    }
    else
    {
        key = track->key;
    }

    chan = track->chan;
    if (chan == NULL)
        return;

    activeMask = SOUND_CHANNEL_SF_START | SOUND_CHANNEL_SF_ENV;
    stoppedMask = SOUND_CHANNEL_SF_STOP;

    do
    {
        u8 statusFlags;

        statusFlags = chan->statusFlags;

        if ((statusFlags & activeMask) != 0 && (statusFlags & stoppedMask) == 0)
        {
            if (chan->midiKey == key)
            {
                chan->statusFlags |= SOUND_CHANNEL_SF_STOP;
                return;
            }
        }

        chan = (struct SoundChannel *)chan->nextChannelPointer;
    } while (chan != NULL);
}

static void clear_selected_chain(void *chan)
{
    ClearChain(chan);
}

static void link_selected_channel(struct SoundChannel *chan, struct MusicPlayerTrack *track)
{
    struct SoundChannel *oldHead;

    oldHead = track->chan;

    chan->prevChannelPointer = NULL;
    chan->nextChannelPointer = oldHead;

    if (oldHead != NULL)
        ((struct SoundChannel *)oldHead)->prevChannelPointer = chan;

    track->chan = chan;
    chan->track = track;
}

static void link_selected_cgb_channel(struct CgbChannel *chan, struct MusicPlayerTrack *track)
{
    struct CgbChannel *oldHead;

    oldHead = (struct CgbChannel *)track->chan;

    chan->prevChannelPointer = NULL;
    chan->nextChannelPointer = oldHead;

    if (oldHead != NULL)
        ((struct CgbChannel *)oldHead)->prevChannelPointer = chan;

    track->chan = (struct SoundChannel *)chan;
    chan->track = track;
}

static u32 clamp_priority_sum(struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    u32 priority;

    priority = (u32)track->priority + (u32)mplayInfo->priority;
    if (priority > 0xFFu)
        priority = 0xFFu;

    return priority;
}

static u32 select_cgb_channel_type(struct SoundInfo *si, struct CgbChannel **selected, u32 cgbType, u32 priority, struct MusicPlayerTrack *track)
{
    struct CgbChannel *base;
    struct CgbChannel *candidate;
    u8 statusFlags;
    u8 candidatePriority;
    struct MusicPlayerTrack *candidateTrack;

    base = si->cgbChans;
    if (base == NULL)
        return 0;

    candidate = (struct CgbChannel *)((u8 *)base + (cgbType - 1u) * sizeof(struct CgbChannel));
    statusFlags = candidate->statusFlags;

    if ((statusFlags & SOUND_CHANNEL_SF_ON) == 0)
    {
        *selected = candidate;
        return 1;
    }

    if ((statusFlags & SOUND_CHANNEL_SF_STOP) != 0)
    {
        *selected = candidate;
        return 1;
    }

    candidatePriority = candidate->priority;
    if (candidatePriority < priority)
    {
        *selected = candidate;
        return 1;
    }

    if (candidatePriority > priority)
        return 0;

    candidateTrack = candidate->track;
    if ((u32)(uintptr_t)candidateTrack >= (u32)(uintptr_t)track)
    {
        *selected = candidate;
        return 1;
    }

    return 0;
}

static void consider_direct_candidate(struct SoundChannel *candidate, u32 *found, u32 *bestPriority, struct MusicPlayerTrack **bestTrack, struct SoundChannel **best)
{
    u8 candidatePriority;
    struct MusicPlayerTrack *candidateTrack;

    candidatePriority = candidate->priority;

    if (candidatePriority < *bestPriority)
    {
        *bestPriority = candidatePriority;
        *bestTrack = candidate->track;
        *best = candidate;
    }
    else if (candidatePriority == *bestPriority)
    {
        candidateTrack = candidate->track;

        if ((u32)(uintptr_t)candidateTrack > (u32)(uintptr_t)*bestTrack)
        {
            *bestTrack = candidateTrack;
            *best = candidate;
        }
        else if ((u32)(uintptr_t)candidateTrack < (u32)(uintptr_t)*bestTrack)
        {
            *best = candidate;
        }
    }
}

static void select_direct_channel(struct SoundInfo *si, struct SoundChannel **selected, u32 priority, struct MusicPlayerTrack *track)
{
    struct SoundChannel *base;
    struct SoundChannel *candidate;
    struct SoundChannel *best;
    u32 remaining;
    u32 found;
    u32 bestPriority;
    struct MusicPlayerTrack *bestTrack;
    u8 statusFlags;

    base = si->chans;
    remaining = si->maxChans;
    best = NULL;
    found = 0;
    bestPriority = priority;
    bestTrack = track;

    while (remaining != 0)
    {
        candidate = base;
        statusFlags = candidate->statusFlags;

        if ((statusFlags & SOUND_CHANNEL_SF_ON) == 0)
        {
            *selected = candidate;
            return;
        }

        if ((statusFlags & SOUND_CHANNEL_SF_STOP) != 0)
        {
            if (found == 0)
            {
                found = 1;
                bestPriority = candidate->priority;
                bestTrack = candidate->track;
                best = candidate;
            }
            else
            {
                consider_direct_candidate(candidate, &found, &bestPriority, &bestTrack, &best);
            }
        }
        else
        {
            if (found == 0)
                consider_direct_candidate(candidate, &found, &bestPriority, &bestTrack, &best);
        }

        base = (struct SoundChannel *)((u8 *)base + sizeof(struct SoundChannel));
        remaining--;
    }

    if (best == NULL)
        return;

    *selected = best;
}

static void fill_selected_channel_fields(struct SoundChannel *chan, struct MusicPlayerTrack *track, u32 priority, u32 key, u32 rhythmPan, const struct ToneData *tone)
{
    /* the assembly's word / halfword copies: gateTime and the three bytes
     * after it (the velocity among them), attack..release, and the echo
     * volume with its length */
    memcpy(&chan->gateTime, &track->gateTime, 4);
    chan->priority = (u8)priority;
    chan->key = (u8)key;
    chan->rhythmPan = (u8)rhythmPan;
    chan->type = tone->type;
    chan->wav = tone->wav;
    memcpy(&chan->attack, &tone->attack, 4);
    memcpy(&chan->pseudoEchoVolume, &track->pseudoEchoVolume, 2);
}

static void fill_selected_cgb_channel_fields(struct CgbChannel *chan, struct MusicPlayerTrack *track, u32 priority, u32 key, u32 rhythmPan, const struct ToneData *tone)
{
    /* the assembly's word / halfword copies: gateTime and the three bytes
     * after it (the velocity among them), attack..release, and the echo
     * volume with its length */
    memcpy(&chan->gateTime, &track->gateTime, 4);
    chan->priority = (u8)priority;
    chan->key = (u8)key;
    chan->rhythmPan = (u8)rhythmPan;
    chan->type = tone->type;
    chan->wavePointer = (u32 *)(uintptr_t)tone->wav;
    memcpy(&chan->attack, &tone->attack, 4);
    memcpy(&chan->pseudoEchoVolume, &track->pseudoEchoVolume, 2);
}

static u32 clamp_midi_pitch(struct SoundChannel *chan, struct MusicPlayerTrack *track)
{
    s32 pitch;

    pitch = (s32)(s8)chan->key + (s32)(s8)track->keyM;
    if (pitch < 0)
        pitch = 0;

    return (u32)pitch;
}

void ply_note(u32 note_cmd, struct MusicPlayerInfo *mplayInfo, struct MusicPlayerTrack *track)
{
    struct SoundInfo *si;
    u8 *cmdPtr;
    u8 commandByte;
    u8 velocityByte;
    u8 durationByte;
    u8 toneType;
    u8 key;
    u32 keyIndex;
    const struct ToneData *tone;
    u32 rhythmPan;
    u32 priority;
    u32 cgbType;
    struct SoundChannel *directChan;
    struct CgbChannel *cgbChan;
    u32 pitch;
    u32 frequency;
    u8 flags;

    si = SOUND_INFO_PTR;

    track->gateTime = gClockTable[note_cmd];

    cmdPtr = track->cmdPtr;
    commandByte = *cmdPtr;

    if (commandByte < 0x80u)
    {
        track->key = commandByte;
        cmdPtr++;

        velocityByte = *cmdPtr;
        if (velocityByte < 0x80u)
        {
            track->velocity = velocityByte;
            cmdPtr++;

            durationByte = *cmdPtr;
            if (durationByte < 0x80u)
            {
                track->gateTime += durationByte;
                cmdPtr++;
            }
        }
    }

    track->cmdPtr = cmdPtr;

    rhythmPan = 0;

    tone = &track->tone;
    toneType = tone->type;

    if ((toneType & (TONEDATA_TYPE_RHY | TONEDATA_TYPE_SPL)) != 0)
    {
        key = track->key;

        if ((toneType & TONEDATA_TYPE_SPL) != 0)
        {
            keyIndex = read_u32_le((const u8 *)&track->tone.attack);
            keyIndex = *(const u8 *)(uintptr_t)(keyIndex + key);
        }
        else
        {
            keyIndex = key;
        }

        tone = (const struct ToneData *)((u8 *)track->tone.wav + keyIndex * 12u);

        if ((tone->type & (TONEDATA_TYPE_SPL | TONEDATA_TYPE_RHY)) != 0)
            return;

        if ((toneType & TONEDATA_TYPE_RHY) != 0)
        {
            u8 panSweep;

            panSweep = tone->pan_sweep;
            if ((panSweep & 0x80u) != 0)
                rhythmPan = (panSweep - TONEDATA_P_S_PAN) << 1;
        }

        key = tone->key;
    }
    else
    {
        key = track->key;
    }

    priority = clamp_priority_sum(mplayInfo, track);
    cgbType = tone->type & TONEDATA_TYPE_CGB;

    if (cgbType != 0)
    {
        if (!select_cgb_channel_type(si, &cgbChan, cgbType, priority, track))
            return;

        clear_selected_chain(cgbChan);
        link_selected_cgb_channel(cgbChan, track);

        if (track->lfoDelay != 0)
            clear_modM(track);

        TrkVolPitSet(mplayInfo, track);

        fill_selected_cgb_channel_fields(cgbChan, track, priority, key, rhythmPan, tone);
        ChnVolSetAsm((struct SoundChannel *)cgbChan, track);

        pitch = clamp_midi_pitch((struct SoundChannel *)cgbChan, track);

        cgbChan->length = tone->length;

        if ((tone->pan_sweep & 0x80u) != 0)
            cgbChan->sweep = 0x8;
        else if ((tone->pan_sweep & 0x70u) != 0)
            cgbChan->sweep = 0x8;

        frequency = si->MidiKeyToCgbFreq((u8)cgbType, (u8)pitch, track->pitM);
        cgbChan->frequency = frequency;
        cgbChan->statusFlags = SOUND_CHANNEL_SF_START;

        flags = track->flags;
        track->flags = flags & 0xF0u;
        return;
    }

    directChan = NULL;                  /* stays NULL when no channel can be had */
    select_direct_channel(si, &directChan, priority, track);
    if (directChan == NULL)
        return;

    clear_selected_chain(directChan);
    link_selected_channel(directChan, track);

    if (track->lfoDelay != 0)
        clear_modM(track);

    TrkVolPitSet(mplayInfo, track);

    fill_selected_channel_fields(directChan, track, priority, key, rhythmPan, tone);
    ChnVolSetAsm(directChan, track);

    pitch = clamp_midi_pitch(directChan, track);

    directChan->count = track->unk_3C;
    frequency = MidiKeyToFreq(tone->wav, (u8)pitch, track->pitM);
    directChan->frequency = frequency;
    directChan->statusFlags = SOUND_CHANNEL_SF_START;

    flags = track->flags;
    track->flags = flags & 0xF0u;
}
