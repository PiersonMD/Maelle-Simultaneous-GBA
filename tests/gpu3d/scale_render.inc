// The job ID was latched by the emulator thread when it queued this render.
// A verification frame runs the old path first without publishing any rows.
void Gpu3DWiiU::renderFrame(Gpu3DRenderer *renderer) {
    const unsigned id = trialJob;
    auto *frame = renderer->getHardwareTarget();
    const int scale = renderer->getScale();
    const bool check = ScaleTrial::verify(id) && scale == ScaleTrial::scale(id) && frame;
    const unsigned pixels = ScaleTrial::pixels * scale * scale;
    const unsigned bytes = pixels * 4;
    unsigned *saved = check ? (unsigned*)malloc(bytes + ScaleTrial::pixels * 4) : nullptr;
    bool reserved = false;
    bool valid = saved;
    if (frame) *ScaleTrial::tag(frame) = 0;
    for (int pass = saved ? 0 : 1; pass <= 1; ++pass) {
        bool test = pass && ScaleTrial::candidate(id);
        unsigned begin = OSGetSystemTick();
        unsigned flags = renderPass(renderer, id, test, saved, reserved, valid, pass);
        if (pass) ScaleTrial::render(id, uint32_t(OSGetSystemTick()) - begin, flags,
            renderer->getCore()->gpu3D.polygonCountOut);
    }
    if (ScaleTrial::verify(id) && !valid) ScaleTrial::check(id, ~0u, ~0u);
    free(saved);
    renderer->hardwareDone();
}
