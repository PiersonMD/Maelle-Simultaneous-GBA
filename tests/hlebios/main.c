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

// GBA BIOS test ROM: calls BIOS functions with set inputs and keeps what they give and change, so a run with the
// real BIOS and one with the HLE BIOS can be compared (see compare.sh). Everything lives at fixed addresses, since
// RegisterRamReset and SoftReset clear memory under the program

typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define REG8(a) (*(volatile u8*)(a))
#define REG16(a) (*(volatile u16*)(a))
#define REG32(a) (*(volatile u32*)(a))

// The state that carries across SoftReset, and the results, which compare.sh reads, both in the last 16KB of on-board
// WRAM that swiCall keeps safe from RegisterRamReset
struct State { u32 magic, phase, count; };
struct Case { u32 swi; const unsigned char *data; u32 size; };
#include "data.h"
#define STATE ((volatile struct State*)0x203FFC0)
#define RESULTS ((volatile u32*)0x203C000)
#define MAX_RESULTS 0xE00 // Up to 0x203F800, under the stack
#define MAGIC 0x54534554
#define DONE 0x600DF00D

#include "screen.h"
#include "expected.h"

// The tag flashcarts look for to give the ROM SRAM, where the results are saved
__attribute__((used, aligned(4))) static const char sramTag[] = "SRAM_V113";

void swiCall(u32 number, u32 *regs, int keep);
void irqHandler(void), cgbSound(void), cgbOscOff(void), cgbFreq(void);
void banked(u32 mode, u32 *out);
extern char ramStub[], ramStubEnd[];

static void put(u32 value) {
    if (STATE->count < MAX_RESULTS)
        RESULTS[STATE->count++] = value;
}

// Marks where each group of results starts, for compare.sh and the screen: 0x5EC70000 plus the group's number
#define SECTION(n) put(0x5EC70000 | (n))

static void call(u32 number, u32 *r, u32 r0, u32 r1, u32 r2, u32 r3, int keep) {
    // Run a SWI with r0-r3 given and the other registers set to values that show if they change
    for (int i = 0; i < 13; i++)
        r[i] = 0xA5A50000 + i * 0x1111;
    r[0] = r0, r[1] = r1, r[2] = r2, r[3] = r3;
    swiCall(number, r, keep);
}

static void putCall(u32 number, u32 r0, u32 r1, u32 r2, u32 r3) {
    // Keep every register a SWI gives back, and the CPSR
    u32 r[14];
    call(number, r, r0, r1, r2, r3, 0);
    for (int i = 0; i < 14; i++)
        put(r[i]);
}

static u32 hash(u32 h, u32 value) {
    return (h ^ value) * 0x01000193 + (h >> 7);
}

static u32 hashMemory(u32 start, u32 size) {
    u32 h = 0;
    for (u32 i = 0; i < size; i += 4)
        h = hash(h, REG32(start + i));
    return h;
}

static void testMidiKey2Freq(void) {
    // A wave with each of a few frequencies, every key from 0 to 200 and a few above, and fine adjustments over the range;
    // every r0, r1 and r3 goes into a hash per wave frequency, with some calls kept whole
    static const u32 freqs[] = { 0x00000000, 0x00D17000, 0x3C000000, 0xFFFFFFFF };
    static const u32 fines[] = { 0x00, 0x01, 0x80, 0xFF, 0x1FF };
    static const u32 keys[] = { 178, 179, 180, 255, 0x1FF, 0x7FFFFFFF };
    for (int f = 0; f < 4; f++) {
        REG32(0x2030004) = freqs[f];
        u32 h = 0;
        for (u32 key = 0; key <= 200; key++) {
            for (int n = 0; n < 5; n++) {
                u32 r[14];
                call(0x1F, r, 0x2030000, key, fines[n], 0, 0);
                h = hash(hash(hash(h, r[0]), r[1]), r[3]);
            }
        }
        for (int k = 0; k < 6; k++) {
            u32 r[14];
            call(0x1F, r, 0x2030000, keys[k], 0x40, 0, 0);
            h = hash(hash(hash(h, r[0]), r[1]), r[3]);
        }
        put(h);
    }
    REG32(0x2030004) = 0x00D17000;
    putCall(0x1F, 0x2030000, 60, 0x80, 0);
    putCall(0x1F, 0x2030000, 200, 0, 0);
}

static void setPatterns(void) {
    // Give registers and memory values that show what RegisterRamReset clears or sets
    for (u32 a = 0x4000008; a < 0x4000056; a += 2)
        REG16(a) = 0x1234 + a;
    REG16(0x4000000) = 0x0140; // DISPCNT
    REG16(0x4000004) = 0x0008; // DISPSTAT
    static const u32 dmaAddresses[] = { 0x40000B0, 0x40000B4, 0x40000BC, 0x40000C0, 0x40000C8, 0x40000CC, 0x40000D4,
        0x40000D8 }; // Sources and destinations, without starting any DMA
    for (int i = 0; i < 8; i++)
        REG32(dmaAddresses[i]) = 0x02001000 + i * 0x10;
    for (u32 a = 0x4000100; a < 0x4000110; a += 4)
        REG16(a) = 0xF000 + a; // Timer reloads, not started
    REG16(0x4000132) = 0x4013; // KEYCNT
    REG16(0x4000084) = 0x0080; // SOUNDCNT_X
    REG16(0x4000080) = 0xFF77; // SOUNDCNT_L
    REG16(0x4000082) = 0x0B0F; // SOUNDCNT_H
    REG16(0x4000088) = 0xC2AA; // SOUNDBIAS
    REG16(0x4000062) = 0xF0C3; // SOUND1CNT_H
    REG16(0x4000068) = 0xA0C1; // SOUND2CNT_L
    REG16(0x4000070) = 0x0040; // SOUND3CNT_L
    for (u32 a = 0x4000090; a < 0x40000A0; a += 4)
        REG32(a) = 0x76543210 + a;
    REG16(0x4000134) = 0x0000; // RCNT
    REG16(0x4000200) = 0x0001; // IE
    REG16(0x4000204) = 0x4317; // WAITCNT
    for (u32 i = 0; i < 0x1000; i += 4) REG32(0x2000000 + i) = 0xEEEE0000 + i;
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x3005000 + i) = 0x33330000 + i;
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x5000000 + i) = 0x55550000 + i;
    for (u32 i = 0; i < 0x800; i += 4) REG32(0x6000000 + i) = 0x66660000 + i;
    for (u32 i = 0; i < 0x800; i += 4) REG32(0x6017800 + i) = 0x66770000 + i;
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x7000000 + i) = 0x77770000 + i;
}

