// The sticks as buttons: one press a push, whatever the hand and a worn stick do.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/game.h"
#include "../src/stick.h"

static int s_fail = 0;
static void want(const char* what, int got, int expected) {
  const int ok = got == expected;
  printf("%s %-58s %d%s", ok ? "ok  " : "FAIL", what, got, ok ? "\n" : "");
  if (!ok) printf(" (want %d)\n", expected);
  s_fail |= !ok;
}

static Stick stick;
static uint32_t held;
static int presses;
// To a place from the middle, as main_vita.c does it; the buttons that go down.
static uint32_t to(int x, int y) {
  x += 128, y += 128;
  const uint32_t now = stick_held(&stick, 0, x < 0 ? 0 : x > 255 ? 255 : x, y < 0 ? 0 : y > 255 ? 255 : y), edge = now & ~held;
  held = now;
  presses += edge != 0;
  return edge;
}
static uint32_t at(double degrees, int far) {  // clockwise from the right
  return to((int)lround(cos(degrees / 57.29578) * far), (int)lround(sin(degrees / 57.29578) * far));
}
static void fresh(void) {
  memset(&stick, 0, sizeof stick);
  held = 0;
  presses = 0;
}
// Noise that is the same each time.
static int tremble(int by) {
  static unsigned seed = 1;
  seed = seed * 1103515245u + 12345u;
  return (int)(seed >> 16) % (2 * by + 1) - by;
}

int main(void) {
  want("left", to(-127, 0), OTPV_BTN_LS_LEFT);
  want("held is no other press", to(-127, 0), 0);
  want("let go", (int)(to(0, 0) | held), 0);
  want("right", to(127, 0), OTPV_BTN_LS_RIGHT);
  to(0, 0);
  want("up", to(0, -128), OTPV_BTN_LS_UP);
  to(0, 0);
  want("down", to(0, 127), OTPV_BTN_LS_DOWN);
  fresh();
  Stick right = {0};
  want("the right one's", (int)stick_held(&right, 1, 0, 128), OTPV_BTN_RS_LEFT);
  memset(&right, 0, sizeof right);
  want("the right one's down", (int)stick_held(&right, 1, 128, 255), OTPV_BTN_RS_DOWN);

  // The middle: a stick at rest, which drifts, and one that springs back past it.
  fresh();
  for (int i = 0; i < 600; ++i) to(38 + tremble(6), -20 + tremble(6));
  want("one that rests off the middle strikes nothing", presses, 0);
  to(-120, 0);
  for (int i = 0; i < 60; ++i) to(38 + tremble(5), 0);
  to(-120, 0);
  want("and is let go there", presses, 2);
  fresh();
  to(-120, 0);
  to(40, 5), to(-20, 0), to(10, 0), to(0, 0);
  want("springing back is no press", presses, 1);
  want("all corners are the middle's", (int)stick_held(&(Stick){0}, 0, 128, 128), 0);

  // The threshold is two.
  fresh();
  for (int i = 0; i < 600; ++i) to(70 + tremble(12), 0);
  want("one that trembles where it begins strikes once", presses, 1);
  for (int far = 58; far >= 46; --far) to(far, 0);
  want("still held", held == OTPV_BTN_LS_RIGHT && presses == 1, 1);
  to(44, 0);
  want("until here", (int)held, 0);
  to(60, 0);
  want("and that far again is no press yet", presses, 1);

  // The diagonal.
  for (int way = 0; way < 4; ++way) {
    fresh();
    for (int i = 0; i < 600; ++i) at(45 + 90 * way + tremble(12), 110 + tremble(8));
    want("one that wavers about a diagonal strikes once", presses, 1);
  }
  fresh();
  want("a push nearer up is up", at(-50, 120), OTPV_BTN_LS_UP);
  fresh();
  want("nearer right is right", at(-40, 120), OTPV_BTN_LS_RIGHT);
  want("it stays so to 60 degrees", (int)at(-57, 120), 0);
  want("and past them it is up", at(-63, 120), OTPV_BTN_LS_UP);
  want("where it stays", (int)at(-35, 120), 0);
  want("until as far the other way", at(-27, 120), OTPV_BTN_LS_RIGHT);

  // Without the middle between.
  fresh();
  to(-125, 0);
  want("thrown over, it strikes the other side", to(125, 0), OTPV_BTN_LS_RIGHT);
  want("and back", to(-125, 0), OTPV_BTN_LS_LEFT);
  fresh();
  to(-125, 0);
  want("not yet over is neither", (int)(to(55, 0) | held), 0);
  want("now it is", to(80, 0), OTPV_BTN_LS_RIGHT);
  fresh();
  for (int degrees = 0; degrees <= 360; degrees += 3) at(degrees, 120);
  want("round the rim: each side, and the first again", presses, 5);
  fresh();
  for (int i = 0; i < 10; ++i) {
    static const int ROLL[4] = {120, 60, 20, 60};  // eight presses a second at 60 frames, let go for but one
    for (int k = 0; k < 4; ++k) to(0, ROLL[k]);
  }
  want("a quick roll loses none", presses, 10);
  // menu_buttons: a stick is the directional button of its side.
  uint32_t spent = 0, pressed = OTPV_BTN_LS_UP | OTPV_BTN_UP | OTPV_BTN_L, down = pressed;
  menu_buttons(&spent, 1, &pressed, &down);
  want("one with the button of that side", pressed == (OTPV_BTN_UP | OTPV_BTN_L) && down == pressed, 1);
  pressed = OTPV_BTN_RS_UP;
  down = OTPV_BTN_LS_UP | OTPV_BTN_RS_UP;
  menu_buttons(&spent, 1, &pressed, &down);
  want("the other stick a frame later: no second press", pressed == 0 && down == OTPV_BTN_UP, 1);
  pressed = down = OTPV_BTN_LS_LEFT;
  menu_buttons(&spent, 0, &pressed, &down);
  want("no menu: a button of its own", pressed == OTPV_BTN_LS_LEFT && !down, 1);
  pressed = down = OTPV_BTN_LS_DOWN;
  menu_buttons(&spent, 1, &pressed, &down);
  want("it has not been back since", pressed | down, 0);
  pressed = OTPV_BTN_RS_LEFT;
  down = OTPV_BTN_LS_DOWN | OTPV_BTN_RS_LEFT;
  menu_buttons(&spent, 1, &pressed, &down);
  want("which is nothing to the other one", pressed == OTPV_BTN_LEFT && down == OTPV_BTN_LEFT, 1);

  printf(s_fail ? "stick: FAILED\n" : "stick: all as wanted\n");
  return s_fail;
}
