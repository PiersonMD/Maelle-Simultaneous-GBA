// Copyright 2026 michyprima
// The ARM7's side of the DS BIOS test: results at 0x2300000
#include <nds.h>
void runTests(volatile unsigned *out);
int main(void) {
    lcdSetIrqMask(DISPSTAT_IE_ALL, DISPSTAT_IE_VBLANK);
    irqEnable(IRQ_VBLANK);
    pmInit();
    runTests((volatile unsigned*)0x2300000);
    while (pmMainLoop()) threadWaitForVBlank();
    return 0;
}
