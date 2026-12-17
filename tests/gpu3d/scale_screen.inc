        unsigned id = ScaleTrial::current.load();
        bool test = ScaleTrial::candidate(id);
        bool check = ScaleTrial::verify(id) && scale == ScaleTrial::scale(id);
        bool tiledInput = (hasHiRes && hiResTiled) || (packed && hasCapture && captureSource && captureData.tiled);
        auto *sourceFrame = hasHiRes ? hiResData : hasCapture ? captureData.hiRes : nullptr;
        auto *tag = sourceFrame ? ScaleTrial::tag(sourceFrame) : nullptr;
        // A capture can come from an older frame. Only compare if that exact
        // source was replayed in the same session and scale/AA phase.
        if (tag && (!tag[0] || (tag[0] >> 24) != (id >> 24) ||
                ScaleTrial::config(tag[0]) != ScaleTrial::config(id))) check = false;
        GX2Texture *baseline = nullptr;
        bool oldTiled = false;
        if (check && tag) {
            unsigned *ref = ScaleTrial::reference(sourceFrame);
            oldTiled = tag[1];
            baseline = oldTiled ? createTiled3DTexture(ref, scale) :
                (GX2Texture*)createPackedTexture(ref, 256 * scale, 192 * scale, false);
            if (baseline) GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, ref, baseline->surface.imageSize);
        }
        unsigned flags = i | (hasHiRes << 1) | (hasCapture << 2) | (tiledInput << 3);
        // Keep readback out of timing blocks. Copy both tiled results into
        // linear images so a native 2D screen can be compared at integer zoom.
        static unsigned *readback[2]{};
        unsigned pitch[2]{}, zoom[2]{};
        bool valid = !tag || baseline;
        for (int pass = check ? 0 : 1; pass <= 1; ++pass) {
            bool optimized = pass && test;
            bool tiled = pass ? tiledInput : oldTiled;
