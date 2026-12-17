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

// Renders DS 3D on the Wii U's GPU, as an alternative to the software renderer
// GX2 is shared with the UI, which holds gx2Mutex while it builds a frame

#pragma once

#include <cstdint>
#include <cstdio>
#include <mutex>

extern std::mutex gx2Mutex;
extern volatile uint32_t gpu3dStage, gpu3dFrames; // The renderer's step and frame count, for hang reports
extern char gpu3dDraw[512]; // The last draw sent, in GPU timeline builds, which wait for each draw, so a hang names it

// Appends a report of a hang to hang.txt with every thread's state, returning the file so more can be added
FILE *openHangReport(const char *reason);

void initGpu3D();
struct GX2Texture;
GX2Texture *createTiled3DTexture(uint32_t *data, int scale);

// Frees the textures the GPU 3D renderer keeps, once a game's core is gone
void dropGpu3DTextures();

// Around giving up the foreground with the core stopped: lets the GPU finish with the targets in MEM1, which the system
// takes meanwhile, and reserves them again once it's back
void releaseGpu3DForeground();
void acquireGpu3DForeground();

// What the GPU 3D renderer's memory holds, for the About screen: its targets, made at startup for 4x (some in MEM1), the multisampled
// ones once Multisample has been used, and decoded textures in use and pooled for reuse, with the pool's limit, which is
// set from the free heap when the first game runs (0 until then)
struct Gpu3DMemory {
    size_t targets = 0, targetsMem1 = 0, multisample = 0, textures = 0, textureCount = 0, pooled = 0, poolLimit = 0;
};
Gpu3DMemory gpu3DMemory();

// Set up the largest surface first. Smaller views borrow its storage with their own pitch and tiling.
struct GX2Surface;
// With mem1, a new image goes in MEM1 if there's room, see Gpu3DWiiU::acquireForeground for keeping it there
bool bindTargetImage(GX2Surface &surface, const GX2Surface *storage, bool mem1 = false);