static void putState(void) {
    // The I/O registers RegisterRamReset touches that can be read back, two to a word, and hashes of memory; write-only
    // and unused ones read as open bus on a GBA, so they're left out. DISPSTAT's flags depend on how long things took,
    // and IF on whether a V-blank has happened yet, so those are left out too
    static const u16 readable[] = { 0x000, 0x004, 0x008, 0x00A, 0x00C, 0x00E, 0x048, 0x04A, 0x050, 0x052, 0x060, 0x062,
        0x064, 0x068, 0x06C, 0x070, 0x072, 0x074, 0x078, 0x07C, 0x080, 0x082, 0x084, 0x088, 0x090, 0x092, 0x094, 0x096,
        0x098, 0x09A, 0x09C, 0x09E, 0x0BA, 0x0C6, 0x0D2, 0x0DE, 0x102, 0x106, 0x10A, 0x10E,
        0x128, 0x12A, 0x132, 0x134, 0x140, 0x200, 0x204, 0x208 }; // Timer counters depend on timing, so only controls
    for (u32 i = 0; i < sizeof(readable) / sizeof(readable[0]); i += 2) {
        u32 low = REG16(0x4000000 + readable[i]), high = REG16(0x4000000 + readable[i + 1]);
        if (readable[i + 1] == 0x004) high &= ~7;
        put(low | (high << 16));
    }
    put(hashMemory(0x2000000, 0x1000));
    put(hashMemory(0x3005000, 0x400));
    put(hashMemory(0x5000000, 0x400));
    put(hashMemory(0x6000000, 0x800));
    put(hashMemory(0x6017800, 0x800));
    put(hashMemory(0x7000000, 0x400));
}

static void testRegisterRamReset(void) {
    // Each flag on its own, none, and the three register flags together; on-board WRAM's flag keeps the results safe
    static const u32 flags[] = { 0x00, 0x80, 0x20, 0x40, 0x04, 0x08, 0x10, 0x02, 0x01, 0xE0 };
    for (int i = 0; i < 10; i++) {
        setPatterns();
        u32 r[14];
        call(0x01, r, flags[i], 0, 0, 0, flags[i] & 1);
        for (int j = 0; j < 14; j++)
            put(r[j]);
        putState();
    }
}


// Every other BIOS function, a group at a time: each call's registers go into the group's hash, and some calls are
// kept whole; whatever they write is hashed too
static u32 hashCall(u32 h, u32 number, u32 r0, u32 r1, u32 r2, u32 r3) {
    u32 r[14];
    call(number, r, r0, r1, r2, r3, 0);
    for (int i = 0; i < 14; i++) h = hash(h, r[i]);
    return h;
}

static void testMath(void) {
    static const int nums[] = { 100, -100, 7, -7, 0, 1, -1, 0x7FFFFFFF, (int)0x80000000, 12345678, -87654321, 3, 65536 };
    static const int dens[] = { 7, -7, 1, -1, 3, 100, 0x10000, (int)0x80000000, 0x7FFFFFFF };
    u32 h = 0, h2 = 0;
    for (int i = 0; i < 13; i++) {
        for (int j = 0; j < 9; j++) {
            h = hashCall(h, 0x06, nums[i], dens[j], 0, 0); // Div
            h2 = hashCall(h2, 0x07, dens[j], nums[i], 0, 0); // DivArm
        }
    }
    put(h), put(h2);
    putCall(0x06, -100, 7, 0, 0);
    putCall(0x07, 7, -100, 0, 0);
    static const u32 roots[] = { 0, 1, 2, 3, 4, 15, 16, 17, 255, 256, 65535, 65536, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF,
        123456789, 0xFFFE0001 };
    h = 0;
    for (int i = 0; i < 17; i++) h = hashCall(h, 0x08, roots[i], 0, 0, 0); // Sqrt
    put(h);
    putCall(0x08, 123456789, 0, 0, 0);
    h = 0;
    for (int t = -0x4000; t <= 0x4000; t += 0x123) h = hashCall(h, 0x09, t, 0, 0, 0); // ArcTan
    put(h);
    putCall(0x09, 0x2000, 0, 0, 0);
    static const int coords[] = { 0, 1, -1, 0x4000, -0x4000, 100, -100, 0x7FFF, 12345, -54321 };
    h = 0;
    for (int i = 0; i < 10; i++)
        for (int j = 0; j < 10; j++) h = hashCall(h, 0x0A, coords[i], coords[j], 0, 0); // ArcTan2
    put(h);
    putCall(0x0A, 100, -100, 0, 0);
}

static void testCopy(void) {
    // CpuSet and CpuFastSet: halfwords and words, copies and fills, odd counts and addresses, and a source in the
    // BIOS, which it won't read
    static const struct { u32 number, src, dst, control; } copies[] = {
        { 0x0B, 0x2030000, 0x2031000, 7 }, { 0x0B, 0x2030000, 0x2031000, 0x04000005 }, { 0x0B, 0x2030000, 0x2031000, 0x01000009 },
        { 0x0B, 0x2030000, 0x2031000, 0x05000003 }, { 0x0B, 0x2030001, 0x2031003, 6 }, { 0x0B, 0x2030002, 0x2031000, 0x04000004 },
        { 0x0B, 0x00000100, 0x2031000, 0x04000004 }, { 0x0B, 0x2030000, 0x2031000, 0 }, { 0x0B, 0x2030000, 0x2031000, 0x001FFFFF & 0x100 },
        { 0x0C, 0x2030000, 0x2031000, 8 }, { 0x0C, 0x2030000, 0x2031000, 5 }, { 0x0C, 0x2030000, 0x2031000, 0x01000003 },
        { 0x0C, 0x2030004, 0x2031002, 16 }, { 0x0C, 0x00000100, 0x2031000, 8 }, { 0x0C, 0x2030000, 0x2031000, 0 },
    };
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x2030000 + i) = 0x01020304 * (i + 1);
    for (int c = 0; c < 15; c++) {
        for (u32 i = 0; i < 0x400; i += 4) REG32(0x2031000 + i) = 0xCCCCCCCC;
        u32 h = hashCall(0, copies[c].number, copies[c].src, copies[c].dst, copies[c].control, 0);
        put(hash(h, hashMemory(0x2031000, 0x400)));
    }
}

