            if (check) {
                GX2Surface linear = target.surface;
                linear.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
                linear.swizzle = 0;
                linear.image = nullptr;
                GX2CalcSurfaceSizeAndAlignment(&linear);
                if (!readback[pass]) {
                    readback[pass] = (unsigned*)memalign(0x1000, ScaleTrial::capacity * 4);
                    if (readback[pass]) DCInvalidateRange(readback[pass], ScaleTrial::capacity * 4);
                }
                valid &= readback[pass] && linear.imageSize <= ScaleTrial::capacity * 4 &&
                    !(uintptr_t(readback[pass]) & (linear.alignment - 1));
                if (valid) {
                    linear.image = readback[pass];
                    GX2CopySurface(&target.surface, 0, 0, &linear, 0, 0);
                    GX2Invalidate(GX2_INVALIDATE_MODE_COLOR_BUFFER, linear.image, linear.imageSize);
                    GX2DrawDone();
                    GX2SetContextState(composeState);
                    DCInvalidateRange(linear.image, linear.imageSize);
                    pitch[pass] = linear.pitch;
                    zoom[pass] = native ? scale : 1;
                }
            }
            if (pass) {
                composedLast[i] = composed[i];
                composed[i] = &composeTextures[index][i][composeCurrent];
            }
        }
        if (check) {
            unsigned bad = 0;
            if (valid) {
                for (unsigned y = 0; y < 192u * scale; ++y) {
                    auto *a = readback[0] + y / zoom[0] * pitch[0];
                    auto *b = readback[1] + y / zoom[1] * pitch[1];
                    for (unsigned x = 0; x < 256u * scale; ++x)
                        bad += a[x / zoom[0]] != b[x / zoom[1]];
                }
            }
            ScaleTrial::screen(id, flags, valid ? bad : ~0u);
            delete baseline;
        }
