// The port's own, not upstream's: practice's lane dragged by a finger. What the finger holds, where in the chart it takes
// it, and from when on it drags at all. Times are chart ms, distances design px.
#ifndef OTPV_SCRUB_H
#define OTPV_SCRUB_H

#include <stddef.h>

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

// On the console 17 px are a millimetre. While it plays a tap there strikes the drum: one that slips is none of these.
#define SCRUB_PLAYING_PX 64
#define SCRUB_PLAYING_MS 500.0  // a finger that has rested for longer rests
#define SCRUB_PAUSED_PX 16
// px each ms of the chart: a note slower than the one runs ahead of the finger, one faster than the other behind it.
#define SCRUB_SLOWEST 0.1
#define SCRUB_FASTEST 30.0

// A note or a bar line, as NoteScroll.Place moves it (lane_place in game.c).
typedef struct {
  int mode, route;  // #NMSCROLL 0, else the route whose beat clock it goes by
  double px;        // towards the judge, each ms or each sixteenth of that clock; below 0 it comes from the left
  double still_ms;  // #SUDDEN: it stands until then, -1e30 for none
} LaneHold;

LaneHold scrub_hold(int mode, int route, double scroll, double bpm, double speed, double still_ms);

// Where the finger is and where the chart is go together over the whole song, piece by piece: always both the same way.
typedef struct {
  struct ScrubKnot { double ms, px; } * knots;
  int count, way;
  double x, px;  // where the finger took hold
} ScrubMap;

// From a finger at `x` when the chart is at `ms`; it goes no further than from `low` to `high`. 0 without the memory for it.
int scrub_begin(ScrubMap* m, const OtpvLoadedChart* c, const LaneHold* hold, double speed, double low, double high, double ms, double x);
double scrub_at(const ScrubMap* m, double x);
void scrub_free(ScrubMap* m);

// Whether a finger that has gone so far since it came down, `ms` ago, drags the lane.
int scrub_drags(int playing, int dx, int dy, double ms);

void scrub_time(char* out, size_t size, double ms);  // "1:23.456"

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SCRUB_H
