/*
    Copyright 2026 michyprima

    This file is part of Maelle.

    Maelle is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
    as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
    version.

    Maelle is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
    warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
    details.

    You should have received a copy of the GNU General Public License along with Maelle. If not, see
    <https://www.gnu.org/licenses/>.
*/

// The GBA BIOS's sound driver: an early version of the MusicPlayer2000 ("m4a") engine games link in themselves, with
// its work area (SoundArea), music players, tracks and channels laid out as the BIOS has them, and the routines it
// keeps pointers to, so games can replace them or call them through SoundGetJumpList. It works as the BIOS's does,
// as checked against it with tests/hlebios, quirks included; the comments note where it differs from m4a's sources.
// One thing differs: compiled C needs more stack than the BIOS's code, about 264 bytes at most against its 196

typedef unsigned int u32;
typedef signed int s32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef signed char s8;
typedef signed short s16;

// Fields by byte offset, as the BIOS reaches them
#define U8(p, o) (*(volatile u8*)((u32)(p) + (o)))
#define S8(p, o) (*(volatile s8*)((u32)(p) + (o)))
#define U16(p, o) (*(volatile u16*)((u32)(p) + (o)))
#define U32(p, o) (*(volatile u32*)((u32)(p) + (o)))
#define REG16(a) (*(volatile u16*)(a))
#define REG8(a) (*(volatile u8*)(a))

#define IDENT 0x68736D53 // "Smsh"
#define AREA (U32(0x3007FF0, 0))
#define PCM_BUFFER 0x630

// Work area (SoundArea)
enum { SI_IDENT = 0, SI_DMA_COUNTER = 4, SI_REVERB = 5, SI_MAX_CHANS = 6, SI_MASTER_VOLUME = 7, SI_FREQ = 8,
    SI_DMA_PERIOD = 11, SI_SAMPLES = 16, SI_PCM_FREQ = 20, SI_DIV_FREQ = 24, SI_CGB_CHANS = 28, SI_FUNC = 32,
    SI_INTP = 36, SI_CGB_SOUND = 40, SI_CGB_OSC_OFF = 44, SI_CGB_FREQ = 48, SI_JUMP_TABLE = 52, SI_PLYNOTE = 56,
    SI_EXT_VOL_PIT = 60, SI_CHANS = 80, SI_PCM = 848 };

// Channel (0x40 bytes)
enum { CH_STATUS = 0, CH_TYPE = 1, CH_RIGHT = 2, CH_LEFT = 3, CH_ATTACK = 4, CH_DECAY = 5, CH_SUSTAIN = 6,
    CH_RELEASE = 7, CH_KEY = 8, CH_ENV = 9, CH_ENV_RIGHT = 10, CH_ENV_LEFT = 11, CH_ECHO_VOLUME = 12,
    CH_ECHO_LENGTH = 13, CH_GATE = 16, CH_MIDI_KEY = 17, CH_VELOCITY = 18, CH_PRIORITY = 19, CH_COUNT = 24,
    CH_FINE = 28, CH_FREQ = 32, CH_WAV = 36, CH_POINTER = 40, CH_TRACK = 44, CH_PREV = 48, CH_NEXT = 52 };

// Music player
enum { MP_SONG = 0, MP_STATUS = 4, MP_TRACK_COUNT = 8, MP_PRIORITY = 9, MP_CMD = 10, MP_TEMPO_D = 28,
    MP_TEMPO_U = 30, MP_TEMPO_I = 32, MP_TEMPO_C = 34, MP_FADE_OI = 36, MP_FADE_OC = 38, MP_FADE_OV = 40,
    MP_TRACKS = 44, MP_TONE = 48, MP_IDENT = 52, MP_FUNC = 56, MP_INTP = 60 };

// Track (0x50 bytes)
enum { TR_FLAGS = 0, TR_WAIT = 1, TR_PATTERN_LEVEL = 2, TR_REPEAT = 3, TR_GATE = 4, TR_KEY = 5, TR_VELOCITY = 6,
    TR_RUNNING = 7, TR_KEY_M = 8, TR_PIT_M = 9, TR_KEY_SHIFT = 10, TR_KEY_SHIFT_X = 11, TR_TUNE = 12, TR_PIT_X = 13,
    TR_BEND = 14, TR_BEND_RANGE = 15, TR_VOL_MR = 16, TR_VOL_ML = 17, TR_VOL = 18, TR_VOL_X = 19, TR_PAN = 20,
    TR_PAN_X = 21, TR_MOD_M = 22, TR_MOD = 23, TR_MOD_T = 24, TR_LFO_SPEED = 25, TR_LFO_SPEED_C = 26,
    TR_LFO_DELAY = 27, TR_LFO_DELAY_C = 28, TR_PRIORITY = 29, TR_ECHO = 30, TR_CHAN = 32, TR_TONE = 36,
    TR_CMD = 64, TR_PATTERN_STACK = 68 };

static inline u32 load32(u32 address) {
    // A word load as the BIOS does it, rotated when the address isn't aligned, which LDM (that GCC may pick) isn't
    u32 value;
    asm volatile("ldr %0, [%1]" : "=l"(value) : "l"(address));
    return value;
}

typedef u32 (*Function)(u32, u32, u32);
#define CALL(f, a, b, c) (((Function)(f))((u32)(a), (u32)(b), (u32)(c)))

u32 callWithR11(u32 function, u32 argument, u32 r11);
void mplayMain(u32 mplay);
void soundMain(void);
void dummy(void);
extern const u32 jumpTable[36];

// Durations for the wait and note commands, in ticks
static const u8 clockTable[49] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
    23, 24, 28, 30, 32, 36, 40, 42, 44, 48, 52, 54, 56, 60, 64, 66, 68, 72, 76, 78, 80, 84, 88, 90, 92, 96 };

// Samples per frame for each 4-bit rate index; the BIOS reads around its 12-entry table for 0 and 13-15
static const u16 samplesTable[16] = { 61857, 96, 132, 176, 224, 264, 304, 352, 448, 528, 608, 672, 704, 65535,
    65535, 31 };

