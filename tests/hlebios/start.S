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

@ Entry points and the SWI caller of the GBA BIOS test ROM. Both entry points keep the registers exactly as whatever
@ started the ROM left them, for the SoftReset tests

    .equ SAVE, 0x3007E00        @ The caller's registers while a SWI runs, in the part of on-chip WRAM nothing clears
    .equ OUT, 0x3007E40         @ Registers after the SWI, before they're copied out
    .equ SWI_SP, 0x3007F00      @ The stack RegisterRamReset gets, where it can't clear it
    .equ SWI_SP_OTHER, 0x2038000 @ The stack every other function gets, so deeper ones can't reach SAVE
    .equ KEEP, 0x203C000        @ Results, stack and state, copied away while RegisterRamReset clears on-board WRAM
    .equ KEEP_COPY, 0x3000000

    .section .text.start, "ax"
    .arm
    .global _start
_start:
    b entry
    .space 0xC0 - 4             @ The header, filled in by gbafix

entry:
    stmdb sp, {r0-r14}          @ The registers the ROM was started with, under the stack pointer it was given
    sub r0, sp, #60
    mov r2, #0
    b common

    .global ramEntry
ramEntry:                       @ Reached from the copy of ramStub at 0x2000000, which already stored the registers
    sub r0, sp, #60
    mov r2, #1
common:
    mrs r1, cpsr
    ldr sp, =0x203FF00
    bl start                    @ start(registers, cpsr, fromRam) never returns
1:  b 1b

    .global ramStub, ramStubEnd
ramStub:                        @ Copied to 0x2000000 for SoftReset with its flag set, which starts there
    stmdb sp, {r0-r14}
    ldr pc, [pc, #-4]
    .word ramEntry
ramStubEnd:

@ The interrupt handler the IntrWait tests use, which the BIOS calls in IRQ mode: it acknowledges what's requested
@ and enabled, and adds it to the BIOS's flags at 0x3007FF8 as games must
    .global irqHandler
    .type irqHandler, %function
irqHandler:
    mov r0, #0x4000000
    ldr r1, [r0, #0x200]
    and r1, r1, r1, lsr #16
    add r0, r0, #0x200
    strh r1, [r0, #2]
    ldr r2, =0x3007FF8
    ldrh r3, [r2]
    orr r3, r3, r1
    strh r3, [r2]
    bx lr

@ The CGB routines the sound tests give the work area, which log each call in on-board WRAM at 0x2017000: a count,
@ then a running hash of the arguments; MidiKeyToCgbFreq gives a value made from its arguments
    .global cgbSound, cgbOscOff, cgbFreq
    .type cgbSound, %function
cgbSound:
    mov r1, #0
    mov r2, #0
    b cgbLog
    .type cgbOscOff, %function
cgbOscOff:
    mov r1, #0x100
    mov r2, #0
    b cgbLog
    .type cgbFreq, %function
cgbFreq:
    add r3, r2, r1, lsl #8
    add r3, r3, r0, lsl #24
    push {r3, lr}
    bl cgbLog
    pop {r0, lr}
    bx lr
cgbLog:                         @ r0-r2: arguments
    ldr r12, =0x2017000
    ldr r3, [r12]
    add r3, r3, #1
    str r3, [r12]
    ldr r3, [r12, #4]
    eor r3, r3, r0
    add r3, r3, r1, lsl #3
    eor r3, r3, r2, ror #7
    ldr r0, =0x01000193
    mul r3, r0, r3
    str r3, [r12, #4]
    bx lr

@ void banked(unsigned mode, unsigned *out): the stack pointer, link register and saved status of a mode
    .global banked
banked:
    mrs r2, cpsr
    bic r3, r2, #0x1F
    orr r3, r3, r0
    msr cpsr_c, r3
    str sp, [r1]
    str lr, [r1, #4]
    mrs r3, spsr
    str r3, [r1, #8]
    msr cpsr_c, r2
    bx lr

@ void swiCall(unsigned number, unsigned *regs, int keep): runs a SWI with r0-r12 from regs, then gives r0-r12 and
@ the CPSR back in regs; with keep set, on-board WRAM's last 16KB is saved in on-chip WRAM around it
    .global swiCall
swiCall:
    ldr r3, =SAVE
    stmia r3, {r1, r2, r4-r11, sp, lr}
    cmp r2, #0
    blne keepSave
    ldr r3, =stubs
    add r3, r3, r0, lsl #3
    ldr r4, =SAVE + 0x30
    str r3, [r4]
    cmp r0, #1
    ldreq sp, =SWI_SP
    ldrne sp, =SWI_SP_OTHER
    ldmia r1, {r0-r12}
    ldr lr, =SAVE + 0x30
    ldr pc, [lr]
back:
    ldr sp, =OUT
    stmia sp, {r0-r12}
    mrs r0, cpsr
    str r0, [sp, #52]
    ldr r3, =SAVE
    ldr r2, [r3, #4]
    cmp r2, #0
    blne keepRestore
    ldr r3, =SAVE
    ldmia r3, {r1, r2, r4-r11, sp, lr}
    ldr r0, =OUT
    mov r2, #14
1:  ldr r3, [r0], #4
    str r3, [r1], #4
    subs r2, r2, #1
    bne 1b
    bx lr

keepSave:
    ldr r2, =KEEP
    ldr r3, =KEEP_COPY
    b copy16k
keepRestore:
    ldr r2, =KEEP_COPY
    ldr r3, =KEEP
copy16k:                        @ Copies 16KB from r2 to r3, using r4 and r5, which the caller has saved
    mov r4, #0x1000
1:  ldr r5, [r2], #4
    str r5, [r3], #4
    subs r4, r4, #1
    bne 1b
    bx lr

stubs:
    .irp n, 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42
    swi #(\n << 16)
    b back
    .endr
    .pool