static void testAffine(void) {
    // BgAffineSet with 20-byte sources and 16-byte results, ObjAffineSet with 8-byte sources and both strides
    static const short params[][4] = { { 0x100, 0x100, 0, 0 }, { 0x180, 0x80, 0x2000, 0 }, { -0x100, 0x200, 0x8000, 0 },
        { 0x40, 0x400, 0xC123, 0 }, { 0x7FFF, -0x8000, 0x4567, 0 } };
    for (int i = 0; i < 5; i++) {
        u32 s = 0x2030000 + i * 20;
        REG32(s) = 0x10000 * (i + 3) + 0x1234; REG32(s + 4) = -0x20000 * i + 0x777;
        REG16(s + 8) = 120 - i * 7; REG16(s + 10) = 80 + i * 3;
        REG16(s + 12) = params[i][0]; REG16(s + 14) = params[i][1]; REG16(s + 16) = params[i][2]; REG16(s + 18) = 0xABCD;
        u32 o = 0x2030200 + i * 8;
        REG16(o) = params[i][0]; REG16(o + 2) = params[i][1]; REG16(o + 4) = params[i][2]; REG16(o + 6) = 0xABCD;
    }
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x2031000 + i) = 0xCCCCCCCC;
    u32 h = hashCall(0, 0x0E, 0x2030000, 0x2031000, 5, 0); // BgAffineSet
    put(hash(h, hashMemory(0x2031000, 0x100)));
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x2031000 + i) = 0xCCCCCCCC;
    h = hashCall(0, 0x0F, 0x2030200, 0x2031000, 5, 2); // ObjAffineSet, packed
    put(hash(h, hashMemory(0x2031000, 0x100)));
    for (u32 i = 0; i < 0x400; i += 4) REG32(0x2031000 + i) = 0xCCCCCCCC;
    h = hashCall(0, 0x0F, 0x2030200, 0x2031000, 5, 8); // ObjAffineSet, into OAM-like slots
    put(hash(h, hashMemory(0x2031000, 0x100)));
}

static void testUnpack(void) {
    // BitUnPack over every pair of widths, with and without the offset for zero units
    static const u8 srcWidths[] = { 1, 2, 4, 8 }, dstWidths[] = { 1, 2, 4, 8, 16, 32 };
    static const u8 source[16] = { 0x00, 0x1B, 0xE4, 0xFF, 0x80, 0x01, 0x55, 0xAA, 0x0F, 0xF0, 0x33, 0xCC, 0x00, 0x00, 0x7E, 0x81 };
    for (int i = 0; i < 16; i++) REG8(0x2030000 + i) = source[i];
    u32 h = 0;
    for (int s = 0; s < 4; s++) {
        for (int d = 0; d < 6; d++) {
            if (dstWidths[d] < srcWidths[s]) continue;
            for (int z = 0; z < 2; z++) {
                REG16(0x2030100) = 16; REG8(0x2030102) = srcWidths[s]; REG8(0x2030103) = dstWidths[d];
                REG32(0x2030104) = 3 | (z << 31);
                for (u32 i = 0; i < 0x400; i += 4) REG32(0x2031000 + i) = 0xCCCCCCCC;
                h = hashCall(h, 0x10, 0x2030000, 0x2031000, 0x2030100, 0);
                h = hash(h, hashMemory(0x2031000, 0x200));
            }
        }
    }
    put(h);
}

static void testDecompress(void) {
    // Each decompressor on its data, writing bytes to on-board WRAM or halfwords to VRAM
    static const unsigned char *const lz[] = { DATA_LZ }, *const rl[] = { DATA_RL }, *const huff[] = { DATA_HUFF };
    static const unsigned char *const diff8[] = { DATA_DIFF8 }, *const diff16[] = { DATA_DIFF16 };
    struct { u32 number; const unsigned char *data; u32 dst; } jobs[] = {
        { 0x11, lz[0], 0x2031000 }, { 0x11, lz[1], 0x2031000 }, { 0x11, lz[2], 0x2031000 }, { 0x12, lz[0], 0x6010000 },
        { 0x12, lz[1], 0x6010000 }, { 0x12, lz[2], 0x6010000 }, { 0x13, huff[0], 0x2031000 }, { 0x13, huff[1], 0x2031000 },
        { 0x13, huff[2], 0x2031000 }, { 0x14, rl[0], 0x2031000 }, { 0x14, rl[1], 0x2031000 }, { 0x15, rl[0], 0x6010000 },
        { 0x15, rl[1], 0x6010000 }, { 0x16, diff8[0], 0x2031000 }, { 0x17, diff8[0], 0x6010000 }, { 0x18, diff16[0], 0x2031000 },
        { 0x11, (const unsigned char*)0x100, 0x2031000 }, // From the BIOS, which it won't read
    };
    for (int j = 0; j < 17; j++) {
        for (u32 i = 0; i < 0x200; i += 4) REG32(jobs[j].dst + i) = 0xCCCCCCCC;
        u32 h = hashCall(0, jobs[j].number, (u32)jobs[j].data, jobs[j].dst, 0, 0);
        put(hash(h, hashMemory(jobs[j].dst, 0x200)));
    }
}

static void testSoundBias(void) {
    // SoundBias steps the level to 0 or 0x200 and keeps the resolution bits
    u32 r[14];
    REG16(0x4000088) = 0xC155;
    call(0x19, r, 1, 0, 0, 0, 0);
    put(REG16(0x4000088));
    call(0x19, r, 0, 0, 0, 0, 0);
    put(REG16(0x4000088));
    put(r[0]), put(r[1]), put(r[2]), put(r[3]);
}

static void testHalt(void) {
    // CustomHalt with 0 halts until V-blank's request, with IME off
    REG16(0x4000208) = 0;
    REG16(0x4000004) = 0x0008;
    REG16(0x4000200) = 0x0001;
    while (REG16(0x4000006) != 100);
    REG16(0x4000202) = 0xFFFF;
    putCall(0x27, 0, 0, 0, 0);
    put(REG16(0x4000006) >= 160); // Woken by the V-blank; how far into it depends on timing
    REG16(0x4000200) = 0;
    REG16(0x4000004) = 0;
    REG16(0x4000202) = 0xFFFF;
}


// The sound driver: a work area, a music player with four tracks and a song that uses every command, and waves and
// instruments for it, all in on-board WRAM; each frame's mixing buffer, channels, player and tracks are kept as hashes,
// leaving out what holds BIOS addresses, which differ between the BIOSes
#define AREA 0x2010000
#define PLAYER 0x2011000
#define TRACKS 0x2011100
#define SONG 0x2012000
#define WAVES 0x2013000
#define VOICES 0x2014000