static void clearWords(u32 address, u32 words) {
    for (u32 i = 0; i < words; i++)
        U32(address, i * 4) = 0;
}

static u32 checked(u32 address, u32 value) {
    // What the BIOS lets sequence data read: nothing below its jump table or between its end and on-board WRAM
    if (address >> 25) return value;
    if (address < (u32)jumpTable) return 0;
    return (address >> 14) ? 0 : value;
}

static u32 readByte(u32 track) {
    u32 pointer = U32(track, TR_CMD);
    U32(track, TR_CMD) = pointer + 1;
    return checked(pointer, U8(pointer, 0));
}

u32 midiKey2Freq(u32 wav, s32 key, u32 fine) {
    // As SWI 0x1F, see HleBios::swiMidiKey2Freq
    static const u32 steps[12] = { 0x80000000, 0x879C7C97, 0x8FACD61E, 0x9837F052, 0xA14517CC, 0xAADC0848, 0xB504F334,
        0xBFC886BB, 0xCB2FF52A, 0xD744FCCB, 0xE411F03A, 0xF1A1BF39 };
    fine <<= 24;
    if (key > 178) {
        key = 178;
        fine = 0xFF000000;
    }
    u32 low = steps[(u32)key % 12] >> ((14 - (u32)key / 12) & 31);
    u32 high = steps[(u32)(key + 1) % 12] >> ((14 - (u32)(key + 1) / 12) & 31);
    u32 freq = low + (u32)(((unsigned long long)(high - low) * fine) >> 32);
    return (u32)(((unsigned long long)U32(wav, 4) * freq) >> 32);
}

void clear64(u32 address) {
    clearWords(address, 16);
}

void clearChain(u32 chan) {
    // Take a channel out of its track's list
    u32 track = U32(chan, CH_TRACK);
    if (!track) return;
    u32 next = U32(chan, CH_NEXT), prev = U32(chan, CH_PREV);
    if (prev) U32(prev, CH_NEXT) = next;
    else U32(track, TR_CHAN) = next;
    if (next) U32(next, CH_PREV) = prev;
    U32(chan, CH_TRACK) = 0;
}

void trackStop(u32 mplay, u32 track) {
    // Stop every channel a track has, turning off the CGB ones through the work area's routine
    if (!(U8(track, TR_FLAGS) & 0x80)) return;
    u32 chan = U32(track, TR_CHAN);
    for (; chan; chan = U32(chan, CH_NEXT)) {
        if (!U8(chan, CH_STATUS)) continue;
        if (U8(chan, CH_TYPE) & 7)
            CALL(U32(AREA, SI_CGB_OSC_OFF), U8(chan, CH_TYPE) & 7, 0, 0);
        U8(chan, CH_STATUS) = 0;
        U32(chan, CH_TRACK) = 0;
    }
    U32(track, TR_CHAN) = 0;
}

void trkVolPitSet(u32 mplay, u32 track) {
    // Work out a track's volumes and pitch from what the commands set
    u32 flags = U8(track, TR_FLAGS);
    if (flags & 1) {
        u32 volume = (U8(track, TR_VOL) * U8(track, TR_VOL_X)) >> 5;
        u32 modT = U8(track, TR_MOD_T);
        if (modT == 1) volume += S8(track, TR_MOD_M);
        s32 pan = S8(track, TR_PAN) * 2 + S8(track, TR_PAN_X);
        if (modT == 2) pan += S8(track, TR_MOD_M);
        if (pan < -128) pan = -128;
        else if (pan > 127) pan = 127;
        U8(track, TR_VOL_MR) = (u8)(((u32)(pan + 128) * volume) >> 8);
        U8(track, TR_VOL_ML) = (u8)(((u32)(127 - pan) * volume) >> 8);
    }
    if (flags & 4) {
        s32 pitch = S8(track, TR_BEND) * U8(track, TR_BEND_RANGE) * 4 + S8(track, TR_TUNE) * 4 +
            S8(track, TR_KEY_SHIFT) * 256 + S8(track, TR_KEY_SHIFT_X) * 256 + U8(track, TR_PIT_X);
        if (U8(track, TR_MOD_T) == 0) pitch += S8(track, TR_MOD_M) * 16;
        U8(track, TR_KEY_M) = pitch >> 8;
        U8(track, TR_PIT_M) = pitch;
    }
    CALL(U32(AREA, SI_EXT_VOL_PIT), mplay, track, 0);
    U8(track, TR_FLAGS) &= ~5;
}

void fadeOutBody(u32 mplay) {
    // Lower the volume of every track a step every few frames, stopping them all when it's gone
    if (!U16(mplay, MP_FADE_OI)) return;
    if (--U16(mplay, MP_FADE_OC)) return;
    U16(mplay, MP_FADE_OV) -= 16;
    u32 count = U8(mplay, MP_TRACK_COUNT), track = U32(mplay, MP_TRACKS);
    if ((s16)U16(mplay, MP_FADE_OV) <= 0) {
        for (; (s32)count > 0; count--, track += 0x50) {
            trackStop(mplay, track);
            U8(track, TR_FLAGS) = 0;
        }
        return;
    }
    U16(mplay, MP_FADE_OC) = U16(mplay, MP_FADE_OI);
    for (; (s32)count > 0; count--, track += 0x50) {
        if (U8(track, TR_FLAGS) & 0x80) {
            U8(track, TR_VOL_X) = U16(mplay, MP_FADE_OV) >> 2;
            U8(track, TR_FLAGS) |= 3;
        }
    }
}

// The sequence commands, called through the jump table with the player and the track

void plyFine(u32 mplay, u32 track) {
    // End the track, releasing its notes
    for (u32 chan = U32(track, TR_CHAN); chan; chan = U32(chan, CH_NEXT)) {
        if (U8(chan, CH_STATUS) & 0xC7) U8(chan, CH_STATUS) |= 0x40;
        clearChain(chan);
    }
    U8(track, TR_FLAGS) = 0;
}

