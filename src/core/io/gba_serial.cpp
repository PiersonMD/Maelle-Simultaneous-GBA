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

#include "../core.h"

// The GBA's serial port, always with nothing plugged in, as a GBA SP shows it (tests/hlebios' serial probes). Modes are
// picked as GBATEK lists: RCNT bit 15 clear gives SIOCNT's Normal 8-bit, Normal 32-bit, Multi-Player or UART by bits
// 12-13; set, General Purpose or JOY Bus by RCNT bit 14. Unconnected inputs read high once settled: a pin the last mode
// drove low reads low for a moment after it stops being driven, which isn't emulated. SIOCNT bit 2 reads the SI pin in
// every mode but UART, where it's the CTS setting. A Normal transfer on the internal clock finishes after its 8 or 32
// bits at 64 (256KHz) or 8 (2MHz) cycles each, having shifted in ones from SI; one on the external clock never
// finishes. A Multi-Player start sets busy for good with no partner. A UART byte written is "sent" for as long as its
// bits take at the baud rate. JOY Bus has nobody to talk to: JOY_RECV and JOY_TRANS read 0

void GbaSerial::reset() {
    sioCnt = rCnt = data8 = joyCnt = joyStat = 0;
    for (int i = 0; i < 4; i++) data[i] = 0;
    joyRecv = joyTrans = 0;
    active = multiActive = uartSending = false;
}

void GbaSerial::saveState(FILE *file) {
    fwrite(&sioCnt, sizeof(sioCnt), 1, file);
    fwrite(&rCnt, sizeof(rCnt), 1, file);
    fwrite(data, 2, 4, file);
    fwrite(&data8, sizeof(data8), 1, file);
    fwrite(&joyCnt, sizeof(joyCnt), 1, file);
    fwrite(&joyStat, sizeof(joyStat), 1, file);
    fwrite(&joyRecv, sizeof(joyRecv), 1, file);
    fwrite(&joyTrans, sizeof(joyTrans), 1, file);
    fwrite(&active, sizeof(active), 1, file);
    fwrite(&multiActive, sizeof(multiActive), 1, file);
    fwrite(&uartSending, sizeof(uartSending), 1, file);
}

void GbaSerial::loadState(FILE *file, uint32_t version) {
    // States from before the port was kept get it as at power-up
    reset();
    if (version < 25) return;
    fread(&sioCnt, sizeof(sioCnt), 1, file);
    fread(&rCnt, sizeof(rCnt), 1, file);
    fread(data, 2, 4, file);
    fread(&data8, sizeof(data8), 1, file);
    fread(&joyCnt, sizeof(joyCnt), 1, file);
    fread(&joyStat, sizeof(joyStat), 1, file);
    fread(&joyRecv, sizeof(joyRecv), 1, file);
    fread(&joyTrans, sizeof(joyTrans), 1, file);
    fread(&active, sizeof(active), 1, file);
    fread(&multiActive, sizeof(multiActive), 1, file);
    fread(&uartSending, sizeof(uartSending), 1, file);
}

GbaSerial::Mode GbaSerial::mode() {
    if (rCnt & BIT(15)) return (rCnt & BIT(14)) ? JOYBUS : GENERAL;
    switch ((sioCnt >> 12) & 3) {
        case 0: return NORMAL8;
        case 1: return NORMAL32;
        case 2: return MULTI;
        default: return UART;
    }
}

uint8_t GbaSerial::pins() {
    // The levels of SC, SD, SI and SO (bits 0-3)
    switch (mode()) {
        case NORMAL8: case NORMAL32:
            // SC is the clock, high when idle; SD reads low; SO is the level SIOCNT bit 3 sets while idle
            return 0x5 | ((!active && (sioCnt & BIT(3))) ? 0x8 : 0);
        case UART:
            // SD is RTS, low while receiving is enabled
            return (sioCnt & BIT(11)) ? 0xD : 0xF;
        case GENERAL: {
            // Outputs read what's written to them, inputs read high
            uint8_t outputs = (rCnt >> 4) & 0xF;
            return (rCnt & outputs) | (0xF & ~outputs);
        }
        case JOYBUS:
            // JOY Bus holds SC and SD low; the data lines read high
            return 0xC;
        default:
            return 0xF;
    }
}

uint16_t GbaSerial::readSioCnt() {
    // Each mode's read-only bits come from the pins and the port's state
    uint16_t si = (pins() & 0x4) ? BIT(2) : 0;
    switch (mode()) {
        case NORMAL8: case NORMAL32:
            return (sioCnt & 0x7F0B) | si | (active ? BIT(7) : 0);
        case MULTI:
            // A child (SI high), SD as the pin reads, no ID and no error
            return (sioCnt & 0x7F03) | si | ((pins() & 0x2) ? BIT(3) : 0) | (multiActive ? BIT(7) : 0);
        case UART:
            // Bit 4: a byte still being sent; bit 5: nothing received; no errors
            return (sioCnt & 0x7F8F) | (uartSending ? BIT(4) : 0) | BIT(5);
        default:
            return (sioCnt & 0x7FFB) | si;
    }
}

uint16_t GbaSerial::readRCnt() {
    // Bits 9-13 always read 0; the data bits read the pins' levels
    return (rCnt & 0xC1F0) | pins();
}

