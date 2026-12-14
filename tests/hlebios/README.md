# HLE BIOS tests

Test ROMs that call BIOS functions with set inputs and keep what they give and change, run in the JIT harness once with
the real BIOS and once with the HLE BIOS, then compared word by word.

```
tests/hlebios/compare.sh <folder with gba_bios.bin and the DS system files> [frames]
tests/hlebios/ds/compare.sh <folder with bios7.bin, bios9.bin and firmware.bin> [frames]
```

Each script builds its ROM with devkitARM first (`build.sh`), and exits with a failure if anything differs. Both need
the real BIOS files, since what they check against is what the real BIOS does.

## GBA (`main.c`, `start.S`)

- Every BIOS function but Stop (it waits for a key), MultiBoot (it needs a link cable) and HardReset (it plays the
  intro): SoftReset to the cartridge and to on-board WRAM, RegisterRamReset with each flag on its own, none, and the
  register flags together; Halt, CustomHalt, IntrWait both ways and VBlankIntrWait through an interrupt handler; Div,
  DivArm, Sqrt, ArcTan and ArcTan2 over edge cases; CpuSet and CpuFastSet with odd counts and addresses and a source in
  the BIOS; BgAffineSet and ObjAffineSet; BitUnPack over every pair of widths; every decompressor and Diff filter;
  SoundBias; MidiKey2Freq and GetBiosChecksum. Each keeps every register the function gives back
- The sound driver: SoundDriverInit and SoundDriverMode, two channels started directly (looped and one-shot, the fixed
  rate type, each part of the envelope), CGB channels through routines that log their calls, then a four-track song
  using every sequence command, patterns nested past their limit, an endless repeat and EOT without its key, with
  MPlayStop, MPlayContinue and MPlayFadeOut, a second song that ends by itself, and the jump list's routines called
  through their pointers. Every frame keeps hashes of the mixing buffer, the channels, the player and its tracks;
  fields holding BIOS addresses are left out, since those differ between the BIOSes
- The state the boot starts the ROM in, including the serial port
- The serial port with nothing plugged in, which the BIOS's boot and RegisterRamReset set up: RCNT and SIOCNT in each mode
  and pin setup (read after a wait, since a pin no longer driven keeps its level for a moment), the JOY Bus registers,
  Normal transfers at both lengths and rates (their time in 512-cycle steps, what they leave and the interrupt request),
  one on the external clock, a Multi-Player start and a UART send. A GBA SP's results set the emulation (`gba_serial.cpp`)
- How many cycles each function takes, with the caller's own time included (`timing.py` names them): CpuSet and
  CpuFastSet of each kind and size, Div, DivArm, Sqrt, ArcTan and ArcTan2 on a few values, the affine functions, BitUnPack,
  every decompressor and filter on its data whole and cut to 3/4, 1/2 and 1/4, MidiKey2Freq, GetBiosChecksum and
  SoundBias. These aren't compared: `compare.sh` lists them side by side, and the HLE BIOS charges each function a time
  made from the steps of its loops, fitted to the real BIOS's (`gbaCosts` in `hle_bios.cpp`). To fit them again, print
  `gbaCost`'s counts, run `compare.sh`, and solve each function's base and step costs from the timing group by least
  squares

Results are grouped by markers (0x5EC70000 plus the group's number), which `compare.sh` and `results.py` name. Only
registers that can be read back are kept, since write-only and unused ones read as open bus on a GBA. The ROM has no RAM
for variables: everything lives at fixed addresses, since RegisterRamReset and SoftReset clear memory under it, and
`build.sh` fails if anything ends up in `.data` or `.bss`. BIOS functions other than RegisterRamReset run on a stack in
on-board WRAM, because the HLE BIOS's C code needs more stack than the BIOS's.

### On a real GBA

```
tests/hlebios/hardware.sh <folder with gba_bios.bin and the DS system files>
```

builds `build/hlebios-hw.gba` with the results of a run with the real BIOS built in, and checks that the ROM still gives
exactly those. Copy it to a flashcart with SRAM saves (the ROM carries the `SRAM_V113` tag) and run it on a GBA or GBA
SP. It runs by itself for about half a minute, then shows how many results match and the first differences, as the
group's number and offset, this GBA's word and the expected one. It also saves every result to SRAM; to list all the
differences from the flashcart's save file, followed by the times this GBA took next to the expected ones:

```
tests/hlebios/results.py <save file> [build/expected.bin] [all]
```

The expected results come from the BIOS in the system files folder, which for `gba_bios.bin` dumped from a DS is the DS's
GBA-mode BIOS. A GBA or GBA SP's differs in one byte, so GetBiosChecksum's r0 differs there: BAAE187F instead of
BAAE1880. On 2026-12-14 a GBA SP gave every other result as expected.

## DS (`ds/`)

Both CPUs run the same tests: the decompressors that read through callbacks (SWIs 0x12, 0x13 and 0x15) over LZ77,
Huffman and run-length data from `gen.py`, as given, with Open failing, with Close failing and with no Close, then
GetBootProcs and CustomHalt on the ARM7 and CustomPost on the ARM9. The ROM is built with calico, which takes exceptions
itself and passes SWIs on to the BIOS's SWI vector.

The HLE BIOS only implements these DS functions as guest code or new; the others it shares with the GBA where they're the
same, and keeps as they were otherwise.
