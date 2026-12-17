namespace ScaleTrial {
    void render(unsigned id, unsigned ticks, unsigned flags, unsigned polygons) {
        FrameLog::renderer.add({15, id, ticks, flags | (polygons << 16)});
    }
    void check(unsigned id, unsigned full, unsigned native) {
        FrameLog::renderer.add({16, id, full, native});
    }
    void display(unsigned id, unsigned frame) {
        FrameLog::ui.add({17, id, uint32_t(OSGetSystemTick()), frame});
    }
    void screen(unsigned id, unsigned flags, unsigned bad) {
        FrameLog::ui.add({18, id, flags, bad});
    }
}
