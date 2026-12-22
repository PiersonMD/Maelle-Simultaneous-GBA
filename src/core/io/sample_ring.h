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

#include <atomic>
#include <cstdint>

// Stereo samples written by one thread and read by another at its own rate, like the console's mixer reading a linked
// game's sound: the reader steps through them at a given rate, a little faster when they pile up and a little slower
// when they run low, and waits for some to build up before it starts and after it runs dry. Reading uses only whole
// numbers, since the mixer's callback may not save floating-point registers
class SampleRing {
public:
    static const uint32_t SIZE = 8192; // A power of two, 250 ms at the GBA's rate

    // Start empty, for the next writer; only call this while nothing reads or writes
    void reset() {
        head.store(0);
        tail.store(0);
        frac = 0;
        last = 0;
        primed = false;
    }

    // Add a sample, with the right channel in the high half, or drop it if the ring is full
    void push(uint32_t sample) {
        uint32_t h = head.load(std::memory_order_relaxed);
        if (h - tail.load(std::memory_order_acquire) >= SIZE) return;
        ring[h % SIZE] = sample;
        head.store(h + 1, std::memory_order_release);
    }

    // Read count samples into left and right, stepping step / 65536 written samples for each, kept target samples
    // behind the writer
    void read(int16_t *left, int16_t *right, int count, uint32_t step, uint32_t target) {
        uint32_t t = tail.load(std::memory_order_relaxed), h = head.load(std::memory_order_acquire);
        uint32_t fill = h - t;
        int i = 0;
        if (!primed && fill >= target) primed = true;
        if (primed) {
            // Drop samples that piled up, like after the reader was held up, then go up to half a percent faster or
            // slower to stay at the target, which can't be heard
            if (fill > target * 3) {
                t = h - target;
                frac = 0;
                fill = target;
            }
            int32_t diff = int32_t(fill) - int32_t(target);
            if (diff > int32_t(target)) diff = target;
            if (diff < -int32_t(target)) diff = -int32_t(target);
            uint32_t rate = step + int32_t(int64_t(step) * diff / (int64_t(target) * 200));
            uint32_t pos = frac;
            for (; i < count; i++) {
                uint32_t index = pos >> 16;
                if (h - t < index + 2) {
                    primed = false;
                    break;
                }
                uint32_t a = ring[(t + index) % SIZE], b = ring[(t + index + 1) % SIZE];
                int32_t f = pos & 0xFFFF;
                int32_t l = int16_t(a) + int32_t((int64_t(int16_t(b) - int16_t(a)) * f) >> 16);
                int32_t r = int16_t(a >> 16) + int32_t((int64_t(int16_t(b >> 16) - int16_t(a >> 16)) * f) >> 16);
                left[i] = l;
                right[i] = r;
                last = (uint32_t(uint16_t(r)) << 16) | uint16_t(l);
                pos += rate;
            }
            t += pos >> 16;
            frac = pos & 0xFFFF;
            tail.store(t, std::memory_order_release);
        }

        // Hold the last sample while waiting for more
        for (; i < count; i++) {
            left[i] = int16_t(last);
            right[i] = int16_t(last >> 16);
        }
    }

private:
    uint32_t ring[SIZE] = {};
    std::atomic<uint32_t> head{0}, tail{0};
    uint32_t frac = 0, last = 0;
    bool primed = false;
};
