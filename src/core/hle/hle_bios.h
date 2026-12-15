/*
    Copyright 2019-2026 Hydr8gon

    This file is part of Maelle.

    Maelle is free software: you can redistribute it and/or modify it
    under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Maelle is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
    General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Maelle. If not, see <https://www.gnu.org/licenses/>.
*/

#pragma once

#include <cstdint>
#include <cstdio>

class Core;

// The opcode HLE puts at the BIOS SWI vector, a reserved one the interpreter turns into an HLE SWI
#define HLE_SWI_TRAP 0xFF0000AA

// Code the HLE BIOS runs as guest code, from hle_bios_guest.h (see guest/build.sh)
struct HleGuestImage {
    const uint8_t *code;
    uint32_t size;
    uint32_t offset; // Where it goes in the BIOS area
    uint32_t entries[0x2B]; // The address of each SWI it has, or 0
};

class HleBios {
public:
    static int (HleBios::*swiTable9[0x21])(uint32_t**);
    static int (HleBios::*swiTable7[0x21])(uint32_t**);
    static int (HleBios::*swiTableGba[0x2C])(uint32_t**);

    HleBios(Core *core, bool arm7, int (HleBios::**swiTable)(uint32_t**));
    const HleGuestImage &guestImage() { return *guest; }
    void saveState(FILE *file);
    void loadState(FILE *file, uint32_t version);

    int execute(uint8_t vector, uint32_t **registers);
    void checkWaitFlags();
    bool shouldCheck() { return waitFlags; }
    void finishWait(uint32_t **registers) {
        if (waitDone) *registers[0] = waitMatched, waitDone = false;
    }

    int swiSoftReset(uint32_t **registers);
    int swiRegRamReset(uint32_t **registers);
    int swiHardReset(uint32_t **registers);
    int swiGetBiosChecksum(uint32_t **registers);
    int swiCustomHalt(uint32_t **registers);
    int swiCustomPost(uint32_t **registers);
    int swiGetBootProcs(uint32_t **registers);
    int swiMidiKey2Freq(uint32_t **registers);
    int swiMultiBoot(uint32_t **registers);
    int swiWaitByLoop(uint32_t **registers);
    int swiInterruptWait(uint32_t **registers);
    int swiVBlankIntrWait(uint32_t **registers);
    int swiHalt(uint32_t **registers);
    int swiSleep(uint32_t **registers);
    int swiSoundBias(uint32_t **registers);
    int swiDivide(uint32_t **registers);
    int swiDivArm(uint32_t **registers);
    int swiSquareRoot(uint32_t **registers);
    int swiArcTan(uint32_t **registers);
    int swiArcTan2(uint32_t **registers);
    int swiCpuSet(uint32_t **registers);
    int swiCpuFastSet(uint32_t **registers);
    int swiGetCrc16(uint32_t **registers);
    int swiIsDebugger(uint32_t **registers);
    int swiBgAffineSet(uint32_t **registers);
    int swiObjAffineSet(uint32_t **registers);
    int swiBitUnpack(uint32_t **registers);
    int swiLz77Uncomp(uint32_t **registers);
    int swiHuffUncomp(uint32_t **registers);
    int swiRunlenUncomp(uint32_t **registers);
    int swiDiffUnfilt8(uint32_t **registers);
    int swiDiffUnfilt16(uint32_t **registers);
    int swiGetSineTable(uint32_t **registers);
    int swiGetPitchTable(uint32_t **registers);
    int swiGetVolumeTable(uint32_t **registers);
    int swiUnknown(uint32_t **registers);
    int swiCpuSetGba(uint32_t **registers);
    int swiIntrWaitGba(uint32_t **registers);
    int swiCpuFastSetGba(uint32_t **registers);
    int swiBitUnpackGba(uint32_t **registers);
    int swiLz77Gba(uint32_t **registers);
    int swiLz77VramGba(uint32_t **registers);
    int swiHuffGba(uint32_t **registers);
    int swiRunlenGba(uint32_t **registers);
    int swiDiff8Gba(uint32_t **registers);
    int swiDiff16Gba(uint32_t **registers);

    int swiDsiSha1(uint8_t comment, uint32_t **registers);

private:
    Core *core;
    bool arm7;
    int (HleBios::**swiTable)(uint32_t**);
    const HleGuestImage *guest;

    static const uint16_t affineTable[0x100];
    uint32_t waitFlags = 0;
    uint32_t waitMatched = 0; // What a GBA IntrWait matched when an interrupt ended it, for r0
    bool waitDone = false;

    uint32_t gbaWaits = 0; // The wait states of the data accesses of the GBA function running

    void fillWords(uint32_t address, uint32_t words);
    void gbaWait(uint32_t address, uint8_t size, bool sequential);
    template <typename T> T dataRead(uint32_t address, bool sequential = false);
    template <typename T> void dataWrite(uint32_t address, T value, bool sequential = false);
    int gbaCost(int function, uint32_t c0 = 0, uint32_t c1 = 0, uint32_t c2 = 0, uint32_t c3 = 0);
    bool gbaSourceOk(uint32_t src, uint32_t length);
    uint32_t gbaLoad16(uint32_t address);
    uint32_t gbaLoad32(uint32_t address);
    void sha1Copy(uint32_t dst, uint32_t src, uint32_t size);
    void sha1Transform(uint32_t context, uint32_t data, uint32_t size);
};
