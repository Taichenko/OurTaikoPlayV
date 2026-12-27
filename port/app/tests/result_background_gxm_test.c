// result_background_test by the console's renderer, over the GPU of fake_gxm.h: its sampling, its opaque parts sent
// first and its depth are what could cut the backdrop there and not here. Without its fonts, so without words.
#include "fake_gxm.h"

#include "../src/gfx_vita2d.c"

#define OTPV_ON_GXM
#include "result_background_test.c"
