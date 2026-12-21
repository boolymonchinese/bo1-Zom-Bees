// Resolution scaling: the render target is a fraction of the display, rounded down to a multiple of `align`
// (GPU-friendly) and never smaller than a floor. Rendering below native resolution and letting the compositor or a
// blit scale it up is the main lever for a steady frame rate on a mobile GPU.
#pragma once

namespace bo1 {

struct RenderSize {
    int width;
    int height;
};

inline RenderSize ScaledRenderSize(int displayW, int displayH, int percent, int align = 8, int minDim = 240) {
    if (displayW < 1) displayW = 1;
    if (displayH < 1) displayH = 1;
    if (percent < 25) percent = 25;
    if (percent > 100) percent = 100;
    if (align < 1) align = 1;
    long w = static_cast<long>(displayW) * percent / 100;
    long h = static_cast<long>(displayH) * percent / 100;
    w = w / align * align;
    h = h / align * align;
    if (w < minDim) w = minDim < displayW ? minDim : displayW;
    if (h < minDim) h = minDim < displayH ? minDim : displayH;
    return {static_cast<int>(w), static_cast<int>(h)};
}

}  // namespace bo1
