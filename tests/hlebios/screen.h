// Copyright 2026 michyprima
// Text in mode 3 for the GBA BIOS test ROM: a 3x5 font drawn at twice the size, 30 columns by 13 rows

static const unsigned short font[] = {
    // 0-9
    0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF,
    // A-Z
    0x2BED, 0x6BAE, 0x3923, 0x6B6E, 0x79A7, 0x79A4, 0x396B, 0x5BED, 0x7497, 0x126A, 0x5BAD, 0x4927, 0x5FED, 0x6B6D,
    0x2B6A, 0x6BA4, 0x2B73, 0x6BAD, 0x388E, 0x7492, 0x5B6F, 0x5B6A, 0x5BFD, 0x5AAD, 0x5A92, 0x72A7,
};

#define WHITE 0x7FFF
#define GREEN 0x03E0
#define RED 0x001F
#define GREY 0x4210

static void drawGlyph(int column, int row, unsigned short bits, unsigned short color) {
    volatile unsigned short *screen = (volatile unsigned short*)0x6000000;
    for (int y = 0; y < 5; y++)
        for (int x = 0; x < 3; x++)
            if (bits & (1 << (14 - y * 3 - x)))
                for (int dy = 0; dy < 2; dy++)
                    for (int dx = 0; dx < 2; dx++)
                        screen[(row * 12 + 1 + y * 2 + dy) * 240 + column * 8 + x * 2 + dx] = color;
}

static void drawChar(int column, int row, char c, unsigned short color) {
    unsigned short bits = 0;
    if (c >= '0' && c <= '9') bits = font[c - '0'];
    else if (c >= 'A' && c <= 'Z') bits = font[10 + c - 'A'];
    else if (c == ':') bits = 0x0410;
    else if (c == '+') bits = 0x05D0;
    else if (c == '-') bits = 0x01C0;
    else if (c == '/') bits = 0x12A4;
    if (bits) drawGlyph(column, row, bits, color);
}

// The ROM has no RAM for variables, so the text position lives at fixed addresses in on-board WRAM
#define textColumn (*(volatile int*)0x2015010)
#define textRow (*(volatile int*)0x2015014)

static void text(const char *s, unsigned short color) {
    while (*s) drawChar(textColumn++, textRow, *s++, color);
}

static void hex(unsigned value, int digits, unsigned short color) {
    for (int i = digits - 1; i >= 0; i--)
        drawChar(textColumn++, textRow, "0123456789ABCDEF"[(value >> (i * 4)) & 0xF], color);
}

static void number(unsigned value, unsigned short color) {
    char digits[10];
    int n = 0;
    do digits[n++] = '0' + value % 10; while (value /= 10);
    while (n) drawChar(textColumn++, textRow, digits[--n], color);
}
