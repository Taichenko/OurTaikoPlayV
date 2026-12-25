// How well the console keeps up, screen by screen, for log.txt: what a frame took of the CPU and of the GPU, how many
// came late, and what the display showed of them. Lines when a screen is left, every half a minute in it, and when a
// frame was held up. It also tells each frame its time (pace.h), as it knows what is on the display.
#ifndef OTPV_FRAMES_VITA_H
#define OTPV_FRAMES_VITA_H

#include <stdint.h>

// What a frame's time went to, in order: the log and the buttons; touch, keyboard and music; the game's rules; the 3D
// Don; drawing; ending the scenes; waiting for room in the display's queue.
enum { FRAME_TOP, FRAME_INPUT, FRAME_UPDATE, FRAME_DON, FRAME_RENDER, FRAME_END, FRAME_SWAP, FRAME_PARTS };

// As a frame begins, at `now_us`: the time to tell it.
uint64_t frames_begin(uint64_t now_us);

// What the frame so far went to, by work.h and locks_vita.h.
const char* frames_told(void);

// At the end of a frame, once it is handed over. `unseen`: the cover is shut in front of it.
void frames_done(int screen, int unseen, const int us[FRAME_PARTS]);

// The frame at hand shows a stroke that the panel had at `seen_us`.
void frames_touched(uint64_t seen_us);
// How many of those are on the display since the last call, the time that took them together, and the longest.
void frames_touches_shown(int* count, int* us, int* most_us);

// The clocks as the console tells them, and what the CPU's is by the time a known loop takes: it is a few dozen us.
void frames_clocks(char* out, int size);

#endif  // OTPV_FRAMES_VITA_H
