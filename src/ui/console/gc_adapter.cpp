/*
    Copyright 2026 PiersonMD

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

#include <algorithm>
#include <cstdlib>
#include <coreinit/mutex.h>
#include <nsyshid/hid.h>
#include <vpad/input.h>

#include "gc_adapter.h"

namespace GcAdapter {
    static const int REPORT = 37; // 0x21, then nine bytes for each port

    struct Port {
        bool there = false;
        int center[2], rest[2]; // Where the stick and triggers are when let go, taken when it's plugged in
        uint32_t buttons = 0;

        void read(const uint8_t *b) {
            // Bits 4 and 5 say there's a controller, with a wire or without
            if (!(b[0] & 0x30)) {
                there = false;
                buttons = 0;
                return;
            }
            if (!there) {
                // One held while it's plugged in would be off by that much for good
                there = true;
                for (int i = 0; i < 2; i++) {
                    center[i] = (abs(b[3 + i] - 128) < 40) ? b[3 + i] : 128;
                    rest[i] = (b[7 + i] < 70) ? b[7 + i] : 35;
                }
            }
            uint32_t k = 0;
            if (b[1] & 0x01) k |= VPAD_BUTTON_A;
            if (b[1] & 0x02) k |= VPAD_BUTTON_B;
            if (b[1] & 0x04) k |= VPAD_BUTTON_X;
            if (b[1] & 0x08) k |= VPAD_BUTTON_Y;
            if (b[1] & 0x10) k |= VPAD_BUTTON_LEFT;
            if (b[1] & 0x20) k |= VPAD_BUTTON_RIGHT;
            if (b[1] & 0x40) k |= VPAD_BUTTON_DOWN;
            if (b[1] & 0x80) k |= VPAD_BUTTON_UP;
            if (b[2] & 0x01) k |= VPAD_BUTTON_PLUS; // Start
            if (b[2] & 0x02) k |= VPAD_BUTTON_MINUS; // Z is Select
            // The triggers count well before their click at the end
            if ((b[2] & 0x04) || b[8] > rest[1] + 60) k |= VPAD_BUTTON_R;
            if ((b[2] & 0x08) || b[7] > rest[0] + 60) k |= VPAD_BUTTON_L;
            const uint32_t pad = VPAD_BUTTON_LEFT | VPAD_BUTTON_RIGHT | VPAD_BUTTON_UP | VPAD_BUTTON_DOWN;
            if (!(k & pad)) {
                // The stick steers too, as eight equal directions
                int x = b[3] - center[0], y = b[4] - center[1], most = std::max(abs(x), abs(y));
                if (x * x + y * y > 35 * 35) {
                    if (abs(x) * 1000 > most * 414) k |= (x > 0) ? VPAD_BUTTON_RIGHT : VPAD_BUTTON_LEFT;
                    if (abs(y) * 1000 > most * 414) k |= (y > 0) ? VPAD_BUTTON_UP : VPAD_BUTTON_DOWN;
                }
            }
            if ((k & VPAD_BUTTON_PLUS) && (k & VPAD_BUTTON_MINUS))
                k = (k & ~(VPAD_BUTTON_PLUS | VPAD_BUTTON_MINUS)) | VPAD_BUTTON_HOME;
            buttons = k;
        }
    };

    static HIDClient client;
    static volatile uint32_t handle = 0, reports = 0;
    static volatile bool on = false, reading = false, there = false;
    // The USB system writes here by itself, so nothing else may share its cache lines
    alignas(64) static uint8_t report[128];
    alignas(64) static uint8_t command[64];
    static Port ports[PORTS];
    static OSMutex lock;

    static void gone() {
        OSLockMutex(&lock);
        for (Port &port : ports) port.there = false, port.buttons = 0;
        OSUnlockMutex(&lock);
    }

    static void hasRead(uint32_t from, int32_t error, uint8_t *data, uint32_t size, void*);

    static void read() {
        if (!on || !there) return;
        reading = true;
        if (HIDRead(handle, report, REPORT, hasRead, nullptr) < 0) reading = false;
    }

    static void hasRead(uint32_t from, int32_t error, uint8_t *data, uint32_t size, void*) {
        if (from != handle) return; // An adapter that's gone
        reading = false;
        if (error || !data) return; // update tries again
        if (size >= uint32_t(REPORT) && data[0] == 0x21) {
            OSLockMutex(&lock);
            for (int i = 0; i < PORTS; i++) ports[i].read(data + 1 + i * 9);
            OSUnlockMutex(&lock);
            reports = reports + 1;
        }
        read();
    }

    static void hasStarted(uint32_t from, int32_t, uint8_t*, uint32_t, void*) {
        if (from == handle) read();
    }

    static void begin() {
        // It reports nothing until it's told to
        command[0] = 0x13;
        reading = true;
        if (HIDWrite(handle, command, 1, hasStarted, nullptr) < 0) reading = false;
    }

    static int32_t attach(HIDClient*, HIDDevice *device, HIDAttachEvent event) {
        // The console leaves these numbers as USB sends them, low byte first
        auto is = [](uint16_t value, uint16_t want) { return value == want || value == uint16_t(want << 8 | want >> 8); };
        if (!is(device->vid, 0x057E) || !is(device->pid, 0x0337)) return 0; // Something else's
        if (event == HID_DEVICE_ATTACH) {
            if (there) return 0; // One is enough for four players
            handle = device->handle;
            there = true;
            begin();
            return 1;
        }
        if (device->handle != handle) return 0;
        there = false;
        reading = false;
        handle = 0;
        gone();
        return 1;
    }

    void start() {
        OSInitMutex(&lock);
        on = true;
        HIDAddClient(&client, attach);
    }

    void stop() {
        if (!on) return;
        on = false;
        HIDDelClient(&client);
    }

    void update() {
        // It reports many times a second, even with nothing pressed, so start it again if it stops
        static uint32_t last = 0, quiet = 0;
        if (!on || !there || reports != last) {
            last = reports;
            quiet = 0;
            return;
        }
        if (++quiet == 15) gone(); // Rather than keep players walking
        if (quiet >= 30 && quiet % 30 == 0 && (!reading || quiet % 120 == 0)) begin();
    }

    uint32_t buttons(int port, bool &connected) {
        if (!on) {
            connected = false;
            return 0;
        }
        OSLockMutex(&lock);
        connected = ports[port].there;
        uint32_t result = ports[port].buttons;
        OSUnlockMutex(&lock);
        return result;
    }
}
