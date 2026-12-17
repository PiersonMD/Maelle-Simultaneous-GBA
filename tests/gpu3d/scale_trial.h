#pragma once
#include <atomic>
#include <cstdint>

// Only included in the temporary benchmark build. Each resume starts a new
// session so a state load can't splice two different workloads together.
namespace ScaleTrial {
    constexpr unsigned phase = 1536, block = 32, start = 128, end = 6 * phase;
    constexpr unsigned mask = (1u << 24) - 1;
    inline std::atomic<unsigned> current{0};
    inline unsigned index(unsigned id) { return id & mask; }
    inline unsigned config(unsigned id) { return index(id) >= end ? 5 : index(id) / phase; }
    inline int scale(unsigned id) { return 2 + config(id) % 2; }
    inline int aa(unsigned id) { return (config(id) / 2 + 2) % 3; } // Off, DS, MSAA
    inline bool verify(unsigned id) {
        unsigned n = index(id) % phase;
        return index(id) < end && n >= 32 && n < 64;
    }
    inline bool candidate(unsigned id) {
        unsigned n = (index(id) % phase) / block;
        return index(id) >= end || verify(id) || n % 4 == 1 || n % 4 == 2;
    }

    // One extra aligned image travels with the pool slot through the display
    // queue and captures. The tag is cleared when the slot is reused.
    constexpr unsigned pixels = 256 * 192, capacity = 9 * pixels;
    inline unsigned *tag(unsigned *frame) { return frame + 17 * pixels; }
    inline unsigned *reference(unsigned *frame) { return tag(frame) + 1024; }
    void render(unsigned id, unsigned ticks, unsigned flags, unsigned polygons);
    void check(unsigned id, unsigned full, unsigned native);
    void display(unsigned id, unsigned frame);
    void screen(unsigned id, unsigned flags, unsigned bad);
}