static void jumpTo(u32 track) {
    // Go to the address at the command pointer; only its first byte is checked
    u32 pointer = U32(track, TR_CMD);
    u32 address = (U8(pointer, 3) << 24) | (U8(pointer, 2) << 16) | (U8(pointer, 1) << 8);
    U32(track, TR_CMD) = address | checked(pointer, U8(pointer, 0));
}

void plyGoto(u32 mplay, u32 track) {
    jumpTo(track);
}

void plyPatt(u32 mplay, u32 track) {
    // Call a pattern, up to 3 deep
    u32 level = U8(track, TR_PATTERN_LEVEL);
    if (level >= 3) {
        plyFine(mplay, track);
        return;
    }
    U32(track, TR_PATTERN_STACK + level * 4) = U32(track, TR_CMD) + 4;
    U8(track, TR_PATTERN_LEVEL) = level + 1;
    jumpTo(track);
}

void plyPend(u32 mplay, u32 track) {
    u32 level = U8(track, TR_PATTERN_LEVEL);
    if (!level) return;
    U8(track, TR_PATTERN_LEVEL) = --level;
    U32(track, TR_CMD) = U32(track, TR_PATTERN_STACK + level * 4);
}

void plyRept(u32 mplay, u32 track) {
    // Repeat a count of times, or forever with 0
    u32 pointer = U32(track, TR_CMD);
    if (!U8(pointer, 0)) {
        U32(track, TR_CMD) = pointer + 1;
        jumpTo(track);
        return;
    }
    u32 count = U8(track, TR_REPEAT) + 1; // Compared before it's cut to 8 bits
    U8(track, TR_REPEAT) = count;
    if (count < readByte(track)) {
        jumpTo(track);
        return;
    }
    U8(track, TR_REPEAT) = 0;
    U32(track, TR_CMD) = pointer + 5;
}

void plyPrio(u32 mplay, u32 track) { U8(track, TR_PRIORITY) = readByte(track); }

void plyTempo(u32 mplay, u32 track) {
    u32 tempo = readByte(track) << 1;
    U16(mplay, MP_TEMPO_D) = tempo;
    U16(mplay, MP_TEMPO_I) = (tempo * U16(mplay, MP_TEMPO_U)) >> 8;
}

void plyKeysh(u32 mplay, u32 track) {
    U8(track, TR_KEY_SHIFT) = readByte(track);
    U8(track, TR_FLAGS) |= 12;
}

void plyVoice(u32 mplay, u32 track) {
    // Copy an instrument from the player's voice group; the BIOS checks each word by the instrument's address
    u32 pointer = U32(track, TR_CMD);
    u32 index = U8(pointer, 0);
    U32(track, TR_CMD) = pointer + 1;
    u32 tone = U32(mplay, MP_TONE) + index * 12;
    U32(track, TR_TONE) = checked(tone, U32(tone, 0));
    U32(track, TR_TONE + 4) = checked(tone, U32(tone, 4));
    U32(track, TR_TONE + 8) = checked(tone, U32(tone, 8));
}

void plyVol(u32 mplay, u32 track) {
    U8(track, TR_VOL) = readByte(track);
    U8(track, TR_FLAGS) |= 3;
}

void plyPan(u32 mplay, u32 track) {
    U8(track, TR_PAN) = readByte(track) - 64;
    U8(track, TR_FLAGS) |= 3;
}

void plyBend(u32 mplay, u32 track) {
    U8(track, TR_BEND) = readByte(track) - 64;
    U8(track, TR_FLAGS) |= 12;
}

void plyBendr(u32 mplay, u32 track) {
    U8(track, TR_BEND_RANGE) = readByte(track);
    U8(track, TR_FLAGS) |= 12;
}

void plyLfos(u32 mplay, u32 track) {
    u32 value = readByte(track);
    U8(track, TR_LFO_SPEED) = value;
    if (!(value & 0xFF)) U8(track, TR_MOD_M) = 0;
}

void plyLfodl(u32 mplay, u32 track) { U8(track, TR_LFO_DELAY) = readByte(track); }

void plyMod(u32 mplay, u32 track) {
    u32 value = readByte(track);
    U8(track, TR_MOD) = value;
    if (!(value & 0xFF)) U8(track, TR_MOD_M) = 0;
}

void plyModt(u32 mplay, u32 track) {
    u32 value = readByte(track);
    if (U8(track, TR_MOD_T) != value) {
        U8(track, TR_MOD_T) = value;
        U8(track, TR_FLAGS) |= 15;
    }
}

void plyTune(u32 mplay, u32 track) {
    U8(track, TR_TUNE) = readByte(track) - 64;
    U8(track, TR_FLAGS) |= 12;
}

void plyPort(u32 mplay, u32 track) {
    // Write a sound register; its number isn't checked, its value is
    u32 pointer = U32(track, TR_CMD);
    u32 reg = U8(pointer, 0);
    U32(track, TR_CMD) = pointer + 2;
    REG8(0x4000060 + reg) = checked(pointer + 1, U8(pointer, 1));
}

void plyEndtie(u32 mplay, u32 track) {
    // Release the tied note with the given key, or the last one
    u32 pointer = U32(track, TR_CMD), key = U8(pointer, 0);
    if (key < 0x80) {
        U8(track, TR_KEY) = key;
        U32(track, TR_CMD) = pointer + 1;
    }
    else {
        key = U8(track, TR_KEY);
    }
    for (u32 chan = U32(track, TR_CHAN); chan; chan = U32(chan, CH_NEXT)) {
        if ((U8(chan, CH_STATUS) & 0x83) && U8(chan, CH_MIDI_KEY) == key) {
            U8(chan, CH_STATUS) |= 0x40;
            return;
        }
    }
}