#define emitAt (*(u8 **)0x2015000) // The ROM has no RAM for variables, so the song builder's position lives here
static void emit(u32 value) { *emitAt++ = value; }
static void emit32(u32 value) { for (int i = 0; i < 4; i++) emit(value >> (i * 8)); }

static u32 makeWave(u32 address, u32 size, int loop, u32 loopStart, u32 freq, int shape) {
    // A wave header, then its samples: a triangle, or noise from a fixed seed
    REG16(address) = 0;
    REG16(address + 2) = loop ? 0x4000 : 0;
    REG32(address + 4) = freq;
    REG32(address + 8) = loopStart;
    REG32(address + 12) = size;
    u32 seed = 0x1234567;
    for (u32 i = 0; i <= size; i++) {
        int v;
        if (shape == 0) v = (int)((i * 8) & 0xFF) - 128;
        else { seed = seed * 1103515245 + 12345; v = (int)((seed >> 16) & 0xFF) - 128; }
        REG8(address + 16 + i) = (i == size && !loop) ? 0 : v;
    }
    return address;
}

static void makeTone(u32 address, u32 type, u32 key, u32 length, u32 panSweep, u32 wav, u32 adsr) {
    REG8(address) = type; REG8(address + 1) = key; REG8(address + 2) = length; REG8(address + 3) = panSweep;
    REG32(address + 4) = wav;
    REG32(address + 8) = adsr;
}

static u32 hashArea(void) {
    // The work area's header without the routine pointers, its channels and the whole mixing buffer
    u32 h = 0;
    for (u32 o = 0; o < 0x50; o += 4)
        if (o != 0x20 && (o < 0x28 || o > 0x3C)) h = hash(h, REG32(AREA + o));
    return h;
}

static void putFrame(void) {
    put(hash(hashArea(), hash(hashMemory(0x2016000, 0x100), hashMemory(0x2017000, 8))));
    put(hashMemory(AREA + 0x50, 0x300));
    put(hashMemory(AREA + 0x350, 0xC60));
    u32 h = 0;
    for (u32 o = 0; o < 0x40; o += 4)
        if (o != 0x38) h = hash(h, REG32(PLAYER + o));
    put(hash(h, hashMemory(TRACKS, 0x50 * 4)));
}

static void frames(int count) {
    u32 r[14];
    for (int i = 0; i < count; i++) {
        while (REG16(0x4000006) != 160);
        call(0x1D, r, 0, 0, 0, 0, 0); // SoundDriverVSync
        call(0x1C, r, 0, 0, 0, 0, 0); // SoundDriverMain
        putFrame();
        while (REG16(0x4000006) == 160);
    }
}

