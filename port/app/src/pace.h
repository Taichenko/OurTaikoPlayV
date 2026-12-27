// The time a frame is told. The CPU runs up to three refreshes ahead of the display and makes frames in bursts after
// a stall, but they are shown one a refresh: a frame is told the refresh it will be shown at, less the refreshes that
// it is under way while all goes well. So motion is as even as the display is, and on average the time is the
// clock's, as it was: neither the music nor the judging moves. Nothing in here is the console's.
#ifndef OTPV_PACE_H
#define OTPV_PACE_H

#include <stdint.h>

#define PACE_REFRESH_US (1001000.0 / 60)  // 59.94 a second

// What the display did so far. Refreshes are counted by the console and may wrap around.
typedef struct {
  unsigned shown, shown_at;  // pictures, and the refresh the last of them comes on with
  unsigned blank;            // a refresh, and when it began
  uint64_t blank_us;
} PaceDisplay;

typedef struct {
  int running;
  int depth;                 // refreshes from a frame's begin to its picture, with the queue full
  int deeper, shallower;     // frames in a row that say otherwise
  int astray;                // and that were told a time far from the refresh's
  unsigned at, told;         // the refreshes the last frame is expected at, and was told
  unsigned began;            // the refresh it was begun in
  double told_us;
} Pace;

// As a frame begins at `now_us`, in refresh `refresh`, after `handed` frames of which the last was handed over at
// `handed_us` and the GPU usually takes `gpu_us`. Returns the time to tell it, never one before the last.
uint64_t pace_begin(Pace* p, uint64_t now_us, unsigned refresh, const PaceDisplay* d, unsigned handed,
                    uint64_t handed_us, int gpu_us);

#endif  // OTPV_PACE_H
