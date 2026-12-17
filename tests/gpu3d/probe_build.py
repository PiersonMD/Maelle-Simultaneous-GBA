"""Add CPU stage times and other threads' CPU use to each 3D render of the timeline test.

Each render logs, after its renderTime record:
  43: start, before the GX2 lock, after the lock (system ticks)
  44: after unlocking, after the GPU finished, end
  45: thread, CPU microseconds and wakes it used during the render, for each thread that ran
  46-48 once per thread: priority, core mask and whether it is the renderer, then its name in 8 bytes per record
CPU time comes from OSThread::coreTimeConsumedNs, which the OS adds when a thread is switched out, so a thread that
is still running when sampled shows less than it used.
"""

PROBE = '''
struct ProbeThread { OSThread *thread; uint64_t ns; uint64_t wakes; };
static ProbeThread probeStart[96], probeNow[96];
static int probeCount = 0;
static uint32_t probeTicks[6];
static OSThread *probeNamed[128];
static int probeNamedCount = 0;

static int probeThreads(ProbeThread *out) {
    // Walk the OS's list of active threads like the hang report, bounded since other cores keep running
    OSThread *thread = OSGetCurrentThread();
    for (int i = 0; thread->activeLink.prev && i < 128; i++) thread = thread->activeLink.prev;
    int count = 0;
    for (int i = 0; thread && i < 128 && count < 96; i++, thread = thread->activeLink.next) {
        if (thread->tag != OS_THREAD_TAG) break;
        out[count++] = { thread, thread->coreTimeConsumedNs, thread->wakeCount };
    }
    return count;
}

static void probeBegin(uint32_t tick) {
    probeTicks[0] = tick;
    probeCount = probeThreads(probeStart);
}

static uint32_t probeWord(const char *name, int at) {
    uint32_t word = 0;
    for (int i = 0; i < 4; i++) word = (word << 8) | uint8_t(name[at + i]);
    return word;
}

static void probeEnd() {
    probeTicks[5] = OSGetSystemTick();
    int count = probeThreads(probeNow);
    FrameLog::renderProbe(43, probeTicks[0], probeTicks[1], probeTicks[2]);
    FrameLog::renderProbe(44, probeTicks[3], probeTicks[4], probeTicks[5]);
    OSThread *self = OSGetCurrentThread();
    for (int i = 0; i < count; i++) {
        OSThread *thread = probeNow[i].thread;
        for (int j = 0; j < probeCount; j++) {
            if (probeStart[j].thread != thread) continue;
            uint32_t us = uint32_t((probeNow[i].ns - probeStart[j].ns) / 1000);
            uint32_t wakes = uint32_t(probeNow[i].wakes - probeStart[j].wakes);
            if (us || wakes) FrameLog::renderProbe(45, uint32_t(thread), us, wakes);
            break;
        }
        bool named = false;
        for (int j = 0; j < probeNamedCount && !named; j++) named = probeNamed[j] == thread;
        if (named || probeNamedCount >= 128) continue;
        probeNamed[probeNamedCount++] = thread;
        char name[16] = {};
        if (thread->name)
            for (int k = 0; k < 15 && thread->name[k]; k++) name[k] = thread->name[k];
        FrameLog::renderProbe(46, uint32_t(thread), uint32_t(thread->basePriority) & 0xFF,
            (thread->attr & 7) | ((thread == self) << 8));
        FrameLog::renderProbe(47, uint32_t(thread), probeWord(name, 0), probeWord(name, 4));
        FrameLog::renderProbe(48, uint32_t(thread), probeWord(name, 8), probeWord(name, 12));
    }
}

'''

RENDER_OLD = '''void Gpu3DWiiU::renderFrame(Gpu3DRenderer *renderer) {
    uint32_t renderStart = OSGetSystemTick();'''

LOCK_OLD = '''        guard.lock();
        GX2SampleBottomGPUCycle(&renderStamps[0]);
'''

UNLOCK_OLD = '''        hbLap(HB_GPU_PASS_PACK_US);
#endif
        guard.unlock();
'''

GPU_DONE_OLD = '''        waitForGpu(submitted);
        DCInvalidateRange(renderStamps, sizeof(renderStamps));'''


def probe(change):
    # Apply after timeline_build.timeline, whose GPU stamps these anchor on
    change('frame_log.cpp', ('    void gpuStamp(uint32_t slot, uint32_t hi, uint32_t lo) {', '''    void renderProbe(uint32_t kind, uint32_t a, uint32_t b, uint32_t c) {
        renderer.add({kind, a, b, c});
    }
    void gpuStamp(uint32_t slot, uint32_t hi, uint32_t lo) {'''))
    change('gpu3d_wiiu.cpp',
           ('namespace FrameLog { void gpuClock(uint32_t);',
            'namespace FrameLog { void renderProbe(uint32_t, uint32_t, uint32_t, uint32_t); void gpuClock(uint32_t);'),
           (RENDER_OLD, PROBE + RENDER_OLD + '\n    probeBegin(renderStart);'),
           (LOCK_OLD, LOCK_OLD + '        probeTicks[1] = lockStart;\n        probeTicks[2] = OSGetSystemTick();\n'),
           (UNLOCK_OLD, UNLOCK_OLD + '        probeTicks[3] = OSGetSystemTick();\n'),
           (GPU_DONE_OLD, '        waitForGpu(submitted);\n        probeTicks[4] = OSGetSystemTick();\n'
            '        DCInvalidateRange(renderStamps, sizeof(renderStamps));'),
           ('    renderer->hardwareDone();', '    probeEnd();\n    renderer->hardwareDone();'))
