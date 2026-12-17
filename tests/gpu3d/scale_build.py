"""Instrument a disposable Maelle logger tree for lower-resolution A/B testing."""
from pathlib import Path
import shutil
import textwrap

HERE = Path(__file__).parent


def instrument(work, change):
    console = work / 'src/ui/console'
    for path in [HERE / 'scale_trial.h', *HERE.glob('scale_*.inc')]:
        shutil.copy(path, console)
    for name in ['frame_log', 'console_ui', 'gpu3d_wiiu', 'main_wiiu']:
        path = console / (name + '.cpp')
        path.write_text('#include "scale_trial.h"\n' + path.read_text())

    # Attach a reference to each existing pooled frame, including frames kept
    # by the capture engine. Keep the allocation and ownership rules intact.
    change('../../core/gpu/gpu.cpp',
           ('Gpu::maxHiResPixels + 256 * 192;', 'Gpu::maxHiResPixels + 10 * 256 * 192 + 1024;'),
           ('memcpy(buffers.hiRes3D, frame, bytes);',
            'buffers.hiRes3D[17 * 256 * 192] = 0; memcpy(buffers.hiRes3D, frame, bytes);'),
           ('memset(buffers.hiRes3D, 0, bytes);',
            'buffers.hiRes3D[17 * 256 * 192] = 0; memset(buffers.hiRes3D, 0, bytes);'))
    with (console / 'frame_log.cpp').open('a') as f:
        f.write('\n#include "scale_log.inc"\n')
    change('frame_log.cpp',
           ('emulator.add({ TYPE_EMULATOR, finished, uint32_t(OSGetSystemTick()), polygons });',
            '''(void)polygons;
        emulator.add({19, ScaleTrial::current.load(), finished, uint32_t(OSGetSystemTick())});'''))
    change('console_ui.cpp',
           ('void ConsoleUI::startCore() {', '''static int savedHardware, savedSkip;
void ConsoleUI::startCore() {'''),
           ('    updateLayout(gamepadLayout);\n    holdFrames = false;\n    running = true;', '''    updateLayout(gamepadLayout);
    holdFrames = false;
    savedHardware = Settings::hardware3D;
    savedSkip = Settings::frameskip;
    if (!core->gbaMode) {
        Settings::hardware3D = 1;
        Settings::frameskip = 0;
        ScaleTrial::current.store((ScaleTrial::current.load() & ~ScaleTrial::mask) + (1u << 24));
    }
    running = true;'''),
           ('    delete saveThread;', '''    delete saveThread;
    Settings::hardware3D = savedHardware;
    Settings::frameskip = savedSkip;'''),
           ('    bool resize = !core->gbaMode && core->gpu3DRenderer.getScale() != Settings::scale3D();', ''),
           ('            if (resize && core->gpu.readVCount() == 192) {', '''            unsigned id = ScaleTrial::current.load();
            if (!core->gbaMode && core->gpu.readVCount() == 192 &&
                    core->gpu3DRenderer.getScale() != ScaleTrial::scale(id)) {'''),
           ('                resize = false;', '                if (!running) break;'),
           ('            core->gpu.changeScale3D(Settings::scale3D());',
            '            core->gpu.changeScale3D(ScaleTrial::scale(ScaleTrial::current.load()));'),
           ('            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);',
            '''            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);
            if (!core->gbaMode) {
                unsigned next = ++ScaleTrial::current;
                if (ScaleTrial::verify(next) || ScaleTrial::config(next) != ScaleTrial::config(id)) core->gpu.invalidate3D();
            }'''),
           ('        HB_ADD_US(HB_UI_CONVERT_US, hbConvert);', '''        HB_ADD_US(HB_UI_CONVERT_US, hbConvert);
        if (!gbaMode) {
            unsigned id = ScaleTrial::current.load();
            ScaleTrial::display(id, newFrame ? core->gpu.lastFrameId : ~0u);
            static unsigned previous = ~0u;
            unsigned step = ScaleTrial::index(id) / ScaleTrial::phase;
            unsigned label = (id & ~ScaleTrial::mask) | step;
            if (step <= 6 && previous != label) {
                previous = label;
                const char *names[] = {"DS AA", "MSAA", "AA off"};
                showNotice(step == 6 ? "Benchmark complete - 3x MSAA endurance" :
                    "Benchmark " + std::to_string(step+1) + "/6   " + std::to_string(ScaleTrial::scale(id)) +
                    "x " + names[ScaleTrial::aa(id)], step == 6 ? 5000 : 1200);
            }
        }'''))

    gpu = console / 'gpu3d_wiiu.cpp'
    source = gpu.read_text().replace('Settings::gpuAntiAlias', 'ScaleTrial::aa(id)')
    gpu.write_text(source)
    change(gpu.name,
           ('    void renderFrame(Gpu3DRenderer *renderer);', '''    unsigned trialJob = 0;
    void renderFrame(Gpu3DRenderer *renderer);
    unsigned renderPass(Gpu3DRenderer *, unsigned, bool, unsigned *, bool &, bool &, int);'''),
           ('    renderer->hardwareReadsDone();', '    if (trialPass) renderer->hardwareReadsDone();'),
           ('    job = renderer;', '    trialJob = ScaleTrial::current.load();\n    job = renderer;'),
           ('void Gpu3DWiiU::renderFrame(Gpu3DRenderer *renderer) {\n    uint32_t renderStart = OSGetSystemTick();',
            '''#include "scale_render.inc"
unsigned Gpu3DWiiU::renderPass(Gpu3DRenderer *renderer, unsigned id, bool test, unsigned *saved,
        bool &reserved, bool &valid, int trialPass) {
    bool usedSolid = false, usedOrder = false;
    unsigned earlyBad = 0;'''),
           ('    if (scale3D > 1 && target && tiledAAReady &&',
            '''    if ((test || (scale3D >= 3 && !msaa && !dsAntiAlias)) &&
            scale3D > 1 && target && tiledAAReady &&'''),
           ('            renderer->reserveTiledTarget()) {', '            (reserved || renderer->reserveTiledTarget())) {'),
           ('fastDraws = tiled || (scale3D > 1 && dsAntiAlias);',
            'fastDraws = test && (tiled || (scale3D > 1 && dsAntiAlias));'),
           ('if (fastDraws && !msaa && clearUnblended', 'if ((tiled || fastDraws) && !msaa && clearUnblended'),
           ('                queue[pos] = queue[pos - 1];', '                usedOrder = true;\n                queue[pos] = queue[pos - 1];'),
           ('                submitRange(0, end);', '                usedSolid |= solidMSAttribs;\n                submitRange(0, end);'),
           ('                renderer->hardwareNativeRows((i + 1) * rowsPerBand);',
            '''                if (!saved) renderer->hardwareNativeRows((i + 1) * rowsPerBand);
                else if (valid) {
                    for (int j = i * rowsPerBand * 256; j < (i+1) * rowsPerBand * 256; ++j)
                        earlyBad += pixels[j] != saved[width * height + j];
                }'''),
           ('    FrameLog::renderTime(uint32_t(OSGetSystemTick()) - renderStart, scale3D | (msaa ? 256 : 0), polygonCount);\n    renderer->hardwareDone();',
            '#include "scale_check.inc"'))
    # Reuse the production full-size pack draw after the native copy, once
    # all bands are submitted. Keep the original tiled image for the UI.
    source = gpu.read_text()
    pack = source.split('            if (!packed && !tiled) {\n', 1)[1].split('\n            }', 1)[0]
    pack = pack.replace('frameColor.surface', 'colorRead.surface')
    assert 'GX2SetColorBuffer(&output,' in pack and 'colorRead.surface.image' in pack
    change(gpu.name, ('        else finishRows(0, 192);', '''        else finishRows(0, 192);
        if (saved && tiled) {
            // Tiled DS AA redirects output to the live UI image. Read it
            // through colorRead and pack only into the separate linear buffer.
            output = view.packedBuffer;
            GX2SetViewport(0, 0, width, height, 0, 1);
            GX2SetScissor(0, 0, width, height);
''' + textwrap.indent(textwrap.dedent(pack), ' ' * 12) + '''
            GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, output.surface.image, output.surface.imageSize);
        }'''))

    ui = console / 'main_wiiu.cpp'
    source = ui.read_text()
    begin = source.index('        // Nearest and Sharp can repeat native pixels')
    end = source.index('        composedLast[i] = composed[i];', begin)
    draw = source[begin:end].replace('native = scale > 1', 'native = (optimized ? scale > 1 : scale >= 3)')
    draw = draw.replace('        bool tiled = (hasHiRes && hiResTiled) || (captureShader && captureData.tiled);\n', '')
    draw = draw.replace('        float offset[]', '        if (!pass && baseline) screenHiRes = baseline;\n        float offset[]')
    assert 'bool tiled =' not in draw and 'optimized ?' in draw and 'screenHiRes = baseline' in draw
    change(ui.name, (source[begin:source.index('\n    }', end)],
                     '#include "scale_screen.inc"\n' + textwrap.indent(draw, '    ') + '#include "scale_screen_end.inc"'))