static void testSound(void) {
    u32 r[14];
    REG16(0x4000084) = 0x80;
    call(0x1A, r, AREA, 0, 0, 0, 0); // SoundDriverInit
    put(hashArea());
    put(REG16(0x4000082) | (REG16(0x4000084) << 16)), put(REG16(0x4000088));
    call(0x1B, r, 0x0094A800 | 30, 0, 0, 0, 0); // Reverb 30, 8 channels, volume 10, 21024 Hz, 8 bits
    put(hashArea());
    call(0x1B, r, 0x0094C000, 0, 0, 0, 0); // Reverb unchanged, 12 channels, volume 12
    put(hashArea());

    // Waves and instruments: plain, fixed rate, a key split over two and a drum kit
    u32 triangle = makeWave(WAVES, 64, 1, 8, 0x00D17000, 0);
    u32 noise = makeWave(WAVES + 0x100, 600, 0, 0, 0x00D17000, 1);
    makeTone(VOICES + 0, 0x00, 60, 0, 0, triangle, 0x80C0F0FF); // attack 255 decay 240 sustain 192 release 128
    makeTone(VOICES + 12, 0x08, 60, 0, 0, noise, 0x40A08020);
    makeTone(VOICES + 24, 0x40, 0, 0, 0, VOICES + 0x100, VOICES + 0x200);
    makeTone(VOICES + 36, 0x80, 0, 0, 0, VOICES + 0x100, 0);
    makeTone(VOICES + 48, 0x01, 60, 10, 8, 0, 0x00000000); // A CGB instrument, dropped without CGB channels
    makeTone(VOICES + 0x100, 0x00, 48, 0, 0xC8, triangle, 0x10204060);
    makeTone(VOICES + 0x10C, 0x00, 72, 0, 0x30, noise, 0x7020FF08);
    for (int i = 0; i < 128; i++) REG8(VOICES + 0x200 + i) = i < 64 ? 0 : 1;

    // Direct channels: a looped note with a short release, and a one-shot at a fixed rate
    u32 chan = AREA + 0x50;
    REG32(chan + 36) = triangle; REG8(chan + 1) = 0; REG8(chan + 2) = 200; REG8(chan + 3) = 100;
    REG32(chan + 4) = 0x60F0C040; REG16(chan + 12) = 0x0430;
    call(0x1F, r, triangle, 60, 0, 0, 0); REG32(chan + 32) = r[0];
    REG8(chan) = 0x80;
    chan += 0x40;
    REG32(chan + 36) = noise; REG8(chan + 1) = 8; REG8(chan + 2) = 90; REG8(chan + 3) = 255;
    REG32(chan + 4) = 0x00FFFFFF; REG8(chan) = 0x80;
    frames(12);
    REG8(AREA + 0x50) |= 0x40; // Release the looped one
    frames(20);

    // The song
    emitAt = (u8*)(SONG + 0x100);
    u32 t0 = (u32)emitAt;
    emit(0xBB); emit(75); emit(0xBD); emit(0); emit(0xBE); emit(100); emit(0xBF); emit(84); emit(0xBC); emit(0);
    emit(0xE6); emit(60); emit(100); emit(0x98); // N24 C4 v100, W24
    emit(0xDA); emit(64); emit(0x8C);            // N12 E4, W12
    emit(0xC1); emit(12); emit(0xC0); emit(80); emit(0x86);
    emit(0xC2); emit(30); emit(0xC4); emit(40); emit(0xC5); emit(0); emit(0x98);
    emit(0xCF); emit(67); emit(80); emit(0xB0); // TIE G4, W48
    emit(0xCE); emit(67); emit(0x8C);           // EOT G4
    emit(0xCF); emit(69); emit(70); emit(0x8C); emit(0xCE); emit(0x8C); // TIE A4, then EOT without its key
    u32 patternCall = (u32)emitAt;
    emit(0xB3); emit32(0);                      // PATT, filled in below
    emit(0xB5); emit(2); emit32(0);             // REPT 2, filled in below
    emit(0xE0); emit(62); emit(90); emit(6); emit(0x90);  // A note with extra gate time
    emit(0xB1);
    u32 pattern = (u32)emitAt;
    emit(0xDA); emit(55); emit(70); emit(0x8C); emit(57); emit(0x8C); // Running status
    emit(0xC8); emit(70); emit(0xDA); emit(55); emit(0x8C);
    emit(0xB4);
    u32 repeat = (u32)emitAt;
    emit(0xD5); emit(48); emit(60); emit(0x86); emit(0xB4);
    for (int i = 0; i < 4; i++) REG8(patternCall + 1 + i) = pattern >> (i * 8);
    for (int i = 0; i < 4; i++) REG8(patternCall + 7 + i) = repeat >> (i * 8);

    u32 t1 = (u32)emitAt;
    emit(0xBD); emit(1); emit(0xBE); emit(110); emit(0xBA); emit(5); emit(0xBF); emit(30);
    emit(0xC5); emit(1); emit(0xC2); emit(50); emit(0xC4); emit(90); emit(0xC3); emit(10);
    emit(0xCC); emit(0x0C); emit(0x08);         // PORT
    emit(0xF2); emit(60); emit(127); emit(0xA8);
    emit(0xF2); emit(72); emit(0xA8);
    u32 forever = (u32)emitAt;
    emit(0xDA); emit(65); emit(0x8C);
    emit(0xB5); emit(0); emit32(forever);       // REPT 0: forever

    u32 t2 = (u32)emitAt;
    emit(0xBD); emit(2); emit(0xBE); emit(90); emit(0xBF); emit(64);
    emit(0xDA); emit(30); emit(100); emit(0x8C); emit(0xDA); emit(90); emit(100); emit(0x8C);
    emit(0xBD); emit(3);
    emit(0xDA); emit(0); emit(120); emit(0x8C); emit(0xDA); emit(1); emit(0x8C);
    emit(0xBD); emit(4); emit(0xDA); emit(60); emit(0x8C); // CGB: dropped
    u32 loopBack = (u32)emitAt;
    emit(0xBD); emit(0);
    for (int i = 0; i < 14; i++) { emit(0xF2); emit(40 + i * 3); emit(60 + i); } // More notes than channels
    emit(0x98);
    emit(0xB2); emit32(loopBack + 0x0F000000 * 0);  // GOTO back once more is too long; goto the end instead
    u32 end = (u32)emitAt;
    emit(0xB1);
    for (int i = 0; i < 4; i++) REG8(end - 4 + i) = end >> (i * 8);

    u32 nest[4];
    for (int i = 3; i >= 0; i--) {
        nest[i] = (u32)emitAt;
        emit(0xDA); emit(50 + i); emit(60); emit(0x86);
        if (i < 3) { emit(0xB3); emit32(nest[i + 1]); }
        else { emit(0xB3); emit32(nest[0]); }   // A fourth level, which ends the track
        emit(0xB4);
    }
    u32 t3 = (u32)emitAt;
    emit(0xBD); emit(0); emit(0x84); emit(0xBF); emit(10); emit(0xBE); emit(40);
    for (int i = 0; i < 6; i++) { emit(0xE6); emit(80 - i); emit(50); emit(0x86); }
    emit(0xB3); emit32(nest[0]);
    emit(0xB1);

    REG8(SONG) = 4; REG8(SONG + 1) = 0; REG8(SONG + 2) = 3; REG8(SONG + 3) = 0x80 | 20;
    REG32(SONG + 4) = VOICES;
    REG32(SONG + 8) = t0; REG32(SONG + 12) = t1; REG32(SONG + 16) = t2; REG32(SONG + 20) = t3;

    // CGB channels with routines that log what they're given
    for (u32 i = 0; i < 0x100; i += 4) REG32(0x2016000 + i) = 0;
    REG32(0x2017000) = 0; REG32(0x2017004) = 0;
    REG32(AREA + 0x1C) = 0x2016000;
    REG32(AREA + 0x28) = (u32)cgbSound; REG32(AREA + 0x2C) = (u32)cgbOscOff; REG32(AREA + 0x30) = (u32)cgbFreq;
    call(0x20, r, PLAYER, TRACKS, 4, 0, 0); // MPlayOpen
    put(hashArea());
    call(0x21, r, PLAYER, SONG, 0, 0, 0); // MPlayStart
    frames(90);
    call(0x22, r, PLAYER, 0, 0, 0, 0); // MPlayStop
    frames(4);
    call(0x23, r, PLAYER, 0, 0, 0, 0); // MPlayContinue
    frames(40);
    call(0x24, r, PLAYER, 2, 0, 0, 0); // MPlayFadeOut
    frames(40);
    u32 song2 = ((u32)emitAt + 3) & ~3;
    u32 part = song2 + 16;
    emitAt = (u8*)part;
    emit(0xBD); emit(0); emit(0xBE); emit(100); emit(0xDA); emit(60); emit(90); emit(0x8C); emit(0xB1);
    REG8(song2) = 1; REG8(song2 + 1) = 0; REG8(song2 + 2) = 0; REG8(song2 + 3) = 0;
    REG32(song2 + 4) = VOICES; REG32(song2 + 8) = part;
    call(0x21, r, PLAYER, song2, 0, 0, 0); // MPlayStart, a song that ends by itself
    frames(30);

    // The jump list's routines, called on a track of their own: volume, then its volume and pitch worked out
    u32 list[36];
    call(0x2A, r, (u32)list, 0, 0, 0, 0);
    u32 track = TRACKS + 0x50 * 4;
    for (u32 i = 0; i < 0x50; i += 4) REG32(track + i) = 0;
    REG8(SONG + 0x80) = 99; REG8(SONG + 0x81) = 20;
    REG32(track + 64) = SONG + 0x80;
    ((void (*)(u32, u32))list[13])(PLAYER, track); // ply_vol
    ((void (*)(u32, u32))list[14])(PLAYER, track); // ply_pan
    REG8(track + 19) = 64; REG8(track + 15) = 2;
    ((void (*)(u32, u32))list[33])(PLAYER, track); // TrkVolPitSet
    put(hashMemory(track, 0x50));
    ((void (*)(u32))list[35])(track); // Clear64
    put(hashMemory(track, 0x50));

    call(0x1E, r, 0, 0, 0, 0, 0); // SoundChannelClear
    frames(2);
    call(0x28, r, 0, 0, 0, 0, 0); // SoundDriverVSyncOff
    put(hashArea());
    put(REG16(0x40000C6) | (REG16(0x40000D2) << 16));
    call(0x29, r, 0, 0, 0, 0, 0); // SoundDriverVSyncOn
    put(REG16(0x40000C6) | (REG16(0x40000D2) << 16));
    REG16(0x40000C6) = 0;
    REG16(0x40000D2) = 0;
    REG16(0x4000102) = 0;
}

