#include "remote_load.h"

#ifdef OTPV_ROOMS

#include "draw.h"

RemoteLoad remote_load_at(const RemoteState* s, int seat) {
  const int own = seat == s->seat;
  return own && s->status == REMOTE_RECONNECTING ? REMOTE_LOAD_RECONNECTING : remote_load_of(remote_member(s, seat), remote_member(s, 1 - seat), own);
}

void remote_load_draw(const RemoteState* s, float alpha) {
  if (alpha <= 0.002f) return;
  for (int seat = 0; seat < 2; ++seat) {
    const RemoteLoad load = remote_load_at(s, seat);
    const uint32_t color = load == REMOTE_LOAD_READY ? PLATE_TEAL : load == REMOTE_LOAD_RECONNECTING ? PLATE_ROSE : load == REMOTE_LOAD_WAITING ? PLATE_GOLD : PLATE_PAPER;
    plate_plate(REMOTE_LOAD_X(seat), 1010, 408, 62, with_alpha(color, alpha));
    plate_label_in(remote_load_text(load), 32, REMOTE_LOAD_X(seat), 1008, 370, with_alpha(PLATE_INK, alpha), 0, 0);
  }
}

int remote_load_ahead(void) {
  static const RemoteLoad ALL[] = {REMOTE_LOAD_DOWNLOADING, REMOTE_LOAD_READY, REMOTE_LOAD_WAITING, REMOTE_LOAD_RECONNECTING};
  int there = 1;
  for (int i = 0; i < 4; ++i) there &= plate_label_ahead(remote_load_text(ALL[i]), 32, 370, 0);
  return there;
}

#endif  // OTPV_ROOMS
