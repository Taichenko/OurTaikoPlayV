// The console's front touch panel, watched between the frames: a tap that is over before the next frame, or that
// comes while one takes long, is not lost.
#ifndef OTPV_TOUCH_VITA_H
#define OTPV_TOUCH_VITA_H

#include <stdint.h>

#include "touch_panel.h"

#define TOUCH_KEPT 16
#define TOUCH_TAKEN (TOUCH_KEPT + 1)

// `struck` is called on the panel's own thread where a finger comes down, for the first one since the game last took the
// samples (it judges one press a frame). What it returns other than 0 is given to the game: the sound is under way.
void touch_start(int (*struck)(int x, int y));
// Into `out`, which has room for TOUCH_TAKEN: the samples since the last call in which fingers came or went, and the
// panel as it is now; their age is as of `now_us`. Returns how many.
int touch_take(TouchSample* out, uint64_t now_us, int* struck);
void touch_judged(void);  // the game has judged what touch_take gave it
void touch_tell(void);  // into the log: how long the drum's strokes took to be heard, judged and seen since the last time

#endif  // OTPV_TOUCH_VITA_H
