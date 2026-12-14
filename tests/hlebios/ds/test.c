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

// The DS BIOS test, run by both CPUs: the callback decompressors over data from gen.py, with errors from Open and
// Close too, keeping what they return, what they write and how they used the callbacks

typedef unsigned int u32;
typedef unsigned char u8;

struct Case { u32 swi; const unsigned char *data; u32 size; };
#include "data.h"

int swiLz77Callback(u32 src, u32 dst, u32 param, const void *cb);
int swiHuffCallback(u32 src, u32 dst, u32 param, const void *cb);
int swiRlCallback(u32 src, u32 dst, u32 param, const void *cb);
void swiBootProcs(u32 *out);
u32 swiCustomPostHalt(u32 r0, u32 r2);

static int openResult, closeResult;
static u32 openArgs[3], closeArg, get8Count, get8Sum, get32Count, get32Sum;

static int cbOpen(u32 src, u32 dst, u32 param) {
    openArgs[0] = src, openArgs[1] = dst, openArgs[2] = param;
    return openResult ? openResult : *(const u32*)src;
}
static int cbClose(u32 src) { closeArg = src; return closeResult; }
static u32 cbGet8(u32 src) { get8Count++; get8Sum += src; return *(const u8*)src; }
static u32 cbGet16(u32 src) { return *(const unsigned short*)src; }
static u32 cbGet32(u32 src) { get32Count++; get32Sum += src; return *(const u32*)src; }

static const struct { void *open, *close, *get8, *get16, *get32; } withClose = { cbOpen, cbClose, cbGet8, cbGet16, cbGet32 },
    withoutClose = { cbOpen, 0, cbGet8, cbGet16, cbGet32 };

static u8 output[0x300] __attribute__((aligned(4)));
static u8 temp[0x200] __attribute__((aligned(4)));

static u32 hash(u32 h, u32 value) { return (h ^ value) * 0x01000193 + (h >> 7); }

void runTests(volatile u32 *out) {
    u32 n = 1;
    for (u32 c = 0; c < sizeof(cases) / sizeof(cases[0]); c++) {
        for (int variant = 0; variant < 4; variant++) {
            // As given, then Open failing, then Close failing, then with no Close
            openResult = (variant == 1) ? -5 : 0;
            closeResult = (variant == 2) ? -7 : 3;
            const void *cb = (variant == 3) ? (const void*)&withoutClose : (const void*)&withClose;
            for (u32 i = 0; i < sizeof(output); i++) output[i] = 0xEE;
            for (u32 i = 0; i < sizeof(temp); i++) temp[i] = 0xDD;
            get8Count = get8Sum = get32Count = get32Sum = closeArg = 0;
            u32 src = (u32)cases[c].data, dst = (u32)output;
            int result;
            if (cases[c].swi == 0x12) result = swiLz77Callback(src, dst, 0x12345678, cb);
            else if (cases[c].swi == 0x13) result = swiHuffCallback(src, dst, (u32)temp, cb);
            else result = swiRlCallback(src, dst, 0x12345678, cb);
            u32 h = 0, t = 0;
            for (u32 i = 0; i < sizeof(output); i += 4) h = hash(h, *(u32*)&output[i]);
            for (u32 i = 0; i < sizeof(temp); i += 4) t = hash(t, *(u32*)&temp[i]);
            out[n++] = (c << 8) | variant;
            out[n++] = result;
            out[n++] = openArgs[0] - src;
            out[n++] = openArgs[1] - dst;
            out[n++] = openArgs[2];
            out[n++] = closeArg ? closeArg - src : 0xFFFFFFFF;
            out[n++] = get8Count;
            out[n++] = get8Sum - get8Count * src;
            out[n++] = get32Count;
            out[n++] = get32Sum - get32Count * src;
            out[n++] = h;
            out[n++] = t;
        }
    }
#ifdef ARM7
    // GetBootProcs, then CustomHalt halting until the next interrupt
    u32 procs[3];
    swiBootProcs(procs);
    out[n++] = procs[0], out[n++] = procs[1], out[n++] = procs[2];
    swiCustomPostHalt(0, 0x80);
    out[n++] = 0xA1;
#else
    // CustomPost writes POSTFLG as a word
    swiCustomPostHalt(0x00000001, 0);
    out[n++] = *(volatile u32*)0x4000300;
#endif
    out[n++] = 0x600DF00D;
    out[0] = n;
}
