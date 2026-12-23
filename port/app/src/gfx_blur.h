// The blur behind frosted glass, for both renderers: GlassBlur.shader's dual filter. Upstream halves the
// 1920 x 1080 picture four times and doubles it three times. The picture is at the first half here, so it
// is halved three times (to 120 x 68) and doubled twice; the last doubling is the plate's own bilinear read.
#ifndef OTPV_GFX_BLUR_H
#define OTPV_GFX_BLUR_H

#define GFX_BLUR_DOWN 3
#define GFX_BLUR_PASSES 5

typedef struct { float x, y, weight; } GfxBlurTap;  // off by x, y texels of the picture being read

#define GFX_BLUR_DOWN_TAPS 5
static const GfxBlurTap k_blur_down[GFX_BLUR_DOWN_TAPS] = {
    {0, 0, 4 / 8.0f}, {-0.5f, -0.5f, 1 / 8.0f}, {0.5f, 0.5f, 1 / 8.0f}, {0.5f, -0.5f, 1 / 8.0f}, {-0.5f, 0.5f, 1 / 8.0f}};

#define GFX_BLUR_UP_TAPS 8
static const GfxBlurTap k_blur_up[GFX_BLUR_UP_TAPS] = {
    {-1, 0, 1 / 12.0f}, {-0.5f, 0.5f, 2 / 12.0f}, {0, 1, 1 / 12.0f}, {0.5f, 0.5f, 2 / 12.0f},
    {1, 0, 1 / 12.0f},  {0.5f, -0.5f, 2 / 12.0f}, {0, -1, 1 / 12.0f}, {-0.5f, -0.5f, 2 / 12.0f}};

#endif  // OTPV_GFX_BLUR_H