static void testWaits(void) {
    // Halt with IME off, then IntrWait and VBlankIntrWait through an interrupt handler; whether each waited for a new
    // V-blank, the BIOS's flags, IME and the registers it leaves
    u32 r[14];
    REG16(0x4000208) = 0;
    REG16(0x4000004) = 0x0008;
    REG16(0x4000200) = 0x0001;
    while (REG16(0x4000006) != 100);
    REG16(0x4000202) = 0xFFFF;
    call(0x02, r, 0, 0, 0, 0, 0); // Halt
    put(REG16(0x4000006) >= 160);
    for (int i = 0; i < 14; i++) put(r[i]);

    REG32(0x3007FFC) = (u32)irqHandler;
    static const u32 waits[][3] = { { 0x04, 1, 1 }, { 0x04, 0, 1 }, { 0x04, 1, 1 }, { 0x05, 0, 0 }, { 0x04, 0, 3 } };
    for (int i = 0; i < 5; i++) {
        while (REG16(0x4000006) != 100);
        REG16(0x4000202) = 0xFFFF;
        REG16(0x3007FF8) = (i == 1 || i == 4) ? 1 : 0; // An old V-blank flag for the waits that don't discard it
        REG16(0x4000208) = (i == 2) ? 0 : 1;            // IntrWait sets IME itself
        call(waits[i][0], r, waits[i][1], waits[i][2], 0, 0, 0);
        put(REG16(0x4000006) >= 160);
        put(REG16(0x3007FF8)), put(REG16(0x4000208));
        for (int j = 0; j < 4; j++) put(r[j]);
    }
    REG16(0x4000208) = 0;
    REG16(0x4000200) = 0;
    REG16(0x4000004) = 0;
    REG16(0x4000202) = 0xFFFF;
}


static u32 elapsedStart(void) {
    // Timers 2 and 3 cascaded count cycles from 0
    REG16(0x400010A) = 0; REG16(0x400010E) = 0;
    REG16(0x4000108) = 0; REG16(0x400010C) = 0;
    REG16(0x400010E) = 0x84; REG16(0x400010A) = 0x80;
    return 0;
}
static u32 elapsed(void) { return REG16(0x4000108) | (REG16(0x400010C) << 16); }

static void putSerial(void) {
    put(REG16(0x4000134) | (REG16(0x4000128) << 16));
    put(REG16(0x4000120) | (REG16(0x4000122) << 16));
    put(REG16(0x4000124) | (REG16(0x4000126) << 16));
    put(REG16(0x400012A));
}

static void testSerial(void) {
    // The serial port with nothing plugged in. First what RCNT and SIOCNT read in each mode and pin setup
    static const u16 setups[][2] = { { 0x0000, 0x0000 }, { 0x0000, 0x0008 }, { 0x0000, 0x0001 }, { 0x0000, 0x0009 },
        { 0x0000, 0x1000 }, { 0x0000, 0x2000 }, { 0x0000, 0x2003 }, { 0x0000, 0x2F43 }, { 0x0000, 0x3000 },
        { 0x0000, 0x3F8F }, { 0x01F0, 0x0000 }, { 0x8000, 0x0000 }, { 0x80F0, 0x0000 }, { 0x80FA, 0x0000 },
        { 0x8055, 0x0000 }, { 0x81A5, 0x0000 }, { 0xC000, 0x0000 }, { 0x4000, 0x0000 }, { 0x3E00, 0x0000 } };
    for (int i = 0; i < 19; i++) {
        REG16(0x4000128) = 0;
        REG16(0x4000134) = setups[i][0];
        REG16(0x4000128) = setups[i][1];
        elapsedStart();
        while (elapsed() < 4000); // A pin no longer driven keeps its level for a moment
        putSerial();
    }

    // JOY Bus registers
    REG16(0x4000134) = 0xC000;
    put(REG16(0x4000140) | (REG16(0x4000158) << 16));
    REG32(0x4000150) = 0x11223344; REG32(0x4000154) = 0x55667788;
    REG16(0x4000158) = 0xFFFF; REG16(0x4000140) = 0xFFFF;
    put(REG16(0x4000140) | (REG16(0x4000158) << 16));
    put(REG32(0x4000150)), put(REG32(0x4000154));
    put(REG16(0x4000158)); // After reading JOY_RECV

    // Normal transfers on the internal clock, 8 and 32 bits at both rates, with the interrupt enabled but IE off:
    // how long until the start bit clears (raw cycles, measured), what's left in the data and whether IF bit 7 is set
    static const u16 normals[] = { 0x4081, 0x4083, 0x5081, 0x5083, 0x0081 };
    for (int i = 0; i < 5; i++) {
        REG16(0x4000128) = 0;
        REG16(0x4000134) = 0;
        REG16(0x4000128) = normals[i] & ~0x80;
        REG16(0x400012A) = 0xA55A;
        REG32(0x4000120) = 0x12345678;
        REG16(0x4000202) = 0x80;
        elapsedStart();
        REG16(0x4000128) = normals[i];
        u32 t;
        while ((REG16(0x4000128) & 0x80) && (t = elapsed()) < 200000);
        t = elapsed();
        put(t >> 9); // In 512-cycle steps, since the polling loop's timing varies
        putSerial();
        put(REG16(0x4000202) & 0x80);
    }

    // The external clock, which nothing drives: after a while, then after clearing the start bit
    REG16(0x4000128) = 0; REG16(0x4000134) = 0;
    REG16(0x400012A) = 0xA55A;
    REG16(0x4000202) = 0x80;
    REG16(0x4000128) = 0x4080;
    elapsedStart();
    while (elapsed() < 50000);
    putSerial();
    put(REG16(0x4000202) & 0x80);
    REG16(0x4000128) = 0x4000;
    putSerial();

    // Multi-Player: try to start a transfer, then see what's there after a while
    REG16(0x4000128) = 0; REG16(0x4000134) = 0;
    REG16(0x4000128) = 0x6003;
    REG32(0x4000120) = 0x22221111; REG32(0x4000124) = 0x44443333; REG16(0x400012A) = 0x5555;
    REG16(0x4000202) = 0x80;
    REG16(0x4000128) = 0x6083;
    elapsedStart();
    while (elapsed() < 50000);
    putSerial();
    put(REG16(0x4000202) & 0x80);

    // UART: send a byte with sending enabled, CTS off, 8 bits, FIFO off
    REG16(0x4000128) = 0; REG16(0x4000134) = 0;
    REG16(0x4000128) = 0x3483;
    REG16(0x400012A) = 0x55;
    elapsedStart();
    put(REG16(0x4000128));
    while (elapsed() < 50000);
    put(REG16(0x4000128));
    putSerial();

    REG16(0x4000128) = 0; REG16(0x4000134) = 0x8000;
    REG16(0x400010A) = 0; REG16(0x400010E) = 0;
    REG16(0x4000202) = 0xFFFF;
}

