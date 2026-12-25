#include "pace.h"

#include <math.h>

#define DEPTH 3        // vita2d has three buffers, and up to two frames wait to be shown
#define QUEUE_MOST 8   // more than this under way: the display's reports are not to be used
#define DEEPER 8       // frames until a longer way is believed, and
#define SHALLOWER 120  // a shorter one
#define BURST 2
#define ASTRAY 3       // frames until a time more than half a refresh off is taken as it is
#define FOLLOW 16      // of what the refreshes are off from PACE_REFRESH_US, a frame takes up one in so many

static int after(unsigned a, unsigned b) { return (int)(a - b); }

uint64_t pace_begin(Pace* p, uint64_t now_us, unsigned refresh, const PaceDisplay* d, unsigned handed,
                    uint64_t handed_us, int gpu_us) {
  const int waiting = after(handed, d->shown);
  if (!d->shown || waiting < 0 || waiting > QUEUE_MOST) {
    p->running = 0;
    p->told_us = fmax(p->told_us, (double)now_us);
    return (uint64_t)p->told_us;
  }
  if (!p->depth) p->depth = DEPTH;
  const int passed = p->running ? after(refresh, p->began) : 1;
  p->began = refresh;

  // One a refresh from the next on, and behind the frame before it: no frame comes sooner.
  unsigned at = (after(d->shown_at, refresh) > 0 ? d->shown_at : refresh) + 1 + (unsigned)waiting;
  // After a stall the frame it held up is alone under way, and may not be drawn by the next refresh.
  if (waiting == 1 && passed > 1 &&
      (double)handed_us + gpu_us > (double)d->blank_us + (after(refresh, d->blank) + 1) * PACE_REFRESH_US) ++at;
  const int soonest = after(at, refresh);
  if (p->running && after(p->at + 1, at) > 0) at = p->at + 1;

  // No further ahead than the queue is long, or it would be told a time that is still to come; but for the one or
  // two frames begun at once when a stall is over, and shown one after the other.
  const int ahead = after(at, refresh);
  p->deeper = ahead > p->depth ? p->deeper + 1 : 0;
  p->shallower = ahead < p->depth && passed == 1 ? p->shallower + 1 : 0;
  if (p->deeper >= DEEPER) ++p->depth, p->deeper = 0;
  if (p->shallower >= SHALLOWER) --p->depth, p->shallower = 0;
  if (ahead > p->depth + (soonest <= p->depth && p->deeper <= BURST)) at = refresh + (unsigned)p->depth;
  const unsigned told = at - (unsigned)p->depth;

  // This refresh began at most one ago, also where the thread that told of the last one woke up late.
  double began = (double)d->blank_us + after(refresh, d->blank) * PACE_REFRESH_US;
  began = fmin((double)now_us, fmax((double)now_us - PACE_REFRESH_US, began));
  const double exact = began + after(told, refresh) * PACE_REFRESH_US;
  double us = p->told_us + after(told, p->told) * PACE_REFRESH_US;
  p->astray = p->running && fabs(exact - us) > PACE_REFRESH_US / 2 ? p->astray + 1 : 0;
  if (!p->running || p->astray >= ASTRAY) us = exact;
  else if (!p->astray) us += (exact - us) / FOLLOW;
  p->running = 1;
  p->at = at;
  p->told = told;
  p->told_us = fmax(p->told_us, us);
  return (uint64_t)p->told_us;
}
