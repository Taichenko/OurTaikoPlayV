#include "stick.h"

#include <stdlib.h>

#include "game.h"

// From the middle, of the 128 there are to the rim. A Vita's stick rests up to some 30 off, more once it is worn,
// and passes the middle by a little when it is let go; neither may strike, and a stick that rests off must
// still be let go. In between it stays as it was, or it would strike again and again where it trembles.
#define PUSHED 70
#define LET_GO 45

uint32_t stick_held(Stick* s, int right, int x, int y) {
  // The sides in the order of the buttons: left, right, up, down.
  static const signed char ALONG[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
  x -= 128;
  y -= 128;
  const int far = x * x + y * y;
  if (s->side) {
    // It keeps its side to 60 degrees off, not to the 45 where the next one's begin, so that a push that wavers
    // about a diagonal is one press. Over to another side without the middle between is a press of that one.
    const int along = x * ALONG[s->side - 1][0] + y * ALONG[s->side - 1][1], across = abs(x * ALONG[s->side - 1][1]) + abs(y * ALONG[s->side - 1][0]);
    if (far < LET_GO * LET_GO || along <= 0 || across * 100 > along * 173) s->side = 0;
  }
  if (!s->side && far >= PUSHED * PUSHED) s->side = 1 + (abs(x) >= abs(y) ? x > 0 : 2 + (y > 0));
  return s->side ? (uint32_t)(right ? OTPV_BTN_RS_LEFT : OTPV_BTN_LS_LEFT) << (s->side - 1) : 0;
}

#define PAD (OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_UP | OTPV_BTN_DOWN)

static uint32_t as_pad(uint32_t buttons) {
  static const uint32_t SIDES[4] = {OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_UP, OTPV_BTN_DOWN};
  uint32_t out = buttons & ~(uint32_t)OTPV_BTN_STICKS;
  for (int i = 0; i < 4; ++i)
    if (buttons & (uint32_t)(OTPV_BTN_LS_LEFT | OTPV_BTN_RS_LEFT) << i) out |= SIDES[i];
  return out;
}

void menu_buttons(uint32_t* spent, int listens, uint32_t* pressed, uint32_t* held) {
  static const uint32_t STICKS[2] = {OTPV_BTN_LS_LEFT * 0xFu, OTPV_BTN_RS_LEFT * 0xFu};
  if (!listens) {
    *spent = *held | *pressed;
    *held = 0;
    return;
  }
  uint32_t still = *spent & *held;
  for (int i = 0; i < 2; ++i)
    if (*spent & STICKS[i] && *held & STICKS[i]) {
      still |= STICKS[i];
      *pressed &= ~STICKS[i];
    }
  *spent = still;
  *held &= ~still;
  const uint32_t before = as_pad(*held & ~*pressed) & PAD;
  *pressed = as_pad(*pressed) & ~before;
  *held = as_pad(*held);
}
