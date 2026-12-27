#include "touch_panel.h"

static int find(const TouchSample* s, int id) {
  for (int i = 0; i < s->count; ++i)
    if (s->finger[i].id == id) return i;
  return -1;
}

int touch_same_fingers(const TouchSample* a, const TouchSample* b) {
  if (a->count != b->count) return 0;
  for (int i = 0; i < a->count; ++i)
    if (find(b, a->finger[i].id) < 0) return 0;
  return 1;
}

// A frame has one move, to where the pointer is by then: what follows it goes by the frame's time.
static void tell_move(TouchPanel* p, OtpvGame* g) {
  if (p->moved) game_pointer(g, OTPV_POINTER_MOVE, p->x, p->y);
  p->moved = 0;
}

static void follow(TouchPanel* p, OtpvGame* g, const TouchSample* s) {
  int at = -1;
  if (p->down) at = find(s, p->id);
  else
    for (int i = 0; i < s->count && at < 0; ++i)
      if (!p->finger[i].taken) at = i;
  if (at < 0) {
    if (!p->down) return;
    tell_move(p, g);
    game_pointer(g, OTPV_POINTER_UP, p->x, p->y);
    p->down = 0;
    return;
  }
  const int x = s->finger[at].x, y = s->finger[at].y;
  if (p->down) p->moved |= x != p->x || y != p->y;
  p->id = s->finger[at].id;
  p->x = x;
  p->y = y;
  if (!p->down) {
    game_pointer(g, OTPV_POINTER_DOWN, x, y);
    // One that waited for another to go may drag on from here. To lift it as well is no tap.
    if (p->finger[at].stayed) g->pointer.spent = 1;
  }
  p->down = 1;
}

void touch_panel_read(TouchPanel* p, OtpvGame* g, const TouchSample* samples, int count, int ours) {
  for (int k = 0; k < count; ++k) {
    const TouchSample* s = &samples[k];
    const TouchPanel before = *p;
    p->count = s->count;
    g->touch_age_ms = s->age_ms;
    for (int i = 0; i < s->count; ++i) {
      int known = 0;
      while (known < before.count && before.finger[known].id != s->finger[i].id) ++known;
      p->finger[i].id = s->finger[i].id;
      p->finger[i].stayed = known < before.count;
      p->finger[i].taken = known < before.count ? before.finger[known].taken : !ours || game_touch_drum(g, s->finger[i].x, s->finger[i].y);
      p->finger[i].alone = s->count == 1 && ours && (known == before.count || before.finger[known].alone);
      p->finger[i].from_x = known < before.count ? before.finger[known].from_x : s->finger[i].x;
      p->finger[i].from_y = known < before.count ? before.finger[known].from_y : s->finger[i].y;
      if (p->finger[i].taken && p->finger[i].alone && game_lane_slid(g, p->finger[i].from_x, p->finger[i].from_y, s->finger[i].x, s->finger[i].y))
        p->finger[i].taken = 0;
    }
    if (ours) follow(p, g, s);
  }
  if (ours) tell_move(p, g);
}
