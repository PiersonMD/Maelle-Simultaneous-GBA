"""Log manual changes in the normal pause menu. No overrides to display or renderer settings."""
from pacing_build import log_flips


def switches(change):
    log_flips(change)
    change('../../core/gpu/gpu.h', ('    bool frameReady() const', '''    unsigned queueDepth() {
        std::lock_guard<std::mutex> guard(mutex);
        return framebuffers.size();
    }
    bool frameReady() const'''))
    change('frame_log.cpp',
           ('    void lockWait(uint32_t ticks) {', '''    void switchFrame(uint32_t id, uint32_t flags, uint32_t ticks) {
        emulator.add({60, id, flags, ticks});
    }
    void renderInfo(uint32_t id, uint32_t flags, uint32_t ticks) {
        renderer.add({61, id, flags, ticks});
    }
    void lockWait(uint32_t ticks) {'''))
    change('console_ui.cpp',
           ('static bool holdFrames;', '''static bool holdFrames;
namespace FrameLog {
    void pickup(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    void switchFrame(uint32_t, uint32_t, uint32_t);
}
static std::atomic<uint32_t> switchId{0};
unsigned renderTicket() { return switchId.load(); }
static bool catchingUp;'''),
           ('    holdFrames = !core->gbaMode', '''    switchId.store((switchId.load() & 0xFF000000u) + (1u << 24));
    holdFrames = !core->gbaMode'''),
           ('            waitForDisplay();', '''            catchingUp = false;
            waitForDisplay();'''),
           ('    if (core->spu.ringLow()) {', '''    if (core->spu.ringLow()) {
        catchingUp = true;'''),
           ('            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);',
            '''            FrameLog::emulatorFrame(finished, core->gpu3D.polygonCountOut);
            FrameLog::switchFrame(switchId++, Settings::scale3D() | (catchingUp << 4) |
                (Settings::syncToDisplay << 5) | (bool(Settings::fpsLimiter) << 6) |
                (holdFrames << 7) | (Settings::gpuAntiAlias << 8), finished);'''),
           ('''        if (holdFrames && hiRes3D && Settings::fpsLimiter && !blankScreens && !core->gpu.frameReady())
            waitForFrame(core->gpu);''', '''        uint32_t ticket = switchId.load(), depth = core->gpu.queueDepth(), firstPoll = OSGetSystemTick();
        bool waited = holdFrames && hiRes3D && Settings::fpsLimiter && !blankScreens && !core->gpu.frameReady();
        if (waited) waitForFrame(core->gpu);'''),
           ('        HB_ADD_US(HB_UI_CONVERT_US, hbConvert);', '''        FrameLog::pickup(ticket, newFrame ? core->gpu.lastFrameId : ~0u, firstPoll,
            OSGetSystemTick(), scale3D | (waited << 3) | (depth << 4) | (blank << 6));
        HB_ADD_US(HB_UI_CONVERT_US, hbConvert);'''),
           ('#ifdef FRAME_LOG\n        FrameLog::swapped();\n#endif', '        FrameLog::swapped();'))
    change('gpu3d_wiiu.cpp',
           ('namespace FrameLog { void renderTime(', '''extern unsigned renderTicket();
namespace FrameLog { void renderInfo(uint32_t, uint32_t, uint32_t); void renderTime('''),
           ('    uint32_t renderStart = OSGetSystemTick();', '''    uint32_t renderStart = OSGetSystemTick(), ticket = renderTicket();'''),
           ('    clearedMS = preclear && preparedStamp && prepared == clearValues;', '''    clearedMS = preclear && preparedStamp && prepared == clearValues;
    bool reused = clearedMS;'''),
           ('        waitForGpu(submitted);', '''        uint32_t gpuWait = OSGetSystemTick();
        waitForGpu(submitted);
        gpuWait = OSGetSystemTick() - gpuWait;'''),
           ('        HB_ADD_US(HB_GPU_DRAW_US, hbDraw);\n#if !defined(HEARTBEAT)', '''        HB_ADD_US(HB_GPU_DRAW_US, hbDraw);
        FrameLog::renderInfo(ticket, scale3D | (msaa << 3) | (tiled << 4) | (clearedMS << 5) | (reused << 6), gpuWait);
#if !defined(HEARTBEAT)'''))
