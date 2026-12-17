"""Extend the preclear benchmark to three automatic MSAA phases."""

WARM, BLOCK, COUNT = 120, 360, 4
PHASE = WARM + BLOCK * COUNT
END = 3 * PHASE


def parity(change):
    # Both consumers use the same ABBA schedule even when a game skips rendering.
    change('console_ui.cpp',
           ('''bool preclearTrial() {
    unsigned index = paceId.load() & 0xFFFFFFu;
    if (index < 120 || index >= 3720) return false;
    unsigned block = (index - 120) / 450;
    return (block + block / 2) & 1;
}''', f'''unsigned pacingTicket() {{ return paceId.load(); }}
static int pacingScale(unsigned id) {{
    unsigned index = id & 0xFFFFFFu;
    return index >= {END} ? 4 : 2 + index / {PHASE};
}}
bool preclearTrial(unsigned id) {{
    unsigned index = id & 0xFFFFFFu;
    unsigned local = index % {PHASE};
    return index < {END} && local >= {WARM + BLOCK} && local < {WARM + 3*BLOCK};
}}'''),
           ('    bool resize = !core->gbaMode && core->gpu3DRenderer.getScale() != 3;', ''),
           ('            if (resize && core->gpu.readVCount() == 192) {', '''            if (!core->gbaMode && core->gpu.readVCount() == 192 &&
                    core->gpu3DRenderer.getScale() != pacingScale(paceId.load())) {'''),
           ('                resize = false;', '                if (!running) break;'),
           ('core->gpu.changeScale3D(3);', 'core->gpu.changeScale3D(pacingScale(paceId.load()));'),
           ('            if (!gbaMode) showNotice(HOLD ? "3x MSAA preclear test" : "3x MSAA pacing test", 1200);',
            '            announced = 0;'),
           ('''        if (!gbaMode && index >= 3720 && announced != session) {
            showNotice("Pacing test complete", 6000);
            announced = session;
        }
        unsigned block = index < 120 ? 0 : (index - 120) / 450;
        bool trial = !gbaMode && index >= 120 && block < 8 && ((block + block / 2) & 1);''',
            f'''        unsigned stage = index >= {END} ? 4 : 1 + index / {PHASE};
        if (!gbaMode && announced != stage) {{
            if (stage == 4) showNotice("Pacing test complete", 6000);
            else showNotice("MSAA pacing " + std::to_string(stage) + "/3   " +
                std::to_string(pacingScale(id)) + "x", 1200);
            announced = stage;
        }}
        bool trial = !gbaMode && preclearTrial(id);'''))
    change('gpu3d_wiiu.cpp',
           ('extern bool preclearTrial();', 'extern unsigned pacingTicket();\nextern bool preclearTrial(unsigned);'),
           ('void preclearStats(bool, bool, bool);', 'void preclearStats(unsigned, unsigned, unsigned);'),
           ('    bool trial = preclearTrial();', '''    unsigned ticket = pacingTicket();
    bool trial = preclearTrial(ticket);'''),
           ('canClearEarly && scale3D == 3;', 'canClearEarly && scale3D >= 2 && scale3D <= 4;'),
           ('FrameLog::preclearStats(trial, reused, preparedStamp != 0);',
            '''FrameLog::preclearStats(ticket, scale3D | (msaa ? 256 : 0),
            trial | (reused << 1) | ((preparedStamp != 0) << 2));'''))
    change('frame_log.cpp',
           ('''void preclearStats(bool trial, bool reused, bool issued) {
        renderer.add({50, trial, reused, issued});''',
            '''void preclearStats(unsigned ticket, unsigned mode, unsigned flags) {
        renderer.add({51, ticket, mode, flags});'''))
