@ Copyright 2026 michyprima
@
@ This file is part of Maelle.
@
@ Maelle is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as
@ published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.
@
@ Maelle is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty
@ of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
@
@ You should have received a copy of the GNU General Public License along with Maelle. If not, see
@ <https://www.gnu.org/licenses/>.

@ How the HLE BIOS runs the functions it has as code of its own (see build.sh): the emulator takes the SWI as a real
@ exception and jumps to the function's entry here, in supervisor mode with the return address in LR and the caller's
@ state saved. Like the real BIOSes, the entry saves r11, r12 and LR, runs the function in system mode with the
@ caller's IRQ setting and r2 kept, then returns to the caller's mode

    .arm
    .section .text.entry, "axR"

    .macro swi_entry number, function
    .global swi_\number
    .type swi_\number, %function
swi_\number:
    push {r11, r12, lr}
    ldr r12, =\function
    b dispatch
    .endm

    .global dispatch
    .type dispatch, %function
dispatch:
    mrs r11, spsr
    push {r11}
    and r11, r11, #0x80
    orr r11, r11, #0x1F
    msr cpsr_fc, r11
    push {r2, lr}
    mov lr, pc
    bx r12
    pop {r2, lr}
    mov r12, #0xD3
    msr cpsr_fc, r12
    pop {r11}
    msr spsr_fc, r11
    pop {r11, r12, lr}
    movs pc, lr

#ifdef TARGET_GBA
    swi_entry 1A, soundDriverInit
    swi_entry 1B, soundDriverMode
    swi_entry 1C, soundMain
    swi_entry 1D, soundDriverVSync
    swi_entry 1E, soundChannelClear
    swi_entry 20, mplayOpen
    swi_entry 21, mplayStart
    swi_entry 22, mplayStop
    swi_entry 23, mplayContinue
    swi_entry 24, mplayFadeOut
    swi_entry 28, soundDriverVSyncOff
    swi_entry 29, soundDriverVSyncOn
    swi_entry 2A, soundGetJumpList

@ u32 callWithR11(u32 function, u32 argument, u32 r11): calls a routine with one argument and r11 as given, which the
@ BIOS's MPlayMain stores as a status in one case (see sound.c)
    .global callWithR11
    .type callWithR11, %function
callWithR11:
    push {r4, lr}
    mov r4, r11
    mov r11, r2
    mov r12, r0
    mov r0, r1
    mov lr, pc
    bx r12
    mov r11, r4
    pop {r4, lr}
    bx lr
#endif

    .pool

#ifdef TARGET_GBA
    .thumb
@ The sound driver's entries that need r11 as the BIOS leaves it, passed on to their C bodies
    .global soundMain, mplayMain, dummy
    .type soundMain, %function
    .thumb_func
soundMain:
    mov r0, r11
    ldr r1, =soundMainBody
    bx r1
    .type mplayMain, %function
    .thumb_func
mplayMain:
    mov r1, r11
    ldr r2, =mplayMainBody
    bx r2
    .type dummy, %function
    .thumb_func
dummy:                          @ What the work area's routines are until a game sets its own
    bx lr
    .align 2
    .pool
#endif

#ifdef TARGET_DS
    swi_entry 12, lz77ByCallback16
    swi_entry 13, huffByCallback
    swi_entry 15, rlByCallback16
#endif

    .pool