uint16_t GbaSerial::readData(int i) {
    // SIODATA32 in Normal 32-bit mode and SIOMULTI0-3 in Multi-Player; elsewhere they read 0
    Mode m = mode();
    if (m == MULTI || (m == NORMAL32 && i < 2)) return data[i];
    return 0;
}

uint16_t GbaSerial::readData8() {
    // In UART mode this is the received byte, of which there are none
    return (mode() == UART) ? 0 : data8;
}

void GbaSerial::writeData(int i, uint16_t mask, uint16_t value) {
    // Writes only stick in the modes that read them back
    Mode m = mode();
    if (m == MULTI || (m == NORMAL32 && i < 2))
        data[i] = (data[i] & ~mask) | (value & mask);
}

void GbaSerial::writeData8(uint16_t mask, uint16_t value) {
    // In UART mode a byte goes out if sending is enabled, taking a start bit, 7 or 8 data bits, an optional parity
    // bit and a stop bit at the baud rate
    if (mode() != UART) {
        data8 = (data8 & ~mask) | (value & mask);
        return;
    }
    if (!(sioCnt & BIT(10))) return;
    static const uint32_t baudCycles[] = { 1748, 437, 291, 146 }; // 16.78MHz over 9600, 38400, 57600 and 115200
    uint32_t bits = 2 + ((sioCnt & BIT(7)) ? 8 : 7) + ((sioCnt & BIT(9)) ? 1 : 0);
    uartSending = true;
    core->schedule(GBA_SERIAL_DONE, bits * baudCycles[sioCnt & 3]);
}

void GbaSerial::writeSioCnt(uint16_t mask, uint16_t value) {
    // Starting a Normal transfer on the internal clock schedules its end, and clearing the start bit stops it; a
    // Multi-Player start sets busy and resets SIOMULTI0-1 to FFFFh, with SIOMULTI2-3 reading 0, and never ends
    bool wasActive = active, wasMulti = multiActive;
    sioCnt = (sioCnt & ~mask) | (value & mask & 0x7FFF);
    Mode m = mode();
    bool start = sioCnt & BIT(7);
    if (m == MULTI) {
        active = false;
        multiActive = start;
        if (start && !wasMulti) {
            data[0] = data[1] = 0xFFFF;
            data[2] = data[3] = 0;
        }
        return;
    }
    multiActive = false;
    if (m != NORMAL8 && m != NORMAL32) {
        active = false;
        return;
    }
    if (start && !wasActive) {
        active = true;
        if (sioCnt & BIT(0)) {
            uint32_t bits = (m == NORMAL32) ? 32 : 8, perBit = (sioCnt & BIT(1)) ? 8 : 64;
            core->schedule(GBA_SERIAL_DONE, bits * perBit);
        }
    }
    else if (!start) {
        active = false;
    }
}

void GbaSerial::finishTransfer() {
    // A UART byte has gone out, or a Normal transfer ends: with nothing connected it shifts in ones from SI, clears the
    // start bit and requests the serial interrupt if enabled; one stopped or changed meanwhile ends without that
    Mode m = mode();
    if (uartSending && m == UART) {
        uartSending = false;
        return;
    }
    if (!active || !(sioCnt & BIT(0)) || (m != NORMAL8 && m != NORMAL32)) return;
    if (m == NORMAL32) {
        data[0] = data[1] = 0xFFFF;
    }
    else {
        data8 = (data8 & 0xFF00) | 0xFF;
    }
    active = false;
    sioCnt &= ~BIT(7);
    if (sioCnt & BIT(14))
        core->interpreter[1].sendInterrupt(7);
}

void GbaSerial::writeRCnt(uint16_t mask, uint16_t value) {
    // Bits 9-13 can't be written, and the data bits only matter for outputs in General Purpose mode
    rCnt = (rCnt & ~mask) | (value & mask & 0xC1FF);
    Mode m = mode();
    if (m != NORMAL8 && m != NORMAL32) active = false;
    if (m != MULTI) multiActive = false;
    if (m != UART) uartSending = false;
}

uint16_t GbaSerial::readJoyStat() {
    // Bit 3 reads set with nothing connected, even after JOY_RECV is read (the BIOS's boot reads it, and a GBA SP still
    // shows it set), and bits 4-5 are what was written
    return (joyStat & 0x30) | BIT(3);
}

void GbaSerial::writeJoyCnt(uint16_t mask, uint16_t value) {
    // Bits 0-2 are flags cleared by writing 1, bit 6 the reset interrupt's enable
    joyCnt &= ~(value & mask & 0x7);
    joyCnt = (joyCnt & ~(mask & 0x40)) | (value & mask & 0x40);
}

void GbaSerial::writeJoyRecv(int i, uint16_t mask, uint16_t value) {
    uint32_t shift = i * 16;
    joyRecv = (joyRecv & ~(uint32_t(mask) << shift)) | (uint32_t(value & mask) << shift);
}

void GbaSerial::writeJoyTrans(int i, uint16_t mask, uint16_t value) {
    // What's written to send can't be read back
    uint32_t shift = i * 16;
    joyTrans = (joyTrans & ~(uint32_t(mask) << shift)) | (uint32_t(value & mask) << shift);
}

void GbaSerial::writeJoyStat(uint16_t mask, uint16_t value) {
    // Only the general-purpose bits 4-5 can be written
    joyStat = (joyStat & ~(mask & 0x30)) | (value & mask & 0x30);
}
