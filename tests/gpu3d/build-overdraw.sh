#!/bin/bash
# Reuse the replay ROM's startup and idle ARM7, keeping its binaries intact.
set -eu
cd "$(dirname "$0")"
tools=${DEVKITARM:-/opt/devkitpro/devkitARM}/bin/arm-none-eabi
out=build/overdraw
mkdir -p "$out"
common=(-O2 -Wall -Wextra -marm -nostdlib -nostartfiles -ffreestanding -fno-builtin
        -Wl,--no-warn-rwx-segments -T../rom/link.ld)
"$tools-gcc" "${common[@]}" -mcpu=arm946e-s -DARM9 -Wl,--defsym=BASE=0x02000000 -Wl,--defsym=STACKS=0x023F0000 \
    start.S overdraw.c -lgcc -o "$out/arm9.elf"
"$tools-gcc" "${common[@]}" -mcpu=arm7tdmi -Wl,--defsym=BASE=0x02180000 -Wl,--defsym=STACKS=0x0380E000 \
    start.S arm7.c -lgcc -o "$out/arm7.elf"
for cpu in arm9 arm7; do "$tools-objcopy" -O binary "$out/$cpu.elf" "$out/$cpu.bin"; done
python3 -I ../rom/make_rom.py "$out/arm9.bin" "$out/arm7.bin" "${1:-build/maelle-3d.nds}" "$out/overdraw.nds"