static void timeCall(u32 number, u32 r0, u32 r1, u32 r2, u32 r3) {
    // How many cycles a call takes, with the caller's own cost included; the same for both BIOSes
    u32 r[14];
    elapsedStart();
    call(number, r, r0, r1, r2, r3, 0);
    put(elapsed());
}

static void testTiming(void) {
    // How long each function takes, which compare.sh and results.py list side by side instead of comparing: HLE
    // functions are charged the real BIOS's time, since games can depend on how long a frame's work takes
    REG16(0x4000208) = 0;
    for (u32 i = 0; i < 0x800; i += 4) REG32(0x2030000 + i) = 0x01020304 * (i + 1);
    static const u32 sets[] = { 1, 16, 256, 0x04000001, 0x04000010, 0x04000100, 0x01000100, 0x05000100 };
    for (int i = 0; i < 8; i++) timeCall(0x0B, 0x2030000, 0x2031000, sets[i], 0); // CpuSet
    static const u32 fasts[] = { 8, 64, 256, 0x01000100 };
    for (int i = 0; i < 4; i++) timeCall(0x0C, 0x2030000, 0x2031000, fasts[i], 0); // CpuFastSet
    static const int divs[][2] = { { 100, 7 }, { 0x7FFFFFFF, 1 }, { 1, 0x7FFFFFFF }, { -87654321, 3 } }; // Not by 0: it never returns
    for (int i = 0; i < 4; i++) timeCall(0x06, divs[i][0], divs[i][1], 0, 0); // Div
    for (int i = 0; i < 4; i++) timeCall(0x07, divs[i][1], divs[i][0], 0, 0); // DivArm
    static const u32 roots[] = { 0, 16, 65536, 123456789, 0xFFFFFFFF };
    for (int i = 0; i < 5; i++) timeCall(0x08, roots[i], 0, 0, 0); // Sqrt
    static const int tans[] = { 0, 0x2000, -0x4000 };
    for (int i = 0; i < 3; i++) timeCall(0x09, tans[i], 0, 0, 0); // ArcTan
    static const int tans2[][2] = { { 0x100, 0x100 }, { -0x100, 0x50 }, { 0, 0x100 }, { 0x100, 0 }, { -0x30, -0x200 } };
    for (int i = 0; i < 5; i++) timeCall(0x0A, tans2[i][0], tans2[i][1], 0, 0); // ArcTan2
    for (int i = 0; i < 5; i++) {
        u32 a = 0x2032000 + i * 20;
        REG32(a) = 0x12345; REG32(a + 4) = 0x6789A; REG16(a + 8) = 120; REG16(a + 10) = 80;
        REG16(a + 12) = 0x180; REG16(a + 14) = 0x80; REG16(a + 16) = 0x2000 * i;
        u32 o = 0x2032100 + i * 8;
        REG16(o) = 0x180; REG16(o + 2) = 0x80; REG16(o + 4) = 0x2000 * i;
    }
    timeCall(0x0E, 0x2032000, 0x2031000, 1, 0); // BgAffineSet
    timeCall(0x0E, 0x2032000, 0x2031000, 5, 0);
    timeCall(0x0F, 0x2032100, 0x2031000, 1, 2); // ObjAffineSet
    timeCall(0x0F, 0x2032100, 0x2031000, 5, 8);
    REG16(0x2032200) = 16; REG8(0x2032202) = 1; REG8(0x2032203) = 4; REG32(0x2032204) = 3;
    timeCall(0x10, 0x2030000, 0x2031000, 0x2032200, 0); // BitUnPack
    REG16(0x2032200) = 64; REG8(0x2032202) = 8; REG8(0x2032203) = 32; REG32(0x2032204) = 0x80000001;
    timeCall(0x10, 0x2030000, 0x2031000, 0x2032200, 0);
    REG16(0x2032200) = 32; REG8(0x2032202) = 2; REG8(0x2032203) = 8; REG32(0x2032204) = 0;
    timeCall(0x10, 0x2030000, 0x2031000, 0x2032200, 0);
    REG16(0x2032200) = 32; REG8(0x2032202) = 4; REG8(0x2032203) = 16; REG32(0x2032204) = 5;
    timeCall(0x10, 0x2030000, 0x2031000, 0x2032200, 0);
    static const unsigned char *const lz[] = { DATA_LZ }, *const rl[] = { DATA_RL }, *const huff[] = { DATA_HUFF };
    static const unsigned char *const diff8[] = { DATA_DIFF8 }, *const diff16[] = { DATA_DIFF16 };
    // Each decompressor on its data whole, then cut to 3/4, 1/2 and 1/4 of its length, from a copy in on-board WRAM
    struct { u32 number; const unsigned char *data; u32 dst; } jobs[] = {
        { 0x11, lz[0], 0x2031000 }, { 0x11, lz[1], 0x2031000 }, { 0x11, lz[2], 0x2031000 }, { 0x12, lz[0], 0x6010000 },
        { 0x12, lz[1], 0x6010000 }, { 0x12, lz[2], 0x6010000 }, { 0x13, huff[0], 0x2031000 }, { 0x13, huff[1], 0x2031000 },
        { 0x13, huff[2], 0x2031000 }, { 0x14, rl[0], 0x2031000 }, { 0x14, rl[1], 0x2031000 }, { 0x15, rl[0], 0x6010000 },
        { 0x15, rl[1], 0x6010000 }, { 0x16, diff8[0], 0x2031000 }, { 0x17, diff8[0], 0x6010000 }, { 0x18, diff16[0], 0x2031000 },
    };
    for (int j = 0; j < 16; j++) {
        u32 header = jobs[j].data[0] | (jobs[j].data[1] << 8) | (jobs[j].data[2] << 16) | (jobs[j].data[3] << 24);
        for (int i = 0; i < 0x200; i++) REG8(0x2034000 + i) = jobs[j].data[i];
        for (int part = 4; part >= 1; part--) {
            u32 size = ((header >> 8) * part / 4) & ~3;
            REG32(0x2034000) = (header & 0xFF) | (size << 8);
            timeCall(jobs[j].number, 0x2034000, jobs[j].dst, 0, 0);
        }
    }
    timeCall(0x1F, 0x2030000, 60, 0x80, 0); // MidiKey2Freq
    timeCall(0x0D, 0, 0, 0, 0); // GetBiosChecksum
    REG16(0x4000088) = 0x0200;
    timeCall(0x19, 0, 0, 0, 0); // SoundBias down from 0x200
    timeCall(0x19, 1, 0, 0, 0); // and back up
    timeCall(0x19, 1, 0, 0, 0); // already there
    REG16(0x400010A) = 0; REG16(0x400010E) = 0;
}

