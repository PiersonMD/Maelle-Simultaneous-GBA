/*
    Copyright 2026 michyprima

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

// Frame capture for debug builds with FRAME_CAPTURE: records frames at each step of the pipeline all the time, at native
// resolution, into a ring that L, R and Y keep the last of, so a dump can show where a frame first goes wrong, even when
// it only goes wrong while other buttons or the touch screen are held. The 3D layer is recorded as the 2D engine
// reads it, with which 3D frame and scanline each row was read at, then both screens as the 2D engine finishes them,
// then what the UI draws, with which frame it was, and the high-res 3D frame it draws over them if there is one; 3D
// frames record what they were drawn with. With high-res 3D, the 3D layer is recorded as the 2D engine reads it at the
// DS's resolution.

#pragma once

#ifdef FRAME_CAPTURE

#include <atomic>
#include <cstdint>

namespace FrameCapture {
    const int FRAMES = 150; // Frames to keep in the ring, the last 2.5 seconds; fewer if memory is short
    const int RENDERS = 512; // 3D frames to remember, by their ID

    struct Frame {
        uint32_t emuFrame; // The emulator's frame number
        uint32_t uiFrame; // The UI frame that drew it, or 0 if it wasn't drawn
        uint32_t layer[256 * 192]; // The 3D layer as the 2D engine read it
        uint32_t rowRender[192]; // The 3D frame each row came from
        uint32_t rowVCount[192]; // The scanline the emulator was on when each row was read
        uint32_t screens[256 * 192 * 2]; // Both screens as the 2D engine finished them
        uint32_t ui[256 * 192 * 2]; // The screens as the UI got them, in RGBA8
        uint32_t hiRes3D[512 * 384]; // With high-res 3D, the high-res 3D frame the UI drew over them, as the renderer packs it
        uint32_t hiResScreens; // Which screens that was drawn on: 1 top, 2 bottom, 3 both, 0 none
        uint32_t hiResShift; // The 3D layer's scroll it was drawn with
    };

    struct Render {
        uint32_t id; // The 3D frame's ID, counting every 3D frame started
        uint32_t emuFrame; // The emulator's frame number when it started
        uint32_t vCount; // The scanline it started on
        uint32_t disp3DCnt; // The 3D display control it was drawn with
        uint32_t clearImageOffset; // The clear image offset it was drawn with
        uint32_t polygons; // How many polygons it had
        uint64_t startTime, endTime; // When the renderer started and finished it, in OS ticks
    };

    // Frames are recorded all the time into a ring, and the combo keeps the last ones, for glitches that only happen
    // while other buttons are held
    inline std::atomic<int> state(0); // 0 = idle, 1 = recording, 2 = stopped, waiting to be written, 3 = written
    inline uint32_t emuFrame = 0; // The emulator's frame number, counted when frames are finished
    inline uint32_t firstFrame = 0; // The first captured frame number, once stopped
    inline uint32_t stopFrame = 0; // The frame recording stops at, once the combo was pressed, or 0
    inline int count = 0; // How many frames the ring holds
    inline int written = 0; // How many captures were written
    inline uint32_t renderId = 0; // The current 3D frame's ID
    inline Frame *frames = nullptr;

    // Each 3D frame's polygons and vertices as the renderer got them, by 3D frame ID, in a ring of their own: the
    // ID, polygon count and vertex count as words, then the polygons and vertices as the core lays them out
    const int SNAPS = 160;
    // After the vertices: the 3D rendering registers (SNAP_REGS bytes), then the texture (up to SNAP_TEXTURE bytes)
    // and palette (SNAP_PALETTE bytes) of the last 2 polygons with translucent texture formats, each after a header of
    // its polygon index, texture address, palette address and texture size in bytes
    const size_t SNAP_REGS = 128, SNAP_TEXTURE = 0x10000, SNAP_PALETTE = 64;
    const size_t SNAP_EXTRA = SNAP_REGS + 2 * (16 + SNAP_TEXTURE + SNAP_PALETTE);
    const size_t SNAP_POLYGONS = 2048, SNAP_VERTICES = 6144;
    inline size_t snapBytes = 0; // Set by the renderer from its structure sizes
    inline uint8_t *snaps = nullptr;
    inline Render renders[RENDERS + 1]; // The last one takes 3D frames drawn after a capture, which aren't recorded

    // Get the record for a 3D frame, by its ID; ID 0 means it isn't recorded
    inline Render &render(uint32_t id) {
        return renders[id ? (id % RENDERS) : RENDERS];
    }

    // Get the capture slot for an emulator frame, if it's being captured
    inline Frame *slot(uint32_t frame) {
        if (state.load() != 1 || !frames || !count) return nullptr;
        return &frames[frame % count];
    }
}

#endif
