"""Instrument a disposable logger tree. Keep the renderer identical across timing blocks."""


def instrument(change, hold=True):
    # B blocks never submit a repeated frame: they keep the last image on screen and sleep until the emulator thread
    # publishes a frame, so GX2 never spends a vsync flipping a duplicate. Hold gives up after 100 ms so the UI and its
    # input still run. Without hold, B retried a second consecutive miss for up to 500 us, a trial that's been retired.
    log_flips(change)
    # Select MSAA without touching saved game preferences. Log how long each render waits for the UI's hold on GX2.
    change('gpu3d_wiiu.cpp',
           ('namespace FrameLog { void renderTime(', 'namespace FrameLog { void lockWait(uint32_t); void renderTime('),
           ('        guard.lock();\n        HB_ADD_US(HB_GPU_LOCK_US, hbLock);',
            '        uint32_t lockStart = OSGetSystemTick();\n        guard.lock();\n'
            '        FrameLog::lockWait(uint32_t(OSGetSystemTick()) - lockStart);\n        HB_ADD_US(HB_GPU_LOCK_US, hbLock);'),
           ('(disp3DCnt & BIT(4)) && Settings::gpuAntiAlias == 0', 'false'),
           ('Settings::gpuAntiAlias == 1 && !msaaState', '!msaaState'),
           ('(msaaState == 1) && Settings::gpuAntiAlias == 1 &&', '(msaaState == 1) &&'))
    change('console_ui.cpp',
           ('static std::atomic<bool> resizeReady{false};', '''static std::atomic<bool> resizeReady{false};
namespace FrameLog { void pickup(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t); }
static std::atomic<uint32_t> paceId{0};
static int savedHardware, savedSkip;
''' + f'#define HOLD {int(hold)}\n'),
           ('''        if (holdFrames && hiRes3D && Settings::fpsLimiter && !blankScreens && !core->gpu.frameReady())
            waitForFrame(core->gpu);''', ''),
           ('    holdFrames = false;', '''    holdFrames = HOLD;
    savedHardware = Settings::hardware3D;
    savedSkip = Settings::frameskip;
    if (!core->gbaMode) {
        Settings::hardware3D = 1;
        Settings::frameskip = 0;
        paceId.store((paceId.load() & 0xFF000000u) + (1u << 24));
    }'''),
           ('    delete saveThread;', '''    delete saveThread;
    Settings::hardware3D = savedHardware;
    Settings::frameskip = savedSkip;'''),
           ('core->gpu.changeScale3D(Settings::scale3D());', 'core->gpu.changeScale3D(3);'),
           ('core->gpu3DRenderer.getScale() != Settings::scale3D();', 'core->gpu3DRenderer.getScale() != 3;'),
           ('            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);',
            '''            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);
            if (!core->gbaMode) ++paceId;'''),
           ('        bool newFrame = core->gpu.getFrame(out, gbaMode, hiRes3D ? &hiRes : nullptr, &screens3D, takePacked, &shift3D,\n            &captured);',
            '''        // Only retry a second consecutive miss, before acquiring GX2.
        // Never block a scale change waiting for the producer to resume.
        static bool previousEmpty = false;
        static uint32_t session = 0, announced = 0;
        uint32_t id = paceId.load(), index = id & 0xFFFFFFu;
        if (session != (id >> 24)) {
            previousEmpty = false;
            session = id >> 24;
            if (!gbaMode) showNotice(HOLD ? "3x MSAA hold test" : "3x MSAA pacing test", 1200);
        }
        if (!gbaMode && index >= 3720 && announced != session) {
            showNotice("Pacing test complete", 6000);
            announced = session;
        }
        unsigned block = index < 120 ? 0 : (index - 120) / 450;
        bool trial = !gbaMode && index >= 120 && block < 8 && ((block + block / 2) & 1);
        auto pickup = [&]() {
            return core->gpu.getFrame(out, gbaMode, hiRes3D ? &hiRes : nullptr, &screens3D, takePacked,
                &shift3D, &captured);
        };
        bool newFrame = pickup();
        uint32_t first = OSGetSystemTick();
        bool retry = (HOLD || previousEmpty) && !newFrame && trial && !resizeReady.load();
        if (retry && HOLD) {
            waitForFrame(core->gpu);
            newFrame = pickup();
        }
        else if (retry) {
            do {
                OSSleepTicks(OSMicrosecondsToTicks(40));
                newFrame = pickup();
            } while (!newFrame && !resizeReady.load() &&
                uint32_t(OSGetSystemTick() - first) < OSMicrosecondsToTicks(500));
        }
        FrameLog::pickup(id, newFrame ? core->gpu.lastFrameId : ~0u, first, OSGetSystemTick(),
            trial | (previousEmpty << 1) | (retry << 2) | (HOLD << 3));
        previousEmpty = !newFrame;'''),
           ('#ifdef FRAME_LOG\n        FrameLog::swapped();\n#endif', '        FrameLog::swapped();'))


def log_flips(change):
    # The vsync reporter has its own ring. Sample the flip count there too,
    # since a slow UI iteration can miss a flip between two submissions.
    change('frame_log.cpp',
           ('static Ring emulator, ui, audio, renderer;', '''static Ring emulator, ui, audio, renderer, refresh;
    void vsync() {
        uint32_t swaps, flips;
        OSTime flip, vsync;
        GX2GetSwapStatus(&swaps, &flips, &flip, &vsync);
        refresh.add({22, uint32_t(flip), swaps, flips});
    }
    void lockWait(uint32_t ticks) {
        renderer.add({18, ticks, 0, 0});
    }
    void pickup(uint32_t id, uint32_t frame, uint32_t first, uint32_t last, uint32_t flags) {
        ui.add({20, id, first, frame});
        ui.add({21, id, last, flags});
    }'''),
           ('        renderer.drain(file);', '        renderer.drain(file);\n        refresh.drain(file);'))
    change('main_wiiu.cpp',
           ('int reportVsyncs(int, void *) {', '''namespace FrameLog { void vsync(); }
int reportVsyncs(int, void *) {'''),
           ('        ConsoleUI::displayTick();', '        ConsoleUI::displayTick();\n        FrameLog::vsync();'))
