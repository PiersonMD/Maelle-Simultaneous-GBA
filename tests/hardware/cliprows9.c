// Settles which texture row lands on each screen row when a textured quad is clipped at the top or bottom of the screen.
// The quad is Mario & Luigi: Bowser's Inside Story's credits line (issue #61), with the clip coordinates the game gives it,
// moved a step at a time from below the screen to above it; each step is captured and its rows saved
#include <stdio.h>
#include <nds.h>
#include "screen.h"
#include "cliprows.h"

#define IO(a) (*(volatile unsigned*)(a))
#define IO16(a) (*(volatile unsigned short*)(a))
#define IO8(a) (*(volatile unsigned char*)(a))
#define LINE IO16(0x04000006)
#define DISP3DCNT IO16(0x04000060)
#define DISPCAPCNT IO(0x04000064)
#define GXSTAT IO(0x04000600)
#define MTX_MODE IO(0x04000440)
#define MTX_IDENTITY IO(0x04000454)
#define MTX_LOAD_4X4 IO(0x04000458)
#define COLOR IO(0x04000480)
#define TEXCOORD IO(0x04000488)
#define VTX_16 IO(0x0400048C)
#define POLYGON_ATTR IO(0x040004A4)
#define TEXIMAGE_PARAM IO(0x040004A8)
#define BEGIN_VTXS IO(0x04000500)
#define END_VTXS IO(0x04000504)
#define SWAP_BUFFERS IO(0x04000540)
#define VIEWPORT IO(0x04000580)
#define CLEAR_COLOR IO(0x04000350)
#define CLEAR_DEPTH IO16(0x04000354)
#define CAPTURE ((volatile unsigned short*)0x06860000)

static unsigned char block[R_TOTAL] __attribute__((aligned(32)));

static void nextFrame(void) { while (LINE == 192); while (LINE != 192); }

static void vertex(int x, int y, int w, int t) {
    // A vertex at the origin takes the position matrix's last row as its clip coordinates, with no rounding
    static const int identity[12] = { 0x1000, 0, 0, 0, 0, 0x1000, 0, 0, 0, 0, 0x1000, 0 };
    for (int i = 0; i < 12; i++) MTX_LOAD_4X4 = identity[i];
    MTX_LOAD_4X4 = x;
    MTX_LOAD_4X4 = y;
    MTX_LOAD_4X4 = 0;
    MTX_LOAD_4X4 = w;
    TEXCOORD = (unsigned)t << 16;
    VTX_16 = 0;
    VTX_16 = 0;
}

static void sendQuad(const struct sweep *s, int step) {
    // As in the game: the top edge at T 0 and the bottom one 16 rows of texture lower, across the whole screen
    MTX_MODE = 0;
    MTX_IDENTITY = 0;
    MTX_MODE = 1;
    VIEWPORT = 0xBFFF0000;
    POLYGON_ATTR = 0x001F00C0;
    TEXIMAGE_PARAM = s->textured ? 7 << 26 | 1 << 23 : 0; // Direct color, 8x16, from the start of texture memory
    int w = s->w;
    int top = -w + (int)(((long long)step * s->num * 2 + s->den) / (s->den * 2)); // Rounded to nearest, as the game has it
    int bottom = top - s->height;
    // Top left, top right, bottom right, bottom left, or the other way round
    const int xs[4] = { -w, w, w, -w }, ys[4] = { top, top, bottom, bottom }, ts[4] = { 0, 0, 256, 256 };
    BEGIN_VTXS = 1;
    for (int i = 0; i < 4; i++) {
        int v = s->reversed ? 3 - i : i;
        COLOR = v < 2 ? s->top : s->bottom;
        vertex(xs[v], ys[v], w, ts[v]);
    }
    END_VTXS = 0;
}

