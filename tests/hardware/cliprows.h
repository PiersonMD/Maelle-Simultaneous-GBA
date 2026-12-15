// The layout of what the clipped rows test saves, shared with tests/hardware/cliprows.py

#define CLIP_MAGIC0 0x50494C43 // CLIP
#define CLIP_MAGIC1 0x34574F52 // ROW4
#define STATUS_DONE 0x454E4F44 // DONE

// Steps of a pixel each, in clip units of a third of 2 * W / 192, from the quad's top edge at the bottom of the screen to
// past its bottom edge at the top. A: the credits line as the game sends it, textured, with W 0x400000; B: the same with
// W 0x8000, so the two tell a difference in W apart from the clipping. C to H: a quad 64 pixels tall without a texture,
// with one color at the top and another at the bottom, which shows how the colors of clipped vertices are rounded: C red
// to green, D the same with the vertices sent in the opposite order, E green to red, F yellow to black (two channels the
// same way), G blue to red, H black to white. In A and B each row keeps the texture row at two columns; in C to H, the
// captured pixel at the left column, then at the right, as 16-bit words, magenta (the clear color) where nothing was drawn
#define SWEEPS 8
#define STEPS 257
#define COLUMNS 4

// Bytes into the block
#define R_MAGIC0 0
#define R_MAGIC1 4
#define R_STATUS 8
#define R_STEP 12
#define R_SCFG9 16
#define R_ROWS 32
#define R_TOTAL (R_ROWS + SWEEPS * STEPS * 192 * COLUMNS)

#ifdef ARM9
// The top edge moves by num / den clip units a step, and the quad is height units tall: 16 pixels, rounded as the game has
// it, or 64 for the colors; without a texture, the top and bottom vertices get the colors given
#define CLEAR_MAGENTA 0x7C1F
struct sweep { int w, num, den, height, textured, top, bottom, reversed; };
static const struct sweep sweeps[SWEEPS] = {
    { 0x400000, 131072, 3, 699051, 1, 0x7FFF, 0x7FFF, 0 },
    { 0x8000, 1024, 3, 5461, 1, 0x7FFF, 0x7FFF, 0 },
    { 0x400000, 131072, 3, 2796203, 0, 0x001F, 0x03E0, 0 },
    { 0x400000, 131072, 3, 2796203, 0, 0x001F, 0x03E0, 1 },
    { 0x400000, 131072, 3, 2796203, 0, 0x03E0, 0x001F, 0 },
    { 0x400000, 131072, 3, 2796203, 0, 0x03FF, 0x0000, 0 },
    { 0x400000, 131072, 3, 2796203, 0, 0x7C00, 0x001F, 0 },
    { 0x400000, 131072, 3, 2796203, 0, 0x0000, 0x7FFF, 0 },
};
static const int columns[2] = { 8, 247 };
#endif
