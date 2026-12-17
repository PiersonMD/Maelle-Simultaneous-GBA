// Fixed geometry, one swap per frame. The lower screen uses only the sub 2D engine.
#include "../rom/rom.h"
#include "../rom/font.h"

#define SUB ((volatile unsigned short*)0x06200000)
#define VRAM(bank) (*(volatile unsigned char*)(0x04000240 + (bank)))
#define VCOUNT REG16(0x04000006)
#define TEX ((6u << 26) | (3 << 20) | (3 << 23)) // 64 x 64 A5I3
enum { FLAT, TEXTURE, HALF, SHADOW };
static const struct { const char *name; int mode, layers; } cases[] = {
    {"OPAQUE BASELINE", FLAT, 0},
    {"FLAT X1", FLAT, 1}, {"FLAT X2", FLAT, 2}, {"FLAT X4", FLAT, 4}, {"FLAT X8", FLAT, 8},
    {"A5I3 X1", TEXTURE, 1}, {"A5I3 X2", TEXTURE, 2}, {"A5I3 X4", TEXTURE, 4}, {"A5I3 X8", TEXTURE, 8},
    {"FLAT X4 HALF HIDDEN", HALF, 4}, {"SHADOW X4 WITH MASKS", SHADOW, 4}
};
#define COUNT (int)(sizeof(cases) / sizeof(*cases))

static void label(int y, const char *s, unsigned color) {
    for (int i = 0; i < 38; i++) {
        int c = *s ? *s++ : ' ';
        for (int x = 0; x < 6; x++)
            for (int j = 0; j < 8; j++)
                SUB[(y+j)*256 + 14+i*6+x] = x < 5 && (font[c-32][x] & (1<<j)) ? color : 0x8000;
    }
}

static void vertex(int x, int y, int z) {
    REG32(0x04000488) = (x > 0 ? 1024 : 0) | (y > 0 ? 0 : 1024 << 16);
    REG32(0x0400048C) = (unsigned short)x | ((unsigned)y << 16);
    REG32(0x0400048C) = (unsigned short)z;
}

static void quad(int left, int right, int z, int id, int alpha, int mode, int color) {
    REG32(0x040004A4) = (id << 24) | (alpha << 16) | 0xC0 | (mode == SHADOW ? 0x30 : 0);
    REG32(0x040004A8) = mode == TEXTURE ? TEX : 0;
    REG32(0x04000500) = 1;
    REG32(0x04000480) = color;
    vertex(left, -4096, z);
    vertex(right, -4096, z);
    vertex(right, 4096, z);
    vertex(left, 4096, z);
    REG32(0x04000504) = 0;
}

static void draw(int index, int frame) {
    int mode = cases[index].mode;
    // Keep the opaque geometry identical, moving just the left half forward in the depth test.
    quad(-4096, 0, mode == HALF ? -2048 : 1024, 1, 31, FLAT, 0x3BFE ^ (frame & 1));
    quad(0, 4096, 1024, 1, 31, FLAT, 0x7EEA);
    if (frame < 6) {
        // 20 + index polygons for six frames identify each phase in an ordinary Maelle frame log.
        for (int i = 0; i < 18 + index; i++) quad(-4096, -3968, 2048, 2, 31, FLAT, 0);
    } else {
        for (int i = 0; i < cases[index].layers; i++) {
            // Mask fails depth on both halves. Its partner passes and has a different ID from the receiver.
            if (mode == SHADOW) quad(-4096, 4096, 2048, 0, 12, SHADOW, 0);
            // Distinct IDs allow repeated blending. Alpha below 31 avoids a second pass for opaque texels.
            quad(-4096, 4096, -128*i, i+2, mode == TEXTURE ? 24 : 12, mode, i & 1 ? 0x441F : 0x30C2);
        }
    }
    REG32(0x04000540) = 1;
}

void cpuMain(void) {
    REG32(0x04000304) = 0x820F;
    VRAM(0) = VRAM(4) = 0x80;
    for (int i = 0; i < 4096; i += 2) {
        unsigned alpha = ((i / 8) ^ (i / 512)) & 1 ? 8 : 24;
        REG16(0x06800000 + i) = (alpha << 3) * 0x101;
    }
    REG16(0x06880000) = 0x7FFF;
    VRAM(0) = VRAM(4) = 0x83; // Texture slot 0 and palette slot 0
    VRAM(2) = 0x84;
    for (int i = 0; i < 256*192; i++) SUB[i] = 0x8000;
    REG16(0x0400100E) = 0x4084;
    REG16(0x04001030) = REG16(0x04001036) = 256;
    REG32(0x04001000) = 0x10805;
    REG32(0x04000000) = 0x10108;
    REG16(0x04000060) = 0x19; // Textures, blending and AA (required for Maelle MSAA)
    REG32(0x04000350) = 31 << 16;
    REG32(0x04000354) = 0x7FFF;
    REG32(0x04000580) = 0xBFFF0000;
    for (int i = 0; i < 2; i++) {
        REG32(0x04000440) = i;
        REG32(0x04000454) = 0;
    }
    label(22, "MAELLE  /  TRANSLUCENT OVERDRAW", 0xFFFF);
    label(138, "A HOLD OR RESUME    B NEXT", 0xFFFF);
    int index = 0, frame = 0, held = 0, last = 0;
    for (;;) {
        while (VCOUNT == 192);
        while (VCOUNT != 192);
        int keys = ~REG16(0x04000130) & 3, pressed = keys & ~last;
        last = keys;
        if (pressed & 1) held ^= 1;
        if ((pressed & 2) || (!held && frame >= 126)) {
            index = (index + 1) % COUNT;
            frame = 0;
        }
        draw(index, frame);
        if (!frame || pressed) {
            label(68, cases[index].name, 0x83FF);
            label(90, held ? "HOLD" : "AUTO", 0x83E0);
        }
        frame++;
    }
}