void plyNote(u32 note, u32 mplay, u32 track) {
    // Start a note: read its key, velocity and extra length, pick the instrument and a channel for it, and set the
    // channel up
    u32 si = AREA;
    U8(track, TR_GATE) = clockTable[note];
    u32 pointer = U32(track, TR_CMD), value = U8(pointer, 0);
    if (value < 0x80) {
        U8(track, TR_KEY) = value;
        value = U8(++pointer, 0);
        if (value < 0x80) {
            U8(track, TR_VELOCITY) = value;
            value = U8(++pointer, 0);
            if (value < 0x80) {
                U8(track, TR_GATE) += value;
                pointer++;
            }
        }
        U32(track, TR_CMD) = pointer;
    }

    // A multi-sample or drum instrument picks one from its group, by the key split table or by the key itself
    u32 tone, key, type = U8(track, TR_TONE);
    if (type & 0xC0) {
        key = U8(track, TR_KEY);
        u32 index = (type & 0x40) ? U8(U32(track, TR_TONE + 8) + key, 0) : key;
        tone = U32(track, TR_TONE + 4) + index * 12;
        if (U8(tone, 0) & 0xC0) return;
        if (type & 0x80) {
            u32 panSweep = U8(tone, 3);
            if (panSweep & 0x80) {
                U8(track, TR_PAN_X) = (panSweep - 0xC0) << 1;
                U8(track, TR_FLAGS) |= 3;
            }
            key = U8(tone, 1);
        }
    }
    else {
        tone = track + TR_TONE;
        key = U8(track, TR_KEY);
    }

    u32 priority = U8(track, TR_PRIORITY) + U8(mplay, MP_PRIORITY);
    if (priority > 255) priority = 255;
    u32 cgb = U8(tone, 0) & 7, chan;
    if (cgb) {
        // A CGB channel can be taken if it's free, releasing, or has no higher priority and isn't from a later track
        chan = U32(si, SI_CGB_CHANS);
        if (!chan) return;
        chan += (cgb - 1) * 0x40;
        u32 status = U8(chan, CH_STATUS);
        if ((status & 0xC7) && !(status & 0x40)) {
            u32 other = U8(chan, CH_PRIORITY);
            if (other > priority) return;
            if (other == priority && U32(chan, CH_TRACK) < track) return;
        }
    }
    else {
        // A PCM channel: the first free one, else a releasing one, else the lowest priority, preferring the channel
        // from the latest track and the last one found
        u32 best = priority, bestTrack = track, releasing = 0, found = 0;
        u32 count = U8(si, SI_MAX_CHANS);
        chan = si + SI_CHANS;
        do {
            u32 status = U8(chan, CH_STATUS);
            if (!(status & 0xC7)) {
                found = chan;
                goto take;
            }
            if (status & 0x40) {
                if (!releasing) {
                    releasing = 1;
                    best = U8(chan, CH_PRIORITY);
                    bestTrack = U32(chan, CH_TRACK);
                    found = chan;
                    goto next;
                }
            }
            else if (releasing) {
                goto next;
            }
            u32 other = U8(chan, CH_PRIORITY);
            if (other < best) {
                best = other;
                bestTrack = U32(chan, CH_TRACK);
                found = chan;
            }
            else if (other == best) {
                u32 otherTrack = U32(chan, CH_TRACK);
                if (otherTrack > bestTrack) {
                    bestTrack = otherTrack;
                    found = chan;
                }
                else if (otherTrack == bestTrack) {
                    found = chan;
                }
            }
        next:
            chan += 0x40;
        } while ((s32)--count > 0);
        if (!found) return;
    take:
        chan = found;
    }

    clearChain(chan);
    U32(chan, CH_PREV) = 0;
    u32 first = U32(track, TR_CHAN);
    U32(chan, CH_NEXT) = first;
    if (first) U32(first, CH_PREV) = chan;
    U32(track, TR_CHAN) = chan;
    U32(chan, CH_TRACK) = track;
    U8(track, TR_LFO_DELAY_C) = U8(track, TR_LFO_DELAY);
    if (U8(track, TR_LFO_DELAY)) {
        U8(track, TR_LFO_SPEED_C) = 0;
        U8(track, TR_MOD_M) = 0;
    }
    trkVolPitSet(mplay, track);
    U32(chan, CH_GATE) = U32(track, TR_GATE);
    U8(chan, CH_PRIORITY) = priority;
    U8(chan, CH_KEY) = key;
    U8(chan, CH_TYPE) = U8(tone, 0);
    u32 wav = U32(tone, 4);
    U32(chan, CH_WAV) = wav;
    U32(chan, CH_ATTACK) = U32(tone, 8);
    U16(chan, CH_ECHO_VOLUME) = U16(track, TR_ECHO);
    u32 velocity = U8(chan, CH_VELOCITY);
    U8(chan, CH_RIGHT) = (U8(track, TR_VOL_MR) * velocity) >> 7;
    U8(chan, CH_LEFT) = (U8(track, TR_VOL_ML) * velocity) >> 7;
    s32 pitchKey = U8(chan, CH_KEY) + S8(track, TR_KEY_M);
    if (pitchKey < 0) pitchKey = 0;
    if (cgb) {
        U8(chan, 30) = U8(tone, 2);
        if (!(U8(tone, 3) & 0x80)) U8(chan, 31) = U8(tone, 3);
        U32(chan, CH_FREQ) = CALL(U32(si, SI_CGB_FREQ), cgb, pitchKey, U8(track, TR_PIT_M));
    }
    else {
        U32(chan, CH_FREQ) = midiKey2Freq(wav, pitchKey, U8(track, TR_PIT_M));
    }
    U8(chan, CH_STATUS) = 0x80;
    U8(track, TR_FLAGS) &= 0xF0;
}

