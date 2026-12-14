#!/bin/bash
# Builds the DS BIOS test ROM, build/hlebios-ds.nds
set -e
here=$(cd "$(dirname "$0")"; pwd)
dkp=${DEVKITPRO:-/opt/devkitpro}; tools=${DEVKITARM:-$dkp/devkitARM}/bin/arm-none-eabi
out=$here/build; mkdir -p "$out"
python3 -I "$here/../gen.py" "$out/data.h"
common="-Os -marm -D__NDS__ -I$out -I$dkp/calico/include -I$dkp/libnds/include -L$dkp/calico/lib -L$dkp/libnds/lib"
"$tools-gcc" $common -march=armv5te -mtune=arm946e-s -DARM9 -specs="$dkp/calico/share/ds9.specs" \
    "$here/swi.S" "$here/test.c" "$here/arm9.c" -lnds9 -lcalico_ds9 -o "$out/arm9.elf"
"$tools-gcc" $common -march=armv4t -mtune=arm7tdmi -DARM7 -specs="$dkp/calico/share/ds7.specs" \
    "$here/swi.S" "$here/test.c" "$here/arm7.c" -lnds7 -lcalico_ds7 -o "$out/arm7.elf"
"$dkp/tools/bin/ndstool" -c "$out/hlebios-ds.nds" -7 "$out/arm7.elf" -9 "$out/arm9.elf" \
    -b "$dkp/calico/share/nds-icon.bmp" "Maelle BIOS test;Callback decompressors;" > /dev/null
echo "Built $out/hlebios-ds.nds"
