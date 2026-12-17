# 3D replay ROM

Draws one frame's polygons on a real DS with exactly the coordinates a game gave them, and captures what the 3D engine really
outputs, to compare pixel by pixel with Maelle. The polygons are from Zelda: Spirit Tracks' opening tunnel, where Maelle draws a
bright line along the ground that a real DS doesn't. Textures aren't replayed, so polygons keep only their vertex colors.

## Running it

Copy `build/maelle-3d.nds` to a flashcart and start it. After a moment it shows the first scene.

| Button | What it does |
|---|---|
| A | Next scene |
| B | Zoom in 4 times, on the spot the scene was made with, or else the first streak if there is one |

| Scene | Drawn with |
|---|---|
| 1 As in the game | The game's anti-aliasing, edge marking and fog |
| 2 Anti-aliasing off | The same without anti-aliasing |
| 3 Only anti-aliasing | No edge marking or fog |
| 4 Black over white | Only the black lining, in front of a plain white wall, with anti-aliasing |

`STREAKS` counts lines at least 4 pixels long and one pixel high that are bright between dark rows. The third line says where the
images were saved: `MAELLE-3D.BIN` in the root of the card, or the save chip it used. If it says `NOT SAVED`, take photos of each scene, zoomed too.

In Maelle on the Wii U it runs too, and falls back to the save chip, so the captures end up in `maelle-3d.sav` next to the ROM, in the same format. It captures once at startup, so choose the renderer before starting it.

## Comparing

`compare.py` needs the same file from Maelle, which is the captures at `0x02200000` in main RAM after 70 frames, in the same format:

```
tests/gpu3d/compare.py maelle-3d.bin <from Maelle> <folder for images>
```

## Building it

```
tests/gpu3d/build.sh <any DS ROM, for the logo> [polygon dump] [marked] [zoom=X,Y]
```

It needs devkitARM and devkitPro's `libfat-gba`. Without a dump, it keeps the current `scene.h`. A dump comes from the Mac harness,
recording each polygon as `gen_scene.py` describes. `marked` also keeps solid polygons whose texture makes them translucent,
such as shadows, drawing them red at alpha 30, so they're drawn after the solid ones as in the game and where they pass the
depth test shows red. `zoom=X,Y` makes B zoom on the 64x48 pixels from there. Pokémon Black 2's door scene was built with
`marked zoom=3,84`; on a DSi it was run from TWiLight, which gives homebrew neither DLDI nor a save chip, so it takes photos.

## How it replays them

A vertex at the origin takes the last row of the position matrix as its clip coordinates, unrounded, so each vertex loads a matrix
with the game's X, Y, Z and W there, under an identity projection. Clipping and everything after then run on the DS as usual. Polygons are drawn separately rather than in strips, with culling off, since the list only has ones that weren't culled.

## Translucent overdraw benchmark

Run `tests/gpu3d/build-overdraw.sh /absolute/path/to/logo-source.nds` with devkitARM. Omitting the path reuses the built
replay ROM. After a normal Wii U build has supplied the manual and MiGoomba, run `python3 tests/gpu3d/build-logger.py`.
The ROM goes in `tests/gpu3d/build/overdraw/`. All logger modes use the same `build-wiiu-benchmark/maelle-relay.wuhb` package and Maelle Benchmark launcher entry.

1. Launch Maelle Benchmark. Select GPU 3D at 2×, 3× or 4× with Multisample and disable frameskip.
   Use a separate launch and log for each scale. The report identifies the scale and rejects mixed samples.
2. Open `overdraw.nds`. Leave it on AUTO through two returns to OPAQUE BASELINE, then wait at least three more seconds
   for the log writer. Each loop lasts 1,386 emulated frames (about 23 seconds at full speed). A holds or resumes a
   scene and B advances for visual inspection. Leave the controls alone for timing.
3. Before reopening the logger, retrieve `/wiiu/apps/maelle/overdraw.bin` from the SD card and run
   `python3 tests/gpu3d/overdraw.py overdraw.bin`. The app starts a fresh file on launch.

Each phase starts with six marker frames of 20–30 polygons, then 120 workload frames. The report takes the middle
100 workload frames, tolerating 4–7 logged marker frames or a log ending just after the sample window. F/R counts
frame and renderer windows independently because the two threads flush separately. Render measures elapsed time inside
the Wii U 3D renderer, including GPU waits. Work measures emulator time excluding the display wait. Both are medians,
overlap and cannot be summed. FPS includes the display wait. P99 and the budget column use work time.

Compare flat and A5I3 slopes across 1, 2, 4 and 8 layers. Half hidden keeps the four flat layers and moves the left
half of the background in front. Shadow adds one depth-failing mask per layer to the same four-layer blend. A5I3
alternates two nonzero alpha values and keeps polygon alpha below full to avoid splitting opaque texels into a separate
pass. Four layers approximate the projected area of the Mario Kart spike. They do not establish which game effect,
texture format or shader caused it.

