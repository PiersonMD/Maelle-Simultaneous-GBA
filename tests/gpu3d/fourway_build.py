"""Balanced four-condition 4x MSAA trial in a disposable logger tree."""
from timeline_build import SUBMIT_OLD, STAMPS

# Each treatment occurs once in each position and follows every other one once within rounds.
ORDER = 'ABDC' 'BCAD' 'CDBA' 'DACB'
START, BLOCK, EDGE = 120, 360, 10
END = START + len(ORDER) * BLOCK


def fourway(change):
    # Sample immediately before the first pickup, using the same mutex as push and pop.
    change('../../core/gpu/gpu.h', ('    uint32_t lastFrameId = 0;', '''    unsigned queueDepth() {
        std::lock_guard<std::mutex> guard(mutex);
        return framebuffers.size();
    }
    uint32_t lastFrameId = 0;'''))
    change('console_ui.cpp',
           ('''bool preclearTrial() {
    unsigned index = paceId.load() & 0xFFFFFFu;
    if (index < 120 || index >= 3720) return false;
    unsigned block = (index - 120) / 450;
    return (block + block / 2) & 1;
}''', f'''unsigned pacingTicket() {{ return paceId.load(); }}
unsigned pacingMode(unsigned id) {{
    unsigned i = id & 0xFFFFFFu;
    if (i < {START} || i >= {END}) return 0;
    return "{ORDER}"[(i - {START}) / {BLOCK}] - 'A';
}}'''),
           ('core->gpu.changeScale3D(3);', 'core->gpu.changeScale3D(4);'),
           ('core->gpu3DRenderer.getScale() != 3;', 'core->gpu3DRenderer.getScale() != 4;'),
           ('3x MSAA preclear test', '4x MSAA four-way test'),
           ('index >= 3720', f'index >= {END}'),
           ('''        unsigned block = index < 120 ? 0 : (index - 120) / 450;
        bool trial = !gbaMode && index >= 120 && block < 8 && ((block + block / 2) & 1);''',
            '''        unsigned mode = gbaMode ? 0 : pacingMode(id);
        bool trial = mode & 1;
        unsigned depth = core->gpu.queueDepth();'''),
           ('trial | (previousEmpty << 1) | (retry << 2) | (HOLD << 3)',
            'mode | (retry << 2) | (HOLD << 3) | (depth << 4)'))
    # Only stamp the first GPU command of each UI, clear or draw, and the end of the render.
    # A speculative clear is read after the NEXT render retires, never by inserting a GPU wait.
    change('frame_log.cpp',
           ('''void preclearStats(bool trial, bool reused, bool issued) {
        renderer.add({50, trial, reused, issued});
    }''', '''void uiStartStamp(uint64_t stamp) {
        ui.add({52, uint32_t(stamp >> 32), uint32_t(stamp), 0});
    }
    void renderPoint(uint32_t kind, uint32_t ticket, uint64_t stamp) {
        renderer.add({kind, ticket, uint32_t(stamp >> 32), uint32_t(stamp)});
    }
    void preclearStats(unsigned id, unsigned config, unsigned flags) {
        renderer.add({53, id, config, flags});
    }'''))
    change('main_wiiu.cpp',
           ('void ConsoleUI::startFrame(uint32_t color, bool framed) {', STAMPS + '''namespace FrameLog { void uiStartStamp(uint64_t); }
alignas(64) static uint64_t uiStart[8];
void ConsoleUI::startFrame(uint32_t color, bool framed) {'''),
           ('    gpuLap(HB_UI_GPU_PRIOR_US);\n#endif', '''    gpuLap(HB_UI_GPU_PRIOR_US);
#endif
    GX2SampleBottomGPUCycle(uiStart);'''),
           ('    GX2WaitTimeStamp(submitted);\n    uiFrames', '''    GX2WaitTimeStamp(submitted);
    DCInvalidateRange(uiStart, sizeof(uiStart));
    FrameLog::uiStartStamp(uiStart[0]);
    uiFrames'''))
    change('gpu3d_wiiu.cpp',
           ('''extern bool preclearTrial();
namespace FrameLog { void preclearStats(bool, bool, bool);''', STAMPS + '''extern unsigned pacingTicket();
extern unsigned pacingMode(unsigned);
namespace FrameLog { void renderPoint(uint32_t, uint32_t, uint64_t); void preclearStats(unsigned, unsigned, unsigned);'''),
           ('    OSTime preparedStamp = 0;', '''    alignas(64) uint64_t drawPoints[8]{};
    alignas(64) uint64_t speculative[8]{};
    unsigned priorTicket = 0;
    OSTime preparedStamp = 0;'''),
           ('    bool trial = preclearTrial();', '''    unsigned ticket = pacingTicket(), mode = pacingMode(ticket);
    bool trial = mode & 2;
    DCFlushRange(drawPoints, sizeof(drawPoints));'''),
           ('canClearEarly && scale3D == 3;', 'canClearEarly && scale3D == 4;'),
           ('guard.try_lock()) {\n        clearMS();',
            '''guard.try_lock()) {
        GX2SampleBottomGPUCycle(drawPoints);
        clearMS();'''),
           ('        guard.lock();\n        FrameLog::lockWait', '''        guard.lock();
        if (!clearedMS || reused) GX2SampleBottomGPUCycle(drawPoints);
        FrameLog::lockWait'''),
           (SUBMIT_OLD, '        GX2SampleBottomGPUCycle(drawPoints + 1);\n' + SUBMIT_OLD),
           ('        waitForGpu(submitted);', '''        waitForGpu(submitted);
        DCInvalidateRange(drawPoints, sizeof(drawPoints));
        FrameLog::renderPoint(54, ticket, drawPoints[0]);
        FrameLog::renderPoint(55, ticket, drawPoints[1]);
        if (priorTicket) {
            DCInvalidateRange(speculative, sizeof(speculative));
            FrameLog::renderPoint(56, priorTicket, speculative[0]);
            priorTicket = 0;
        }'''),
           ('            if (GX2GetLastSubmittedTimeStamp() == submitted) {',
            '''            if (GX2GetLastSubmittedTimeStamp() == submitted) {
                DCFlushRange(speculative, sizeof(speculative));
                GX2SampleBottomGPUCycle(speculative);
                priorTicket = ticket;'''),
           ('FrameLog::preclearStats(trial, reused, preparedStamp != 0);',
            '''FrameLog::preclearStats(ticket, scale3D | (msaa ? 256 : 0),
            mode | (reused << 2) | ((preparedStamp != 0) << 3));'''))