void mplayMainBody(u32 mplay, u32 r11) {
    // A player's frame, called from SoundDriverMain: run the commands as often as the tempo says, then update
    // volumes and pitches; r11 is what the BIOS has in it, which it stores as the status if no track is playing
    if (U32(mplay, MP_IDENT) != IDENT) return;
    U32(mplay, MP_IDENT) = IDENT + 1;
    if (U32(mplay, MP_FUNC))
        CALL(U32(mplay, MP_FUNC), U32(mplay, MP_INTP), 0, 0);
    if ((s32)U32(mplay, MP_STATUS) < 0) goto end;
    u32 si = AREA;
    fadeOutBody(mplay);
    u32 tempo = (U16(mplay, MP_TEMPO_C) + U16(mplay, MP_TEMPO_I)) & 0xFFFF;
    while (1) {
        U16(mplay, MP_TEMPO_C) = tempo;
        if ((tempo & 0xFFFF) < 150) break;

        u32 count = U8(mplay, MP_TRACK_COUNT), track = U32(mplay, MP_TRACKS), bit = 1, active = 0, any = 0;
        do {
            if (!(U8(track, TR_FLAGS) & 0x80)) goto nextTrack;
            active |= bit;
            any = 1;
            for (u32 chan = U32(track, TR_CHAN); chan; chan = U32(chan, CH_NEXT)) {
                u32 status = U8(chan, CH_STATUS);
                if (!(status & 0xC7)) {
                    clearChain(chan);
                    continue;
                }
                u32 gate = U8(chan, CH_GATE);
                if (gate && !(U8(chan, CH_GATE) = gate - 1))
                    U8(chan, CH_STATUS) = status | 0x40;
            }
            if (U8(track, TR_FLAGS) & 0x40) {
                clear64(track);
                U8(track, TR_FLAGS) = 0x80;
                U8(track, TR_BEND_RANGE) = 2;
                U8(track, TR_VOL_X) = 64;
                U8(track, TR_LFO_SPEED) = 22;
                U8(track, TR_TONE) = 1;
            }
            while (!U8(track, TR_WAIT)) {
                u32 pointer = U32(track, TR_CMD), cmd = U8(pointer, 0);
                if (cmd < 0x80) {
                    cmd = U8(track, TR_RUNNING);
                }
                else {
                    U32(track, TR_CMD) = pointer + 1;
                    if (cmd >= 0xBD) U8(track, TR_RUNNING) = cmd;
                }
                if (cmd >= 0xCF) {
                    CALL(U32(si, SI_PLYNOTE), cmd - 0xCF, mplay, track);
                }
                else if (cmd > 0xB0) {
                    U8(mplay, MP_CMD) = cmd - 0xB1;
                    CALL(U32(U32(si, SI_JUMP_TABLE), (cmd - 0xB1) * 4), mplay, track, 0);
                    if (!U8(track, TR_FLAGS)) goto nextTrack;
                }
                else {
                    U8(track, TR_WAIT) = clockTable[cmd - 0x80];
                }
            }
            U8(track, TR_WAIT)--;

            // The LFO, when it has a speed and depth and its delay is over
            u32 speed = U8(track, TR_LFO_SPEED);
            if (!speed || !U8(track, TR_MOD)) goto nextTrack;
            if (U8(track, TR_LFO_DELAY_C)) {
                U8(track, TR_LFO_DELAY_C)--;
                goto nextTrack;
            }
            u32 sum = U8(track, TR_LFO_SPEED_C) + speed;
            U8(track, TR_LFO_SPEED_C) = sum;
            s32 wave = ((sum - 64) & 0x80) ? (s8)sum : (s32)(128 - sum);
            s32 mod = (U8(track, TR_MOD) * wave) >> 6;
            if ((U8(track, TR_MOD_M) ^ mod) & 0xFF) {
                U8(track, TR_MOD_M) = mod;
                U8(track, TR_FLAGS) |= U8(track, TR_MOD_T) ? 3 : 12;
            }
        nextTrack:
            track += 0x50;
            bit <<= 1;
        } while ((s32)--count > 0);

        if (!any) active = r11;
        if (!active) {
            U32(mplay, MP_STATUS) = 0x80000000;
            goto end;
        }
        U32(mplay, MP_STATUS) = active;
        tempo = (U16(mplay, MP_TEMPO_C) - 150) & 0xFFFF;
    }

    // Volumes and pitches of the tracks that changed, passed on to their channels
    u32 count = U8(mplay, MP_TRACK_COUNT), track = U32(mplay, MP_TRACKS);
    do {
        u32 flags = U8(track, TR_FLAGS);
        if (!(flags & 0x80) || !(flags & 15)) goto next;
        trkVolPitSet(mplay, track);
        for (u32 chan = U32(track, TR_CHAN); chan; chan = U32(chan, CH_NEXT)) {
            if (!(U8(chan, CH_STATUS) & 0xC7)) {
                clearChain(chan);
                continue;
            }
            u32 cgb = U8(chan, CH_TYPE) & 7, changed = U8(track, TR_FLAGS);
            if (changed & 3) {
                u32 velocity = U8(chan, CH_VELOCITY);
                U8(chan, CH_RIGHT) = (U8(track, TR_VOL_MR) * velocity) >> 7;
                U8(chan, CH_LEFT) = (U8(track, TR_VOL_ML) * velocity) >> 7;
                if (cgb) U8(chan, 29) |= 1;
            }
            if (changed & 12) {
                s32 key = U8(chan, CH_KEY) + S8(track, TR_KEY_M);
                if (key < 0) key = 0;
                if (cgb) {
                    U32(chan, CH_FREQ) = CALL(U32(si, SI_CGB_FREQ), cgb, key, U8(track, TR_PIT_M));
                    U8(chan, 29) |= 2;
                }
                else {
                    U32(chan, CH_FREQ) = midiKey2Freq(U32(chan, CH_WAV), key, U8(track, TR_PIT_M));
                }
            }
        }
        U8(track, TR_FLAGS) &= 0xF0;
    next:
        track += 0x50;
    } while ((s32)--count > 0);
end:
    U32(mplay, MP_IDENT) = IDENT;
}

// SWI functions

