#include "modes.h"

#include <string.h>

#include "game.h"
#include "lang.h"

enum { MODES = 2, STEPS = 12 };

static const unsigned char CODES[MODES][STEPS] = {
    {CODE_UP, CODE_UP, CODE_DOWN, CODE_DOWN, CODE_LEFT, CODE_RIGHT, CODE_LEFT, CODE_RIGHT, CODE_A, CODE_B, CODE_A, CODE_B},
    {CODE_DOWN, CODE_DOWN, CODE_UP, CODE_UP, CODE_RIGHT, CODE_LEFT, CODE_RIGHT, CODE_LEFT, CODE_B, CODE_A, CODE_B, CODE_A}};
static const char* const SAID[MODES][2] = {
    {N_("「远程双人」已重新隐藏。"), N_("标题画面已显示「远程双人」。")},
    {N_("「世界」已重新隐藏。"), N_("标题画面已显示「世界」。")}};

static int* flag(OtpvSettings* s, int mode) { return mode ? &s->world_mode : &s->remote_two_player; }

int modes_enterable(void) {
  return (REMOTE_TWO_PLAYER_SCREEN >= 0 ? MODE_REMOTE_TWO_PLAYER : 0) | (WORLD_MODE_SCREEN >= 0 ? MODE_WORLD : 0);
}

int modes_shown(const OtpvSettings* s) {
  return modes_enterable() & ((s->remote_two_player ? MODE_REMOTE_TWO_PLAYER : 0) | (s->world_mode ? MODE_WORLD : 0));
}

int modes_show_all(OtpvSettings* s) {
  const int lacking = modes_enterable() & ~modes_shown(s);
  for (int i = 0; i < MODES; ++i)
    if (lacking >> i & 1) *flag(s, i) = 1;
  return lacking;
}

void mode_codes_reset(ModeCodes* c) { memset(c, 0, sizeof *c); }

// SecretCode.Enter: 1 when it was the last of the code, which then begins anew.
static int enter(const unsigned char* steps, int* entered, int press) {
  unsigned char row[STEPS];
  int n = *entered;
  memcpy(row, steps, (size_t)n);
  row[n++] = (unsigned char)press;
  // After a wrong press the last ones may themselves begin the code: a third up leaves two of them.
  int from = 0;
  while (memcmp(steps, row + from, (size_t)(n - from))) ++from;
  *entered = (n - from) % STEPS;
  return n - from == STEPS;
}

int mode_codes_enter(ModeCodes* c, OtpvSettings* s, int press, const char** said) {
  const int enterable = modes_enterable();
  int letters = 0, done = -1;
  *said = NULL;
  for (int i = 0; i < MODES; ++i) {
    if (!(enterable >> i & 1)) continue;
    letters = letters || CODES[i][c->entered[i]] >= CODE_A;
    if (enter(CODES[i], &c->entered[i], press) && done < 0) done = i;
  }
  if (done < 0) return letters && press >= CODE_A;
  int* const on = flag(s, done);
  *on = !*on;
  *said = tr(SAID[done][*on]);
  return 1;
}