static void putEntry(u32 *regs, u32 cpsr) {
    // The registers a SoftReset started the ROM with, its banked ones, and the top of on-chip WRAM it clears
    for (int i = 0; i < 15; i++)
        put(regs[i]);
    put(cpsr);
    u32 b[3];
    banked(0x13, b);
    put(b[0]), put(b[1]), put(b[2]);
    banked(0x12, b);
    put(b[0]), put(b[1]), put(b[2]);
    put(hashMemory(0x3007F00, 0x100));
    put(REG8(0x3007FFA));
}

static void softReset(int ram) {
    // Fill the area SoftReset clears, then start again at the cartridge or on-board WRAM
    for (u32 i = 0x3007E80; i < 0x3008000; i += 4)
        REG32(i) = 0x12345678 + i;
    REG8(0x3007FFA) = ram;
    u32 r[14];
    call(0x00, r, 0x11, 0x22, 0x33, 0x44, 0);
}


static void finish(void) {
    // Save the results to SRAM as "MBIO", their count and the words, then show how they compare with the ones built
    // in: the counts, then the first differences as section+offset, this GBA's word and the expected one
    volatile u8 *sram = (volatile u8*)0x0E000000;
    u32 count = STATE->count;
    const char *tag = "MBIO";
    for (int i = 0; i < 4; i++) sram[i] = tag[i];
    for (int i = 0; i < 4; i++) sram[4 + i] = count >> (i * 8);
    for (u32 w = 0; w < count; w++)
        for (int i = 0; i < 4; i++) sram[8 + w * 4 + i] = RESULTS[w] >> (i * 8);

    REG16(0x4000000) = 0x0403; // Mode 3, BG2
    for (u32 i = 0; i < 240 * 160; i++) ((volatile u16*)0x6000000)[i] = 0;
    textRow = 0, textColumn = 0;
    text("MAELLE GBA BIOS TEST", WHITE);
    textRow = 1, textColumn = 0;
    text("RESULTS ", GREY), number(count, WHITE), text(" SAVED", GREY);
    textRow = 2, textColumn = 0;
    const volatile u32 *data = (const volatile u32*)expectedData;
    u32 expectedCount = data[0];
    const volatile u32 *expected = data + 1;
    if (!expectedCount) {
        text("NO EXPECTED RESULTS BUILT IN", RED);
        return;
    }
    u32 total = count > expectedCount ? count : expectedCount, differ = 0, shown = 0, section = 0, start = 0;
    for (u32 w = 0; w < total; w++) {
        u32 real = w < count ? RESULTS[w] : 0, want = w < expectedCount ? expected[w] : 0;
        if (want >> 16 == 0x5EC7) section = want & 0xFFFF, start = w;
        if (real == want || (section == 15 && w > start)) continue; // Times aren't expected to match
        differ++;
        if (shown < 10) {
            textRow = 3 + shown++, textColumn = 0;
            text("S", GREY), number(section, WHITE), text("+", GREY), number(w - start, WHITE), textColumn++;
            hex(real, 8, RED), text("/", GREY), hex(want, 8, GREEN);
        }
    }
    textRow = 2, textColumn = 0;
    if (differ) text("DIFFER ", RED), number(differ, RED), text(" OF ", GREY), number(total, WHITE);
    else text("ALL ", GREEN), number(total, GREEN), text(" MATCH", GREEN);
    if (differ > 10) {
        textRow = 13, textColumn = 0;
        text("+", GREY), number(differ - 10, WHITE), text(" MORE IN THE SAVE", GREY);
    }
}

void start(u32 *regs, u32 cpsr, u32 fromRam) {
    // Run the tests from power-on, then the SoftReset ones, which come back here
    if (STATE->magic != MAGIC) {
        STATE->magic = MAGIC;
        STATE->phase = 0;
        STATE->count = 0;
        SECTION(0);
        putEntry(regs, cpsr); // How the BIOS's boot started the ROM
        put(REG16(0x4000134) | (REG16(0x4000128) << 16)); // And the serial port it left
        REG16(0x4000208) = 0; // IME
        for (u32 a = 0x4000100; a < 0x4000110; a += 4) {
            // Timer counters at 0, whatever the boot left in them
            REG32(a) = 0x800000;
            REG32(a) = 0;
        }
        SECTION(1); testMidiKey2Freq();
        SECTION(2); putCall(0x0D, 0, 0, 0, 0); // GetBiosChecksum
        SECTION(3); testHalt(); testWaits();
        SECTION(4); testMath();
        SECTION(5); testCopy();
        SECTION(6); testAffine();
        SECTION(7); testUnpack();
        SECTION(8); testDecompress();
        SECTION(9); testSoundBias();
        SECTION(10); testRegisterRamReset();
        SECTION(11); testSound();
        SECTION(14); testSerial();
        SECTION(15); testTiming();
        STATE->phase = 1;
        softReset(0);
    }
    if (STATE->phase == 1) {
        SECTION(12);
        put(0xE0 + fromRam);
        putEntry(regs, cpsr);
        STATE->phase = 2;
        for (char *s = ramStub, *d = (char*)0x2000000; s < ramStubEnd; )
            *d++ = *s++;
        softReset(1);
    }
    if (STATE->phase == 2) {
        SECTION(13);
        put(0xE0 + fromRam);
        putEntry(regs, cpsr);
        STATE->phase = 3;
        put(DONE);
        finish();
    }
    while (1);
}
