#!/usr/bin/env python3
"""Update the reusable Maelle Benchmark package in a temporary tree, leaving release sources untouched."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import argparse

parser = argparse.ArgumentParser(description=__doc__)
modes = parser.add_mutually_exclusive_group()
modes.add_argument('--layers', action='store_true', help='Compare alpha and stencil changes against stock draws')
modes.add_argument('--race', action='store_true', help='Compare mixed-scene stencil handling during gameplay')
modes.add_argument('--scales', action='store_true', help='Compare 2x/3x rendering across all AA modes')
args = parser.parse_args()
trial = args.layers or args.race
name = next((mode for mode in ('scales', 'race', 'layers') if getattr(args, mode)), 'overdraw')

root = Path(__file__).resolve().parents[2]
out = root / 'build-wiiu-benchmark'
out.mkdir(parents=True, exist_ok=True)
os.environ.setdefault('DEVKITPRO', '/opt/devkitpro')
os.environ.setdefault('DEVKITPPC', os.environ['DEVKITPRO'] + '/devkitPPC')


def change(name, *edits, every=False):
    # Each edit must match exactly once, or at least once with every
    path = work / 'src/ui/console' / name
    source = path.read_text()
    for old, new in edits:
        if source.count(old) != 1 and not (every and source.count(old)):
            raise ValueError(f'Check {name} instrumentation at {old!r}')
        source = source.replace(old, new)
    path.write_text(source)


with tempfile.TemporaryDirectory(prefix='maelle-overdraw-') as temp:
    work = Path(temp)
    for folder in ('src', 'icon', 'savesync/common', 'pgo'):
        shutil.copytree(root / folder, work / folder)
    shutil.copy(root / 'Makefile', work)
    (work / 'build-manual').mkdir()
    shutil.copy(root / 'build-manual/manual_pages.cpp', work / 'build-manual')
    if trial:
        subprocess.run(['patch', '-p1', '-i', str(root / f'tests/gpu3d/{name}.patch')], cwd=work, check=True)
    # Keep input and audio profiling out of the core so its release profiles still apply.
    def enable(block):
        return ('#ifdef FRAME_LOG\n' + block + '\n#endif', block)

    change('console_ui.cpp',
           enable('#include "frame_log.h"'),
           enable('    FrameLog::emulatorStarted();'),
           enable('            uint32_t finished = OSGetSystemTick();'),
           ('#ifdef FRAME_LOG\n            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);\n'
            '            uint32_t inputStart = OSGetSystemTick();\n#endif',
            '            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);'))
    change('main_wiiu.cpp', ('#ifdef FRAME_LOG\nint logFrames', '#if 1\nint logFrames'),
           ('#ifdef FRAME_LOG\n    WHBMountSdCard();', '#if 1\n    WHBMountSdCard();'),
           ('/framelog.bin', f'/{name}.bin'))
    change('frame_log.cpp', ('#ifdef FRAME_LOG', '#if 1'),
           ('static Ring emulator, ui, audio;', '''static Ring emulator, ui, audio, renderer;
    void renderTime(uint32_t ticks, uint32_t mode, uint32_t polygons) {
        renderer.add({15, ticks, mode, polygons});
    }'''), ('emulator.drain(file);', 'emulator.drain(file);\n        renderer.drain(file);'))
    change('gpu3d_wiiu.cpp',
           ('void Gpu3DWiiU::renderFrame(Gpu3DRenderer *renderer) {',
            'void Gpu3DWiiU::renderFrame(Gpu3DRenderer *renderer) {\n    uint32_t renderStart = OSGetSystemTick();'),
           ('    renderer->hardwareDone();',
            '    FrameLog::renderTime(uint32_t(OSGetSystemTick()) - renderStart, scale3D | (msaa ? 256 : 0), polygonCount);\n    renderer->hardwareDone();'))
    gpu = work / 'src/ui/console/gpu3d_wiiu.cpp'
    gpu.write_text('#include <cstdint>\nnamespace FrameLog { void renderTime(uint32_t, uint32_t, uint32_t); }\n' + gpu.read_text())
    if trial:
        change('gpu3d_wiiu.cpp', ('FrameLog::renderTime(uint32_t(OSGetSystemTick()) - renderStart, scale3D |', 'FrameLog::renderTime(elapsed, trialFlags | scale3D |'))
    # Keep baselines independent of saved settings: no frame hold and no speculative MSAA clears.
    change('console_ui.cpp', ('''    holdFrames = !core->gbaMode && Settings::hardware3D && Gpu3DRenderer::hardware &&
        Settings::gpuAntiAlias == 1 && Settings::scale3D() > 1 && !Settings::frameskip;''', '    holdFrames = false;'))
    change('gpu3d_wiiu.cpp', ('bool preclear = canClearEarly && !Settings::frameskip;', 'bool preclear = false;'))
    if args.scales:
        from scale_build import instrument
        instrument(work, change)
    if args.race:
        change('frame_log.cpp', ('    void renderTime(', '''    void raceStats(uint32_t frame, uint32_t area, uint32_t counts) {
        renderer.add({16, frame, area, counts});
    }
    void renderTime('''))
        change('gpu3d_wiiu.cpp', ('namespace FrameLog { void renderTime(',
               'namespace FrameLog { void raceStats(uint32_t, uint32_t, uint32_t); void renderTime('))
    subprocess.run(['make', '-j8', '-o', 'migoomba', '-o', 'manual', 'PGO_STRICT=1', 'NAME=maelle-relay',
                    'APP_NAME=Maelle Benchmark', 'APP_SHORTNAME=Maelle Benchmark', f'VERSION={name}'], cwd=work, check=True)
    shutil.copy(work / 'maelle-relay.wuhb', out)
