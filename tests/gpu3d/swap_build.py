"""Time the end of each UI frame and the renderer's early MSAA clear on the GPU, on top of the probe test.

UI frames get two more lap stamps, after the GamePad copy (slot 118) and after GX2SwapScanBuffers (slot 119), before
the existing one after the display enables (117). Every UI stamp is also logged converted to CPU time (record 49),
so the swap's completion can be compared with the flip times the pacing test logs. The renderer stamps its early
MSAA clear (record 49 in its ring: 0 before, 1 after), which can land between the UI's frame and the render's first
stamp. These stamps live in their own cache line, since the render stamps' line is cleared later in the frame.
"""

CONVERT = 'extern "C" uint64_t GX2GPUTimeToCPUTime(uint64_t time);\n'

SWAP_OLD = '''    WHBGfxFinishRenderDRC();
    GX2SwapScanBuffers();
    GX2Flush();'''

SWAP_NEW = '''    WHBGfxFinishRenderDRC();
    gpuLap(118);
    GX2SwapScanBuffers();
    gpuLap(119);
    GX2Flush();'''

LOG_OLD = '''        FrameLog::gpuStamp(uiSlots[i], uint32_t(uiStamps[i] >> 32), uint32_t(uiStamps[i]));'''

LOG_NEW = LOG_OLD + '''
    for (int i = 0; i < uiStampCount; i++)
        FrameLog::gpuStampCpu(uiSlots[i], uiStamps[i] ? uint32_t(GX2GPUTimeToCPUTime(uiStamps[i])) : 0);'''

CLEAR_OLD = '''auto clearMS = [&] {
        GX2SetContextState(state);
        GX2ClearColor(&view.msaaColor'''

CLEAR_NEW = '''auto clearMS = [&] {
        GX2SampleBottomGPUCycle(&clearStamps[0]);
        GX2SetContextState(state);
        GX2ClearColor(&view.msaaColor'''

CLEARED_OLD = '''        GX2ClearDepthStencilEx(&view.msaaDepth, depthClear, clearStencil, GX2_CLEAR_FLAGS_BOTH);
        GX2Flush();'''

CLEARED_NEW = '''        GX2ClearDepthStencilEx(&view.msaaDepth, depthClear, clearStencil, GX2_CLEAR_FLAGS_BOTH);
        GX2SampleBottomGPUCycle(&clearStamps[1]);
        GX2Flush();'''

BEGIN_OLD = '    probeBegin(renderStart);'

BEGIN_NEW = '''    probeBegin(renderStart);
    memset(clearStamps, 0, sizeof(clearStamps));
    DCFlushRange(clearStamps, sizeof(clearStamps));'''

DONE_OLD = '''        probeTicks[4] = OSGetSystemTick();
'''

DONE_NEW = DONE_OLD + '''        DCInvalidateRange(clearStamps, sizeof(clearStamps));
        for (int i = 0; i < 2; i++)
            if (clearStamps[i]) FrameLog::renderProbe(49, i, uint32_t(clearStamps[i] >> 32), uint32_t(clearStamps[i]));
'''


def swap(change):
    # Apply after probe_build.probe
    change('frame_log.cpp', ('    void gpuStamp(uint32_t slot, uint32_t hi, uint32_t lo) {', '''    void gpuStampCpu(uint32_t slot, uint32_t time) {
        ui.add({49, slot, time, 0});
    }
    void gpuStamp(uint32_t slot, uint32_t hi, uint32_t lo) {'''))
    change('main_wiiu.cpp',
           ('namespace FrameLog { void gpuStamp(uint32_t, uint32_t, uint32_t); }',
            CONVERT + 'namespace FrameLog { void gpuStamp(uint32_t, uint32_t, uint32_t); void gpuStampCpu(uint32_t, uint32_t); }'),
           (SWAP_OLD, SWAP_NEW), (LOG_OLD, LOG_NEW))
    change('gpu3d_wiiu.cpp',
           ('alignas(64) static uint64_t renderStamps[4];',
            'alignas(64) static uint64_t renderStamps[4];\nalignas(64) static uint64_t clearStamps[8];'),
           (CLEAR_OLD, CLEAR_NEW), (CLEARED_OLD, CLEARED_NEW), (BEGIN_OLD, BEGIN_NEW), (DONE_OLD, DONE_NEW))
