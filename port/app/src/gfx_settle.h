// Where an upright piece of a texture goes, for both renderers (gfx.h, gfx_texture_draw_uv).
#ifndef OTPV_GFX_SETTLE_H
#define OTPV_GFX_SETTLE_H

#include <math.h>

// One axis: `texels` shown on `*shown` pixels from `*at`. A design size that is odd leaves half a pixel
// over once the picture is stored at half the size; it is shown texel for pixel as well.
static inline void gfx_settle(float* at, float* shown, float texels) {
  const float size = fabsf(texels), over = fabsf(*shown - size), f = *at - floorf(*at);
  if (over > 0.001f && fabsf(over - 0.5f) > 0.001f) return;
  *shown = size;
  if (fabsf(f - 0.5f) < 0.001f) *at = floorf(*at);
}

#endif  // OTPV_GFX_SETTLE_H