void soundMainBody(u32 r11) {
    // SWI 0x1C: the frame's work, after the players: reverb or clearing of the half of the buffer the DMAs will play
    // next, then each channel's envelope and its samples mixed in
    u32 si = AREA;
    if (U32(si, SI_IDENT) != IDENT) return;
    U32(si, SI_IDENT) = IDENT + 1;
    if (U32(si, SI_FUNC))
        callWithR11(U32(si, SI_FUNC), U32(si, SI_INTP), r11);
    CALL(U32(si, SI_CGB_SOUND), si, 0, 0);

    u32 samples = U32(si, SI_SAMPLES), buffer = si + SI_PCM;
    u32 counter = U8(si, SI_DMA_COUNTER);
    if (counter > 1)
        buffer += (U8(si, SI_DMA_PERIOD) - (counter - 1)) * samples;
    u32 reverb = U8(si, SI_REVERB);
    if (reverb) {
        // Each sample becomes the sum of both channels' samples here and a frame on, scaled by the reverb amount
        u32 other = (counter == 2) ? si + SI_PCM : buffer + samples, position = buffer;
        s32 left = samples;
        do {
            s32 sum = S8(position, PCM_BUFFER) + S8(position, 0) + S8(other, PCM_BUFFER) + S8(other, 0);
            other++;
            s32 value = (sum * (s32)reverb) >> 9;
            if (value & 0x80) value++;
            U8(position, PCM_BUFFER) = value;
            U8(position, 0) = value;
            position++;
        } while (--left > 0);
    }
    else {
        u32 right = buffer, left = buffer + PCM_BUFFER, words = samples >> 3;
        if (samples & 4) {
            U32(right, 0) = 0, right += 4;
            U32(left, 0) = 0, left += 4;
        }
        words >>= 1;
        if (samples & 8) {
            for (int i = 0; i < 2; i++) {
                U32(right, 0) = 0, right += 4;
                U32(left, 0) = 0, left += 4;
            }
        }
        do {
            for (int i = 0; i < 4; i++) {
                U32(right, 0) = 0, right += 4;
                U32(left, 0) = 0, left += 4;
            }
        } while ((s32)--words > 0);
    }

    u32 pcmFreq = U32(si, SI_PCM_FREQ), divFreq = U32(si, SI_DIV_FREQ);
    u32 count = U8(si, SI_MAX_CHANS), chan = si + SI_CHANS;
    do {
        u32 wav = U32(chan, CH_WAV), status = U8(chan, CH_STATUS), env;
        if (!(status & 0xC7)) goto next;
        if (status & 0x80) {
            // Starting: the attack begins from silence at the start of the wave
            if (status & 0x40) goto stop;
            status = 3;
            U8(chan, CH_STATUS) = status;
            U32(chan, CH_POINTER) = wav + 16;
            U32(chan, CH_COUNT) = U32(wav, 12);
            env = 0;
            U8(chan, CH_ENV) = 0;
            U32(chan, CH_FINE) = 0;
            if (U8(wav, 3) & 0xC0) {
                status |= 0x10;
                U8(chan, CH_STATUS) = status;
            }
            goto attack;
        }
        env = U8(chan, CH_ENV);
        if (status & 4) {
            // The pseudo-echo after the release, until its length runs out
            u32 length = U8(chan, CH_ECHO_LENGTH);
            U8(chan, CH_ECHO_LENGTH) = length - 1;
            if ((u8)(length - 1) != 0 && length != 0) goto store;
            goto stop;
        }
        if (status & 0x40) {
            env = (env * U8(chan, CH_RELEASE)) >> 8;
            if (env > U8(chan, CH_ECHO_VOLUME)) goto store;
        echo:
            env = U8(chan, CH_ECHO_VOLUME);
            if (!env) goto stop;
            status |= 4;
            U8(chan, CH_STATUS) = status;
            goto store;
        }
        if ((status & 3) == 2) {
            env = (env * U8(chan, CH_DECAY)) >> 8;
            if (env > U8(chan, CH_SUSTAIN)) goto store;
            env = U8(chan, CH_SUSTAIN);
            if (!env) goto echo;
            status--;
            U8(chan, CH_STATUS) = status;
            goto store;
        }
        if ((status & 3) != 3) goto store;
    attack:
        env += U8(chan, CH_ATTACK);
        if (env >= 255) {
            env = 255;
            status--;
            U8(chan, CH_STATUS) = status;
        }
    store:
        U8(chan, CH_ENV) = env;
        env = ((U8(si, SI_MASTER_VOLUME) + 1) * (env & 0xFF)) >> 4;
        U8(chan, CH_ENV_RIGHT) = (U8(chan, CH_RIGHT) * env) >> 8;
        U8(chan, CH_ENV_LEFT) = (U8(chan, CH_LEFT) * env) >> 8;
        {
            // The ARM mixer: samples into the right half of the buffer and, a buffer on, the left
            u32 loopStart = 0, loopLength = status & 0x10;
            if (loopLength) {
                loopStart = wav + 16 + U32(wav, 8);
                loopLength = U32(wav, 12) - U32(wav, 8);
            }
            s32 right = U8(chan, CH_ENV_RIGHT), left = U8(chan, CH_ENV_LEFT);
            u32 out = buffer, remaining = U32(chan, CH_COUNT), pointer = U32(chan, CH_POINTER);
            s32 toMix = samples;
            if (U8(chan, CH_TYPE) & 8) {
                // A fixed rate, one sample per output sample
                do {
                    s32 sample = *(s8*)pointer++;
                    U8(out, PCM_BUFFER) += (sample * left) >> 8;
                    U8(out, 0) += (sample * right) >> 8;
                    out++;
                    if (!--remaining) {
                        remaining = loopLength;
                        if (!remaining) {
                            U8(chan, CH_STATUS) = 0;
                            goto next;
                        }
                        pointer = loopStart;
                    }
                } while (--toMix > 0);
            }
            else {
                // Interpolated between samples, the position advanced by the frequency in output-rate steps
                u32 fine = U32(chan, CH_FINE), step = U32(chan, CH_FREQ);
                while (1) {
                    while (fine >= pcmFreq * 4) {
                        if ((s32)remaining <= 4) goto single;
                        remaining -= 4;
                        pointer += 4;
                        fine -= pcmFreq * 4;
                    }
                    if (fine >= pcmFreq * 2) {
                        if ((s32)remaining <= 2) goto single;
                        remaining -= 2;
                        pointer += 2;
                        fine -= pcmFreq * 2;
                    }
                    if (fine < pcmFreq) goto mix;
                single:
                    do {
                        if (!--remaining) {
                            remaining = loopLength;
                            if (!remaining) {
                                U8(chan, CH_STATUS) = 0;
                                goto next;
                            }
                            pointer = loopStart;
                        }
                        else {
                            pointer++;
                        }
                        fine -= pcmFreq;
                    } while (fine >= pcmFreq);
                mix:
                    do {
                        s32 first = *(s8*)pointer, second = *(s8*)(pointer + 1);
                        s32 sample = first + ((s32)((u32)((second - first) * (s32)fine) * divFreq) >> 23);
                        U8(out, PCM_BUFFER) += (sample * left) >> 8;
                        U8(out, 0) += (sample * right) >> 8;
                        out++;
                        fine += step;
                        if (!--toMix) {
                            U32(chan, CH_FINE) = fine;
                            goto mixed;
                        }
                    } while (fine < pcmFreq);
                }
            }
        mixed:
            U32(chan, CH_COUNT) = remaining;
            U32(chan, CH_POINTER) = pointer;
        }
        goto next;
    stop:
        U8(chan, CH_STATUS) = 0;
    next:
        chan += 0x40;
    } while ((s32)--count > 0);
    U32(si, SI_IDENT) = IDENT;
}