### Comparing alpha and stencil changes

Build with `python3 tests/gpu3d/build-logger.py --layers`. This applies `layers.patch` only inside the temporary
build tree. Launch Maelle Benchmark with the same ROM at 4× Multisample with frameskip off. Retrieve `/wiiu/apps/maelle/layers.bin`
before launching the app again and run `python3 tests/gpu3d/layers.py layers.bin`.

The test alternates the current renderer, skipping the zero alpha cutoff on flat translucent colors, skipping
redundant stencil operations, and both changes. Stencil skips require either unique translucent IDs on triangles
or rectangles with single coverage throughout the color pass, or a shadow whose own ID could not be in stencil.
The depth test and blending stay enabled. Cases with no applicable change serve as controls.

Each mode runs for eight frames. In each modified block the last frame is rendered a second time with the original
draws. The logger compares the 4× and native buffers byte for byte before publishing the reference. The report
checks that the expected paths ran, rejects mismatches and excludes the replay slot and the next two frames from
timings. Use renderer medians for this experiment. Replays affect displayed FPS.

### Testing mixed scenes in Mario Kart DS

Use `python3 tests/gpu3d/build-logger.py --race` to package the gameplay trial in the same Maelle Benchmark slot.
Run Mario Kart DS at 4× Multisample with frameskip off. Include the starting grid and a normal race. Retrieve
`/wiiu/apps/maelle/race.bin` before reopening the app and run `python3 tests/gpu3d/race.py race.bin`.

Four-frame blocks alternate in ABBA order. Only the multisample color pass changes. The test skips stencil on
independent layers at the end of a scene even when earlier draws use shadows. On a transparent clear it instead
reserves bit 5 for untouched samples, keeping bit 7 for shadow masks. This needs strict depth and at most 31
distinct IDs for translucent and shadow comparisons. Other opaque IDs share code zero. The attribute pass retains
the original IDs. Both paths can omit a shadow's self-rejection draw if its ID has never been written.

Type 16 entries precede renderer timings and give the frame sequence, projected translucent area in thousandths
of a screen excluding masks, and three 10-bit skip counts. The analyzer rejects mismatched comparisons, reports
coverage by path and pairs nearby frames of similar load. These pairs are approximate. Only the native and 4×
replay checks use the exact same scene. Watch the number of verified frames per path when interpreting results.

### Comparing 2× and 3× pipelines

Build with `python3 -B tests/gpu3d/build-logger.py --scales`. This replaces the local Maelle Benchmark package.
It instruments a temporary tree and uses the existing manual and MiGoomba from a normal build.

1. Launch Maelle Benchmark and load an active DS 3D scene, ideally from a state. Loading a state or resuming
   restarts the sequence. The test selects hardware rendering, disables frameskip and overrides scale and AA
   during gameplay. Leave the game running without opening menus.
2. Watch for six notices. Each AA setting (Off, DS-style, Multisample) runs first at 2× and then at 3×.
   The 9,216 emulated frames take at least 154 seconds. Verification can cause brief stutters.
3. After the completion notice the new 3× MSAA path keeps running. Leave this going for several minutes
   to check for drift. Allow at least three seconds for the periodic writer before closing the game.
4. Save `/wiiu/apps/maelle/scales.bin` before restarting the app. Run `python3 -B tests/gpu3d/scales.py scales.bin`.
   Use separate logs for Pokémon Black 2 at Press Start, Mario Kart DS during a race and overdraw.nds on AUTO.
   A game must request AA for the AA modes to engage. Capture and edge coverage depend on the scene.

Each phase lasts 1,536 frames. On frames 32–63 the renderer replays the same input through both paths before
publishing rows. The comparison covers packed high-resolution pixels, native readback and the rows available
at early fences. Tiled images go through the renderer's pack shader for comparison. Each replay keeps the
baseline image alongside the pooled output for the UI, including captures that retain that frame. The UI
compares both composed DS screens before display filtering, expanding native 2D pixels by integer repetition.
It uses the same 2D input for both passes. A capture whose source was never replayed is excluded. Zero capture
checks means that feature still needs exercise. A check value of 0xffffffff marks an unavailable comparison.

Timing starts at frame 128. Groups of four 32-frame blocks use baseline, new, new, baseline order. The report
drops the first three and last frame of each block, reports mean work, median render, P99 work, late frames,
UI repeats, skipped frame IDs and FPS. The two paths share the texture cache and decoded alpha metadata.
Nearby render pairs have equal polygon counts and matching AA, edge, fog and bitmap states. Their scenes may
still differ. Negative paired deltas favor the new path. Endurance rows cover up to 1,800 frames at a time
after a six-second settling period. The analyzer selects the longest uninterrupted session and exits nonzero
for failed comparisons or incomplete coverage. Run `python3 -B tests/gpu3d/test_scales.py` for host checks.
