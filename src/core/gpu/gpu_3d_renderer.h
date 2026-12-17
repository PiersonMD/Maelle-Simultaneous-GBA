/*
    Copyright 2019-2026 Hydr8gon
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

#pragma once

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "../worker_thread.h"
#include "../atomic.h"

class Core;
class Gpu3DRenderer;
struct Vertex;
struct _Polygon;

// A 3D renderer that runs on the host's GPU, which a frontend can provide
// It renders a frame's polygons on its own thread, filling in each scanline and then marking it as done
class Gpu3DHardware {
public:
    virtual ~Gpu3DHardware() {}
    virtual void render(Gpu3DRenderer *renderer) = 0;
};

// The values for drawing one polygon's span on a scanline
struct Span {
    _Polygon *polygon;
    int line;
    uint32_t x1, x2, x3, x4, x1e, x4e;
    uint32_t x1a, x2a, x3a, x4a;
    bool horizontal;
    uint32_t ze[2], we[2], re[2], ge[2], be[2], se[2], te[2];
    const int32_t *texBounds; // The texels the span's texture coordinates are clamped to, for high-res 3D
};

class Gpu3DRenderer {
public:
    Gpu3DRenderer(Core *core);
    ~Gpu3DRenderer();

    void saveState(FILE *file);
    void loadState(FILE *file, uint32_t version);

    void drawScanline(int line);
    void finishHardwareFrame();
    void finishTextureReads();
    uint32_t *getLine(int line);
    uint32_t *getNativeLine(int line, int &step);
    bool hasFrame() { return (hardwareFrame && hardwareBuffer) || framebuffer[0]; }
    size_t softwareMemory() const { return softwareBytes; } // What the software renderer's buffers take, once made

    uint16_t readDisp3DCnt() { return disp3DCnt | (ramOverflow.load() << 13); }
    void setRamOverflow() { ramOverflow.store(1); }

    // For hardware renderers, which get the frame's state and textures here and write scanlines back
    static Gpu3DHardware *hardware;
    Core *getCore() { return core; }
    void changeScale(int newScale);
    int getScale() const { return scale; }
    uint32_t getClearColor() { return clearColor; }
    uint16_t getClearDepth() { return clearDepth; }
    uint16_t getClearImageOffset() { return clearImageOffset; }
    uint16_t getToon(int index) { return toonTable[index]; }
    uint16_t getEdgeColor(int index) { return edgeColor[index]; }
    uint32_t getFogColor() { return fogColor; }
    uint16_t getFogOffset() { return fogOffset; }
    uint8_t getFogTable(int index) { return fogTable[index]; }
    uint8_t getAlphaTestRef() { return alphaTestRef; }
    uint64_t hashTexture(_Polygon *polygon, bool palette, std::vector<uint16_t> &bases);
    bool textureBounds(_Polygon *polygon, int scale, int32_t bounds[4]);
    void prepareSoftware();
    void getSpan(int line, int polygonIndex, Span &span);
    void decodePaletteTable(_Polygon *polygon, uint32_t *table);
    void decodeTexture(_Polygon *polygon, uint32_t *out, int pitch, const uint32_t *table = nullptr);
    uint32_t *hardwareLine(int line) { return allocBuffers() ? &framebuffer[0][line * stride] : nullptr; }
    void setHardwareBuffer(uint32_t *buffer) { hardwareBuffer = buffer; }
    void setHardwareNative(uint32_t *buffer) { hardwareNative = buffer; }
    uint32_t *getHardwareTarget() { return hardwareTarget; }
    void hardwareReadsDone() { hardwareReading.store(false); }
    void finishSoftwareFrame();
    bool reserveTiledTarget();
    uint32_t *shareHardwareFrame(bool &tiled);
    void forgetHardwareRows(int first, int count);
#ifdef FRAME_CAPTURE
    uint32_t captureId = 0; // The current 3D frame's ID for frame capture
#endif
    void hardwareNativeRows(uint8_t rows) { hardwareRows.store(rows, std::memory_order_release); }
    void hardwareDone() { hardwareRows.store(192, std::memory_order_release); }
#ifdef GPU_DUMP
    void softwareFrame(uint32_t *out);
    std::string dumpLayerPath; // Where to save the next finished 3D layer
#endif

    void writeDisp3DCnt(uint16_t mask, uint16_t value);
    void writeEdgeColor(int index, uint16_t mask, uint16_t value);
    void writeClearColor(uint32_t mask, uint32_t value);
    void writeClearDepth(uint16_t mask, uint16_t value);
    void writeClearImageOffset(uint16_t mask, uint16_t value);
    void writeFogColor(uint32_t mask, uint32_t value);
    void writeFogOffset(uint16_t mask, uint16_t value);
    void writeFogTable(int index, uint8_t value);
    void writeAlphaTestRef(uint8_t value);
    void writeToonTable(int index, uint16_t mask, uint16_t value);

private:
    friend struct LinearStepper;
    Core *core;

    // Changed only while paused at V-blank.
    int scale;
    int stride;
    void finishRendering();
    bool hardwareFrame = false; // Whether the current frame is being rendered by the hardware renderer
    // Only the 2D engine can read a prefix of the native image.
    // 192 also signals that the entire high-resolution target is ready.
    std::atomic<uint8_t> hardwareRows{192};
    uint32_t *hardwareBuffer = nullptr; // Where a hardware renderer leaves its frames instead, with rows stride pixels apart
    uint32_t *hardwareNative = nullptr; // Where it also leaves high-res frames at the DS's resolution, with lines 256 apart
    void releaseTarget();
    uint32_t *tiledTarget = nullptr; // Reserved pool reference, never read as linear scanlines
    uint32_t *hardwareTarget = nullptr; // Pooled output held until the next render, shared with the UI
    std::atomic<bool> hardwareReading{false}; // Whether the hardware renderer is still reading VRAM for the current frame

    // Get where a finished scanline is, which can be in the hardware renderer's own buffer
    uint32_t *lineData(int line) {
        if (hardwareFrame && hardwareBuffer) return &hardwareBuffer[line * stride];
        return framebuffer[0] ? &framebuffer[0][line * stride] : blankLine;
    }
    // Allocate the software layers once on first use, large enough for every scale.
    uint32_t *softwareBuffers = nullptr;
    size_t softwareBytes = 0;
    uint32_t *framebuffer[2] = {};
    int32_t *depthBuffer[2] = {};
    uint32_t *attribBuffer[2] = {};
    uint8_t *stencilBuffer = nullptr;
    static uint32_t blankLine[256 * 4]; // Returned for scanlines before any buffers exist, as transparent pixels
    bool allocBuffers();
    bool stencilClear[256 * 4] = {};

    int polygonTop[2048] = {};
    int polygonBot[2048] = {};
    int32_t polygonTexBounds[2048][4] = {};
    std::vector<uint16_t> linePolygons;
    int lineStarts[192 * 4 + 1] = {};

    uint8_t activeThreads = 0;
    std::vector<WorkerThread*> threads;
    Atomic32<int> ready[192 * 4];

    uint16_t disp3DCnt = 0;
    Atomic32<int> ramOverflow{0}; // Set by the geometry worker when it runs on another thread
    uint16_t edgeColor[8] = {};
    uint32_t clearColor = 0;
    uint16_t clearDepth = 0x7FFF; // Starts at the farthest depth, which games that never set it rely on
    uint16_t clearImageOffset = 0; // Where the clear images start, X in the low byte and Y in the high byte
    uint32_t fogColor = 0;
    uint16_t fogOffset = 0;
    uint8_t fogTable[32] = {};
    uint8_t alphaTestRef = 0;
    uint16_t toonTable[32] = {};

    static uint32_t rgba5ToRgba6(uint32_t color);

    uint32_t *getLine1(int line, int nativeLine = -1);

    void drawThreaded(int thread);
    void drawScanline1(int line);
    void finishScanline(int line);

    uint8_t *getTexture(uint32_t address);
    uint8_t *getPalette(uint32_t address);

    static uint32_t interpolateLinear(uint32_t v1, uint32_t v2, uint32_t x1, uint32_t x, uint32_t x2);
    static uint32_t interpolateZEdge(uint32_t z1, uint32_t z2, int32_t x, int32_t length);
    static uint32_t interpolateLinRev(uint32_t v1, uint32_t v2, uint32_t x1, uint32_t x, uint32_t x2);
    static uint32_t interpolateFactor(uint32_t factor, uint32_t shift, uint32_t v1, uint32_t v2);
    static uint32_t interpolateColor(uint32_t c1, uint32_t c2, uint32_t x1, uint32_t x, uint32_t x2);
    static uint32_t blendColor(uint32_t c1, uint32_t c2, uint32_t a);

    uint32_t readTexture(_Polygon *polygon, int s, int t);
    void drawPolygon(int line, int polygonIndex);
    template <bool wBuffer, bool antiAlias, bool textured> void drawSpan(const Span &span);
};