void sampleFreqSet(u32 freq) {
    // Set the output rate from its 4-bit index: samples per frame, the DMA period over the buffer, the rate itself,
    // the timer that clocks it, started at the start of a V-blank
    u32 si = AREA;
    freq = (freq & 0xF0000) >> 16;
    U8(si, SI_FREQ) = freq;
    u32 samples = samplesTable[freq];
    U32(si, SI_SAMPLES) = samples;
    U8(si, SI_DMA_PERIOD) = 0x630 / (s32)samples;
    s32 pcmFreq = (s32)(0x91D1B * samples + 5000) / 10000;
    U32(si, SI_PCM_FREQ) = pcmFreq;
    if (!pcmFreq) pcmFreq = 1; // Only for the rate indices the BIOS has no table entry for
    U32(si, SI_DIV_FREQ) = (0x1000000 / pcmFreq + 1) >> 1;
    REG16(0x4000102) = 0;
    REG16(0x4000100) = 0x10000 - 0x44940 / pcmFreq;
    REG16(0x40000C6) = 0xB600; // SoundDriverVSyncOn
    REG16(0x40000D2) = 0xB600;
    while (REG8(0x4000006) == 159);
    while (REG8(0x4000006) != 159);
    REG16(0x4000102) = 0x80;
}

void soundDriverInit(u32 si) {
    // SWI 0x1A: the sound registers and DMAs to the FIFOs, then the work area cleared and given its defaults
    REG16(0x40000C6) = 0;
    REG16(0x40000D2) = 0;
    REG16(0x4000084) = 0x8F;
    REG16(0x4000082) = 0xA90E;
    REG8(0x4000089) = (REG8(0x4000089) & 0x3F) | 0x40;
    U32(0x40000BC, 0) = si + SI_PCM;
    U32(0x40000C0, 0) = 0x40000A0;
    U32(0x40000C8, 0) = si + SI_PCM + PCM_BUFFER;
    U32(0x40000CC, 0) = 0x40000A4;
    U32(0x3007FF0, 0) = si;
    clearWords(si, 0x3EC);
    U8(si, SI_MAX_CHANS) = 8;
    U8(si, SI_MASTER_VOLUME) = 15;
    U32(si, SI_PLYNOTE) = (u32)plyNote;
    U32(si, SI_CGB_SOUND) = (u32)dummy;
    U32(si, SI_CGB_OSC_OFF) = (u32)dummy;
    U32(si, SI_CGB_FREQ) = (u32)dummy;
    U32(si, SI_EXT_VOL_PIT) = (u32)dummy;
    U32(si, SI_JUMP_TABLE) = (u32)jumpTable;
    sampleFreqSet(0x40000);
    U32(si, SI_IDENT) = IDENT;
}

static void vsyncOff(void) {
    // Stop the DMAs and silence the buffer, unless the driver is busy past being in a call already
    u32 si = AREA, ident = U32(si, SI_IDENT);
    if (ident < IDENT || ident > IDENT + 1) return;
    U32(si, SI_IDENT) = ident + 1;
    REG16(0x40000C6) = 0;
    REG16(0x40000D2) = 0;
    U8(si, SI_DMA_COUNTER) = 0;
    clearWords(si + SI_PCM, 0x318);
    U32(si, SI_IDENT) -= 1;
}

void soundDriverMode(u32 mode) {
    // SWI 0x1B: reverb, channel count, master volume, D/A bits and rate, each only if given
    u32 si = AREA;
    if (U32(si, SI_IDENT) != IDENT) return;
    U32(si, SI_IDENT) = IDENT + 1;
    if (mode & 0xFF)
        U8(si, SI_REVERB) = mode & 0x7F;
    if (mode & 0xF00) {
        U8(si, SI_MAX_CHANS) = (mode >> 8) & 0xF;
        for (int i = 0; i < 12; i++)
            U8(si, SI_CHANS + i * 0x40) = 0;
    }
    if (mode & 0xF000)
        U8(si, SI_MASTER_VOLUME) = (mode >> 12) & 0xF;
    if (mode & 0xB00000)
        REG8(0x4000089) = ((mode & 0x300000) >> 14) | (REG8(0x4000089) & 0x3F);
    if (mode & 0xF0000) {
        vsyncOff();
        sampleFreqSet(mode & 0xF0000);
    }
    U32(si, SI_IDENT) = IDENT;
}

void soundDriverVSync(void) {
    // SWI 0x1D: restart the DMAs at the start of the buffer when its frames are used up
    u32 si = AREA;
    if (U32(si, SI_IDENT) != IDENT) return;
    s32 counter = U8(si, SI_DMA_COUNTER) - 1;
    U8(si, SI_DMA_COUNTER) = counter;
    if (counter > 0) return;
    U8(si, SI_DMA_COUNTER) = U8(si, SI_DMA_PERIOD);
    REG16(0x40000C6) = 0;
    REG16(0x40000D2) = 0;
    REG16(0x40000C6) = 0xB600;
    REG16(0x40000D2) = 0xB600;
}

