// The skin's Lumen timelines (Animations/*.txt) as port/tools/lumen_bake.py bakes them.
#ifndef OTPV_LUMEN_H
#define OTPV_LUMEN_H

// Linear keyframe track: interleaved (frame, value) float pairs, clamped outside.
typedef struct { const float* keys; int n; float first; float last; } OtpvLumen;

float lumen_sample(const OtpvLumen* c, float f, float def);

#endif  // OTPV_LUMEN_H
