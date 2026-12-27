// The way a player's four keys take over plates that are moved between by place (plates.h).
#ifndef PLATES_WALK_H
#define PLATES_WALK_H

#include <math.h>
#include <string.h>

#include "../src/game.h"
#include "../src/plates.h"

// The next key on the way to `key`; 0 once there, and when there is none.
static uint32_t plates_walk(const Plates* ui, const char* key) {
  const int to = plates_find(ui, key);
  if (to < 0 || ui->focus < 0 || ui->focus == to) return 0;
  const float down = ui->plates[to].y - ui->plates[ui->focus].y;
  if (fabsf(down) >= 12) return down > 0 ? OTPV_BTN_DOWN : OTPV_BTN_UP;
  return ui->plates[to].x > ui->plates[ui->focus].x ? OTPV_BTN_RIGHT : OTPV_BTN_LEFT;
}

#endif  // PLATES_WALK_H
