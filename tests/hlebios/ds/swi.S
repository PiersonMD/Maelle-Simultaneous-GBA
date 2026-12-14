@ Copyright 2026 michyprima
@ The DS BIOS's callback decompressors, called from THUMB as games do: r0 source, r1 destination, r2 parameter, r3
@ the callbacks
    .thumb
    .text
    .macro swi_function name, number
    .global \name
    .thumb_func
\name:
    swi \number
    bx lr
    .endm
    swi_function swiLz77Callback, 0x12
    swi_function swiHuffCallback, 0x13
    swi_function swiRlCallback, 0x15

@ void swiBootProcs(u32 *out): GetBootProcs' r0, r1 and r3
    .global swiBootProcs
    .thumb_func
swiBootProcs:
    push {r4, lr}
    mov r4, r0
    swi 0x1D
    str r0, [r4]
    str r1, [r4, #4]
    str r3, [r4, #8]
    pop {r4}
    pop {r0}
    bx r0

@ u32 swiCustomPostHalt(u32 r0, u32 r2): SWI 0x1F, CustomPost on the ARM9 and CustomHalt on the ARM7
    .global swiCustomPostHalt
    .thumb_func
swiCustomPostHalt:
    push {r4, lr}
    mov r2, r1
    swi 0x1F
    pop {r4}
    pop {r1}
    bx r1
