// What the fingers on the front touch panel do from one sample of it to the next: each that comes down strikes the
// touch drum where there is one, and of the others the first is the pointer. Nothing in here is the console's.
#ifndef OTPV_TOUCH_PANEL_H
#define OTPV_TOUCH_PANEL_H

#include "game.h"

#define TOUCH_FINGERS 8

typedef struct {
  int count;
  struct { int id, x, y; } finger[TOUCH_FINGERS];  // design px; a finger keeps its id until it is lifted
  double age_ms;                                   // how long before the frame's presses are read it was taken
} TouchSample;

typedef struct {
  int count;
  struct { int id, taken, stayed, from_x, from_y, alone; } finger[TOUCH_FINGERS];  // those on the panel; taken: no pointer until it is lifted;
                                                   // stayed: it was there in the sample before; alone: ever since it came down
  int down, id, x, y, moved;                        // the pointer
} TouchPanel;

// Whether the same fingers are down, wherever they are now.
int touch_same_fingers(const TouchSample* a, const TouchSample* b);
// Once a frame, with the samples since the last, the oldest first and the panel as it is now at the end.
// `ours` is 0 while the panel is somebody else's: a finger that comes down then is not the game's either once it is not.
void touch_panel_read(TouchPanel* p, OtpvGame* g, const TouchSample* samples, int count, int ours);

#endif  // OTPV_TOUCH_PANEL_H
