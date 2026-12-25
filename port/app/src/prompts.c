#include "prompts.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "hints.h"
#include "lang.h"
#include "text.h"

// ---------------------------------------------------------------- ChartRatingPrompt

static const float ANSWER_X[3] = {620, 960, 1300};

void rating_open(RatingPrompt* p, const char* song_title) {
  memset(p, 0, sizeof *p);
  p->open = 1;
  snprintf(p->title, sizeof p->title, "%s", song_title);
}

int rating_input(RatingPrompt* p, uint32_t pressed, int* moved) {
  const int ka = !!(pressed & (OTPV_BTN_RIGHT | OTPV_BTN_R)) - !!(pressed & (OTPV_BTN_LEFT | OTPV_BTN_L));
  *moved = 0;
  if (pressed & OTPV_BTN_CROSS) return 0;
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) return 1 - p->focus;
  if (ka) {
    p->focus = (p->focus + ka + 3) % 3;
    *moved = 1;
  }
  return RATING_NONE;
}

int rating_tap(RatingPrompt* p, int x, int y) {
  (void)p;
  for (int i = 0; i < 3; ++i)
    if (panel_hit(x, y, ANSWER_X[i] - 150, 457, 300, 330)) return 1 - i;
  return RATING_NONE;
}

void rating_draw(const RatingPrompt* p) {
  static const char* const LABELS[3] = {N_("好评"), N_("不评价"), N_("何意味")};
  static const char* const FACES[3] = {"rating/good.png", "rating/skip.png", "rating/bad.png"};
  static const uint32_t COLORS[3] = {OTPV_RGB(255, 158, 51), OTPV_RGB(184, 199, 224), OTPV_RGB(189, 153, 245)};
  static const SliceBorder PLATE = {32, 30, 32, 36};  // plate.png.meta
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 158));
  sel_nineslice("multi/panel.png", 400, 235, 1120, 610, 32, 96, 96, WHITE);
  sel_text_fit(960, 316, 60, 1000, WHITE, 1, tr("这张谱怎么样？"));
  sel_text_fit(960, 388, 34, 1000, OTPV_RGB(255, 230, 128), 1, p->title);
  for (int i = 0; i < 3; ++i) {
    const float x = ANSWER_X[i];
    sel_sliced("multi/plate.png", x - 150, 457, 300, 330, PLATE, 96, 96, COLORS[i]);
    if (i == p->focus) sel_nineslice("multi/focus.png", x - 167, 438, 334, 364, 44, 120, 120, WHITE);
    sel_tex(FACES[i], x - 102, 481, 204, 204, WHITE);
    sel_text_fit(x, 727, 44, 260, OTPV_RGB(26, 20, 41), 0, tr(LABELS[i]));
  }
  const Hint KEYS[] = {{HINT_LEFT_RIGHT, HINT_NONE, tr("选择"), 0}, {HINT_CIRCLE, HINT_NONE, tr("确定"), 0}, {HINT_CROSS, HINT_NONE, tr("不评价"), 0}};
  const float plate = fmaxf(580, hints_width(KEYS, 3) + 56);
  sel_sliced("multi/plate.png", 960 - plate * 0.5f, 864, plate, 72, PLATE, 96, 96, OTPV_RGB(255, 250, 232));
  hints_line(KEYS, 3, 960, 900, OTPV_RGB(44, 37, 31), 1);
}
