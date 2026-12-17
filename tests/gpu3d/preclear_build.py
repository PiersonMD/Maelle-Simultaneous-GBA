"""Try clearing the next frame's private MSAA targets when the GPU would otherwise go idle."""


def preclear(change):
    # Apply after hold. Use the same emulated frame counter as the UI, independent of render skips.
    change('console_ui.cpp',
           ('static std::atomic<uint32_t> paceId{0};', '''static std::atomic<uint32_t> paceId{0};
bool preclearTrial() {
    unsigned index = paceId.load() & 0xFFFFFFu;
    if (index < 120 || index >= 3720) return false;
    unsigned block = (index - 120) / 450;
    return (block + block / 2) & 1;
}'''),
           ('3x MSAA hold test', '3x MSAA preclear test'))
    change('frame_log.cpp', ('    void lockWait(uint32_t ticks) {', '''    void preclearStats(bool trial, bool reused, bool issued) {
        renderer.add({50, trial, reused, issued});
    }
    void lockWait(uint32_t ticks) {'''))
    change('gpu3d_wiiu.cpp',
           ('namespace FrameLog { void lockWait', '''extern bool preclearTrial();
namespace FrameLog { void preclearStats(bool, bool, bool); void lockWait'''),
           ('    bool preclear = false;', '''    bool trial = preclearTrial();
    bool preclear = trial && canClearEarly && scale3D == 3;'''),
           ('    clearedMS = preclear && preparedStamp && prepared == clearValues;',
            '''    clearedMS = preclear && preparedStamp && prepared == clearValues;
    bool reused = clearedMS;'''),
           ('                preparedStamp = GX2GetLastSubmittedTimeStamp();\n            }\n            guard.unlock();\n        }',
            '''                preparedStamp = GX2GetLastSubmittedTimeStamp();
            }
            guard.unlock();
        }
        FrameLog::preclearStats(trial, reused, preparedStamp != 0);'''))
