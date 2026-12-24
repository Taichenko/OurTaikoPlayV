// The console's front touch panel, watched between the frames: a tap that is over before the next frame, or that
// comes while one takes long, is not lost.
#ifndef OTPV_TOUCH_VITA_H
#define OTPV_TOUCH_VITA_H

#include "touch_panel.h"

#define TOUCH_KEPT 16
#define TOUCH_TAKEN (TOUCH_KEPT + 1)

void touch_start(void);
// Into `out`, which has room for TOUCH_TAKEN: the samples since the last call in which fingers came or went, and the
// panel as it is now. Returns how many.
int touch_take(TouchSample* out);

#endif  // OTPV_TOUCH_VITA_H
