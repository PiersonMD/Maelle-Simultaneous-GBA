    if (saved) {
        // Both passes have completed their native copy. Tiled images have
        // also been sampled through the production pack shader at full size.
        valid &= native && direct && target && frameNative.surface.pitch == 256 &&
            output.surface.imageSize == width * height * 4u &&
            frameColor.surface.imageSize <= ScaleTrial::capacity * 4;
        if (valid) {
            unsigned count = width * height;
            auto *full = (unsigned*)output.surface.image;
            auto *small = (unsigned*)frameNative.surface.image;
            DCInvalidateRange(full, count * 4);
            DCInvalidateRange(small, ScaleTrial::pixels * 4);
            if (!trialPass) {
                memcpy(saved, full, count * 4);
                memcpy(saved + count, small, ScaleTrial::pixels * 4);
                // Preserve the actual baseline layout for the UI, including
                // the 3x non-AA path which was already tiled before the port.
                unsigned bytes = tiled ? frameColor.surface.imageSize : count * 4;
                auto *image = tiled ? target : full;
                DCInvalidateRange(image, bytes);
                memcpy(ScaleTrial::reference(target), image, bytes);
                DCFlushRange(ScaleTrial::reference(target), bytes);
                reserved = tiled;
            }
            else {
                unsigned fullBad = 0, nativeBad = 0;
                for (unsigned i = 0; i < count; ++i) fullBad += saved[i] != full[i];
                for (unsigned i = 0; i < ScaleTrial::pixels; ++i) nativeBad += saved[count+i] != small[i];
                ScaleTrial::check(id, fullBad, std::max(nativeBad, earlyBad));
                auto *tag = ScaleTrial::tag(target);
                tag[0] = id;
                tag[1] = reserved;
            }
        }
        if (!trialPass && tiled) reserved = true;
    }
    return scale3D | (test << 2) | (dsAntiAlias << 3) | (msaa << 4) | (tiled << 5) |
        (streamRows << 6) | (clearedMS << 7) | (fastSplit << 8) | (depthOnly << 9) |
        (usedSolid << 10) | (usedOrder << 11) | (gpuEdges << 12) | (fog << 13) |
        (bool(disp3DCnt & BIT(4)) << 14) | (bitmap << 15);
