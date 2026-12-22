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

#pragma once

#include <cstdint>
#include <cstdio>

class Core;
class GbaLink;

// The GBA's serial port: its registers in each mode, the levels its pins read, and transfers that finish as they do
// with nothing on the other end, or through a GbaLink to other cores when one is plugged in (see gba_serial.cpp)
class GbaSerial {
public:
    GbaSerial(Core *core): core(core) {}
    bool linked() const { return link != nullptr; }
    uint32_t linkQuantum() const; // Cycles in a turn on the link cable
    bool linkDrawsInline() const; // Whether the GPU should draw on the emulator's thread, for three or four players
    void resetCycles(uint32_t cycles) { linkStartCycles -= cycles; }
    void reset();
    void saveState(FILE *file);
    void loadState(FILE *file, uint32_t version);

    uint16_t readSioCnt();
    uint16_t readRCnt();
    uint16_t readData(int i);
    uint16_t readData8();
    uint16_t readJoyCnt() { return joyCnt; }
    uint16_t readJoyRecv(int) { return 0; }
    uint16_t readJoyTrans(int) { return 0; }
    uint16_t readJoyStat();

    void writeSioCnt(uint16_t mask, uint16_t value);
    void writeRCnt(uint16_t mask, uint16_t value);
    void writeData(int i, uint16_t mask, uint16_t value);
    void writeData8(uint16_t mask, uint16_t value);
    void writeJoyCnt(uint16_t mask, uint16_t value);
    void writeJoyRecv(int i, uint16_t mask, uint16_t value);
    void writeJoyTrans(int i, uint16_t mask, uint16_t value);
    void writeJoyStat(uint16_t mask, uint16_t value);

    void finishTransfer();

private:
    friend class GbaLink;
    Core *core;
    enum Mode { NORMAL8, NORMAL32, MULTI, UART, GENERAL, JOYBUS };

    uint16_t sioCnt = 0, rCnt = 0, data8 = 0, joyCnt = 0, joyStat = 0;
    uint16_t data[4] = {};
    uint32_t joyRecv = 0, joyTrans = 0;
    bool active = false, multiActive = false, uartSending = false;

    // The cable this port is plugged into and its player number, which reset() keeps; a transfer this GBA started
    // waits for the end of the turn in linkStart, and one handed out by the cable finishes at GBA_SERIAL_DONE with
    // linkData, the four SIOMULTI values or the low and high halves of a Normal transfer's received data
    GbaLink *link = nullptr;
    int linkId = 0;
    bool linkStart = false, linkIncoming = false;
    uint32_t linkStartCycles = 0;
    uint16_t linkData[4] = {};

    Mode mode() const;
    uint8_t pins();
    bool partnerSo();
    bool finishLinked(Mode m);
};
