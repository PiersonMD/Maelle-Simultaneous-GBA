// Copyright 2026 michyprima
// The ARM9's side of the DS BIOS test: results at 0x2200000
#include <nds.h>
void runTests(volatile unsigned *out);
int main(void) {
    runTests((volatile unsigned*)0x2200000);
    armDCacheFlushAll();
    while (1) threadWaitForVBlank();
}