static void run(int sweep, int step) {
    // Magenta behind the colors, which none of them reach, so black still shows as drawn
    CLEAR_COLOR = sweeps[sweep].textured ? 0 : CLEAR_MAGENTA;
    sendQuad(&sweeps[sweep], step);
    SWAP_BUFFERS = 0;
    while (GXSTAT & (1 << 27)); // Busy until the swap at the next V-blank
    // Capture only the 3D, 256x192, into VRAM D, starting at the next frame
    nextFrame();
    DISPCAPCNT = 1u << 31 | 1 << 24 | 3 << 20 | 3 << 16 | 16;
    while (DISPCAPCNT & (1u << 31));
    unsigned char *out = &block[R_ROWS + (sweep * STEPS + step) * 192 * COLUMNS];
    for (int y = 0; y < 192; y++) {
        if (!sweeps[sweep].textured) {
            for (int c = 0; c < 2; c++) {
                unsigned short p = CAPTURE[y * 256 + columns[c]] & 0x7FFF;
                out[y * COLUMNS + c * 2] = p;
                out[y * COLUMNS + c * 2 + 1] = p >> 8;
            }
            continue;
        }
        for (int c = 0; c < 2; c++) {
            unsigned short p = CAPTURE[y * 256 + columns[c]];
            out[y * COLUMNS + c] = (p & 0x8000) ? (p & 31) : 0; // The texture row + 1, or 0 for nothing
        }
        out[y * COLUMNS + 2] = out[y * COLUMNS + 3] = 0;
    }
}

int main(void) {
    // 3D on the main engine, shown on the top screen, and text on the sub engine at the bottom
    IO(0x04000304) = 0x820F;
    screenInitSub();

    // The texture: 8x16 direct color, each row red = its number + 1, with full green so no row is black
    IO8(0x04000240) = 0x80;
    volatile unsigned short *texture = (volatile unsigned short*)0x06800000;
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 8; x++) texture[y * 8 + x] = 0x8000 | 31 << 5 | (y + 1);
    IO8(0x04000240) = 0x83; // VRAM A as texture slot 0
    IO8(0x04000243) = 0x80; // VRAM D for captures
    IO(0x04000000) = 0x00010108; // Graphics, BG0 on and 3D
    DISP3DCNT = 1 | 1 << 12 | 1 << 13; // Textures on
    CLEAR_COLOR = 0;
    CLEAR_DEPTH = 0x7FFF;
    IO(0x04000600) = 1 << 15; // Clear any matrix stack error
    IO(&block[R_MAGIC0]) = CLIP_MAGIC0;
    IO(&block[R_MAGIC1]) = CLIP_MAGIC1;
    IO(&block[R_SCFG9]) = IO(0x04004008);

    textRow = textColumn = 0;
    text("MAELLE CLIPPED ROWS TEST", WHITE);
    newLine();
    text("RUNNING", YELLOW);
    newLine();

    // The first frame after starting can come out wrong in an emulator, so one is drawn and left out
    run(0, 0);
    for (int s = 0; s < SWEEPS; s++)
        for (int i = 0; i < STEPS; i++) {
            IO(&block[R_STEP]) = s * STEPS + i;
            textRow = 2;
            textColumn = 0;
            text("SWEEP ", YELLOW);
            number(s + 1, YELLOW);
            text(" STEP ", YELLOW);
            number(i, YELLOW);
            text("   ", YELLOW);
            run(s, i);
        }
    IO(&block[R_STATUS]) = STATUS_DONE;

    // Save the whole block, which tests/hardware/cliprows.py explains
    textRow = 1;
    textColumn = 0;
    text("DONE, SAVING", YELLOW);
    newLine();
    const char *where = "";
    FILE *file = openSave("maelle-cliprows.bin", &where);
    int good = file && fwrite(block, 1, R_TOTAL, file) == R_TOTAL;
    if (file && fclose(file) != 0) good = 0;
    textRow = 1;
    textColumn = 0;
    text(!file ? "DONE, NOT SAVED" : !good ? "DONE, SAVE FAILED" : "DONE, SAVED ", good ? GREEN : RED);
    if (good) text(where, GREEN);
    newLine();
    while (1) threadWaitForVBlank();
}
