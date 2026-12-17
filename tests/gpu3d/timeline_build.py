"""Add GPU timestamps to the hold test: each UI lap point, and the start and end of each 3D render on the GPU.

The stamps are written at the end of the GPU's pipe, so nothing waits for them. UI laps reuse the GPU_TIMELINE
call sites without their GX2DrawDone, which would serialize the UI with the 3D renderer.
"""

STAMPS = '''extern "C" void GX2SampleBottomGPUCycle(uint64_t *result);
extern "C" uint32_t GX2GetGPUSystemClock();
'''

LOG = '''    void gpuStamp(uint32_t slot, uint32_t hi, uint32_t lo) {
        ui.add({40, slot, hi, lo});
    }
    void renderStamp(uint32_t which, uint32_t hi, uint32_t lo) {
        renderer.add({41, which, hi, lo});
    }
    void gpuClock(uint32_t hz) {
        renderer.add({42, hz, 0, 0});
    }
    void lockWait(uint32_t ticks) {'''

UI_STATE = STAMPS + '''namespace FrameLog { void gpuStamp(uint32_t, uint32_t, uint32_t); }
alignas(64) static uint64_t uiStamps[32];
static uint8_t uiSlots[32];
static int uiStampCount = 0;
void ConsoleUI::startFrame(uint32_t color, bool framed) {'''

LAP_OLD = '''    OSTime start = OSGetSystemTime();
    GX2DrawDone();
    Heartbeat::values[slot] += (uint32_t)OSTicksToMicroseconds(OSGetSystemTime() - start);
}'''

LAP_NEW = '''    if (slot == HB_UI_GPU_PRIOR_US) {
        // Clear the stamps in memory before the GPU writes them, and keep the CPU off their lines until read
        memset(uiStamps, 0, sizeof(uiStamps));
        DCFlushRange(uiStamps, sizeof(uiStamps));
        uiStampCount = 0;
    }
    if (uiStampCount < 32) {
        uiSlots[uiStampCount] = slot;
        GX2SampleBottomGPUCycle(&uiStamps[uiStampCount++]);
    }
}'''

END_OLD = '''    GX2WaitTimeStamp(submitted);
    uiFrames = uiFrames + 1;'''

END_NEW = '''    GX2WaitTimeStamp(submitted);
    // The stamps are written before the frame's timestamp retires
    DCInvalidateRange(uiStamps, sizeof(uiStamps));
    for (int i = 0; i < uiStampCount; i++)
        FrameLog::gpuStamp(uiSlots[i], uint32_t(uiStamps[i] >> 32), uint32_t(uiStamps[i]));
    uiStampCount = 0;
    uiFrames = uiFrames + 1;'''

RENDER_DECL = STAMPS + '''alignas(64) static uint64_t renderStamps[4];
namespace FrameLog { void gpuClock(uint32_t); void renderStamp(uint32_t, uint32_t, uint32_t); void lockWait(uint32_t);'''

LOCK_OLD = '''        uint32_t lockStart = OSGetSystemTick();
        guard.lock();
'''

LOCK_NEW = '''        memset(renderStamps, 0, sizeof(renderStamps));
        DCFlushRange(renderStamps, sizeof(renderStamps));
        uint32_t lockStart = OSGetSystemTick();
        guard.lock();
        GX2SampleBottomGPUCycle(&renderStamps[0]);
'''

SUBMIT_OLD = '''        GX2Flush();
        OSTime submitted = GX2GetLastSubmittedTimeStamp();

#if defined(HEARTBEAT) && defined(GPU_TIMELINE)
        Heartbeat::values[HB_GPU_SUBMIT_US]'''

SUBMIT_NEW = '''        GX2SampleBottomGPUCycle(&renderStamps[1]);
''' + SUBMIT_OLD

WAIT_OLD = '''        waitForGpu(submitted);
        HB_ADD_US(HB_GPU_DRAW_US, hbDraw);'''

WAIT_NEW = '''        waitForGpu(submitted);
        DCInvalidateRange(renderStamps, sizeof(renderStamps));
        static bool clockLogged = false;
        if (!clockLogged) {
            FrameLog::gpuClock(GX2GetGPUSystemClock());
            clockLogged = true;
        }
        for (int i = 0; i < 2; i++)
            FrameLog::renderStamp(i, uint32_t(renderStamps[i] >> 32), uint32_t(renderStamps[i]));
        HB_ADD_US(HB_GPU_DRAW_US, hbDraw);'''

TIMELINE_IF = '#if defined(HEARTBEAT) && defined(GPU_TIMELINE)'


def timeline(change):
    # Apply after pacing_build.instrument with hold, which adds lockWait and the lock timing these anchor on
    change('frame_log.cpp', ('    void lockWait(uint32_t ticks) {', LOG))
    change('main_wiiu.cpp', ('void ConsoleUI::startFrame(uint32_t color, bool framed) {', UI_STATE), (LAP_OLD, LAP_NEW), (END_OLD, END_NEW))
    for name in ('main_wiiu.cpp', 'console_ui.cpp', 'console_ui.h'):
        change(name, (TIMELINE_IF, '#if 1'), every=True)
    change('gpu3d_wiiu.cpp', ('namespace FrameLog { void lockWait(uint32_t);', RENDER_DECL),
           (LOCK_OLD, LOCK_NEW), (SUBMIT_OLD, SUBMIT_NEW), (WAIT_OLD, WAIT_NEW))