void soundChannelClear(void) {
    // SWI 0x1E: stop every PCM channel and turn off the CGB ones; the BIOS then clears the status of the byte after
    // the four CGB channels rather than theirs
    u32 si = AREA;
    if (U32(si, SI_IDENT) != IDENT) return;
    U32(si, SI_IDENT) = IDENT + 1;
    for (int i = 0; i < 12; i++)
        U8(si, SI_CHANS + i * 0x40) = 0;
    u32 cgb = U32(si, SI_CGB_CHANS);
    if (cgb) {
        for (u32 i = 1; i <= 4; i++) {
            CALL(U32(si, SI_CGB_OSC_OFF), i, 0, 0);
            cgb += 0x40;
        }
        U8(cgb, 0) = 0;
    }
    U32(si, SI_IDENT) = IDENT;
}

void soundDriverVSyncOff(void) { vsyncOff(); } // SWI 0x28

void soundDriverVSyncOn(void) {
    // SWI 0x29
    REG16(0x40000C6) = 0xB600;
    REG16(0x40000D2) = 0xB600;
}

void mplayOpen(u32 mplay, u32 tracks, s32 count) {
    // SWI 0x20: set a player up with its tracks, at most 16, and chain it to the work area's players
    if (count < 1) return;
    if (count > 16) count = 16;
    clear64(mplay);
    U32(mplay, MP_TRACKS) = tracks;
    U8(mplay, MP_TRACK_COUNT) = count;
    U32(mplay, MP_STATUS) = 0x80000000;
    for (; count > 0; count--, tracks += 0x50)
        U8(tracks, TR_FLAGS) = 0;
    u32 si = AREA;
    if (U32(si, SI_IDENT) != IDENT) return;
    U32(si, SI_IDENT) = IDENT + 1;
    if (U32(si, SI_FUNC)) {
        U32(mplay, MP_FUNC) = U32(si, SI_FUNC);
        U32(mplay, MP_INTP) = U32(si, SI_INTP);
        U32(si, SI_FUNC) = 0;
    }
    U32(si, SI_INTP) = mplay;
    U32(si, SI_FUNC) = (u32)mplayMain;
    U32(si, SI_IDENT) = IDENT;
    U32(mplay, MP_IDENT) = IDENT;
}

void mplayStart(u32 mplay, u32 song) {
    // SWI 0x21: start a song, its tracks on the player's, the rest stopped, with its reverb if it sets one
    if (U32(mplay, MP_IDENT) != IDENT) return;
    U32(mplay, MP_IDENT) = IDENT + 1;
    U32(mplay, MP_STATUS) = 0;
    U32(mplay, MP_SONG) = song;
    U32(mplay, MP_TONE) = load32(song + 4);
    U8(mplay, MP_PRIORITY) = U8(song, 2);
    U16(mplay, MP_TEMPO_D) = 150;
    U16(mplay, MP_TEMPO_I) = 150;
    U16(mplay, MP_TEMPO_U) = 0x100;
    U16(mplay, MP_TEMPO_C) = 0;
    U16(mplay, MP_FADE_OI) = 0;
    u32 track = U32(mplay, MP_TRACKS);
    s32 i = 0;
    for (; i < U8(song, 0) && i < U8(mplay, MP_TRACK_COUNT); i++, track += 0x50) {
        trackStop(mplay, track);
        U8(track, TR_FLAGS) = 0xC0;
        U32(track, TR_CMD) = load32(song + 8 + i * 4);
    }
    for (; i < U8(mplay, MP_TRACK_COUNT); i++, track += 0x50) {
        trackStop(mplay, track);
        U8(track, TR_FLAGS) = 0;
    }
    if (U8(song, 3) & 0x80)
        soundDriverMode(U8(song, 3));
    U32(mplay, MP_IDENT) = IDENT;
}

void mplayStop(u32 mplay) {
    // SWI 0x22: pause, stopping every track's notes
    if (U32(mplay, MP_IDENT) != IDENT) return;
    U32(mplay, MP_IDENT) = IDENT + 1;
    U32(mplay, MP_STATUS) |= 0x80000000;
    u32 track = U32(mplay, MP_TRACKS);
    for (s32 count = U8(mplay, MP_TRACK_COUNT); count > 0; count--, track += 0x50)
        trackStop(mplay, track);
    U32(mplay, MP_IDENT) = IDENT;
}

void mplayContinue(u32 mplay) {
    // SWI 0x23
    if (U32(mplay, MP_IDENT) != IDENT) return;
    U32(mplay, MP_IDENT) = IDENT;
    U32(mplay, MP_STATUS) &= 0x7FFFFFFF;
}

void mplayFadeOut(u32 mplay, u32 speed) {
    // SWI 0x24
    if (U32(mplay, MP_IDENT) != IDENT) return;
    U16(mplay, MP_FADE_OC) = speed;
    U16(mplay, MP_FADE_OI) = speed;
    U16(mplay, MP_FADE_OV) = 0x100;
    U32(mplay, MP_IDENT) = IDENT;
}

void soundGetJumpList(u32 *out) {
    // SWI 0x2A
    for (int i = 0; i < 36; i++)
        out[i] = jumpTable[i];
}

// The routines games can reach through SoundGetJumpList, in the BIOS's order
const u32 jumpTable[36] = { (u32)plyFine, (u32)plyGoto, (u32)plyPatt, (u32)plyPend, (u32)plyRept, (u32)plyFine,
    (u32)plyFine, (u32)plyFine, (u32)plyFine, (u32)plyPrio, (u32)plyTempo, (u32)plyKeysh, (u32)plyVoice, (u32)plyVol,
    (u32)plyPan, (u32)plyBend, (u32)plyBendr, (u32)plyLfos, (u32)plyLfodl, (u32)plyMod, (u32)plyModt, (u32)plyFine,
    (u32)plyFine, (u32)plyTune, (u32)plyFine, (u32)plyFine, (u32)plyFine, (u32)plyPort, (u32)plyFine,
    (u32)plyEndtie, (u32)sampleFreqSet, (u32)trackStop, (u32)fadeOutBody, (u32)trkVolPitSet, (u32)clearChain,
    (u32)clear64 };
