#include "prompts.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"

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
  static const char* const LABELS[3] = {"好评", "取消", "差评"};
  static const char* const FACES[3] = {"rating/good.png", "rating/skip.png", "rating/bad.png"};
  static const uint32_t COLORS[3] = {OTPV_RGB(255, 158, 51), OTPV_RGB(184, 199, 224), OTPV_RGB(189, 153, 245)};
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 158));
  sel_nineslice("multi/panel.png", 400, 235, 1120, 610, 32, 96, 96, WHITE);
  sel_text_fit(960, 316, 60, 1000, WHITE, 1, "这张谱怎么样？");
  sel_text_fit(960, 388, 34, 1000, OTPV_RGB(255, 230, 128), 1, p->title);
  for (int i = 0; i < 3; ++i) {
    const float x = ANSWER_X[i];
    sel_nineslice("multi/plate.png", x - 150, 457, 300, 330, 32, 96, 96, COLORS[i]);
    sel_tex(FACES[i], x - 102, 481, 204, 204, WHITE);
    sel_text_fit(x, 727, 44, 260, OTPV_RGB(26, 20, 41), 0, LABELS[i]);
    if (i == p->focus) sel_nineslice("multi/focus.png", x - 167, 438, 334, 364, 44, 120, 120, WHITE);
  }
}

// ---------------------------------------------------------------- offsets
// PlaySettings: 1 ms a step, no limits. Upstream's own settings screen is far larger; its two rows
// here wear the look of its glass panels.

static const float ROW_Y[2] = {400, 580};

void settings_panel_open(SettingsPanel* p) {
  memset(p, 0, sizeof *p);
  p->open = 1;
}

static SettingsAct change(SettingsPanel* p, OtpvSettings* s, int row, int delta) {
  p->row = row;
  int* value = row ? &s->judge_offset_ms : &s->audio_offset_ms;
  *value += delta;
  if (*value > 9999) *value = 9999;
  if (*value < -9999) *value = -9999;
  return SETTINGS_CHANGED;
}

static SettingsAct close_panel(SettingsPanel* p) {
  p->open = 0;
  return SETTINGS_CLOSED;
}

SettingsAct settings_panel_input(SettingsPanel* p, OtpvSettings* s, uint32_t pressed, uint32_t held, float dt_sec) {
  const uint32_t less = OTPV_BTN_LEFT | OTPV_BTN_L, more = OTPV_BTN_RIGHT | OTPV_BTN_R;
  p->shown_sec += dt_sec;
  if (pressed & (OTPV_BTN_CROSS)) return close_panel(p);
  if (pressed & (OTPV_BTN_UP | OTPV_BTN_DOWN)) {
    p->row = (p->row + (pressed & OTPV_BTN_UP ? 2 : 1)) % 3;
    p->held_sec = 0;
    return SETTINGS_MOVED;
  }
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) {
    if (p->row == 2) return close_panel(p);
    ++p->row;
    return SETTINGS_MOVED;
  }
  if (p->row == 2) return SETTINGS_NOTHING;
  if (pressed & OTPV_BTN_TRI) {  // back to the default
    return change(p, s, p->row, p->row ? -s->judge_offset_ms : -s->audio_offset_ms);
  }
  const int direction = held & less || pressed & less ? -1 : held & more || pressed & more ? 1 : 0;
  if (pressed & (less | more)) {
    p->held_sec = 0;
    return change(p, s, p->row, direction);
  }
  if (!direction) return SETTINGS_NOTHING;
  // a held key repeats after 0.4 s, twenty times a second
  const float before = p->held_sec;
  p->held_sec += dt_sec;
  if (p->held_sec < 0.4f || (int)(before * 20) == (int)(p->held_sec * 20)) return SETTINGS_NOTHING;
  return change(p, s, p->row, direction);
}

SettingsAct settings_panel_tap(SettingsPanel* p, OtpvSettings* s, int x, int y) {
  for (int i = 0; i < 2; ++i) {
    if (fabsf((float)y - ROW_Y[i]) > 48) continue;
    if (x >= 1010 && x < 1110) return change(p, s, i, -1);
    if (x >= 1410 && x < 1510) return change(p, s, i, 1);
  }
  if (panel_hit(x, y, 710, 762, 500, 76)) return close_panel(p);
  return SETTINGS_NOTHING;
}

void settings_panel_draw(const SettingsPanel* p, const OtpvSettings* s) {
  static const char* const NAMES[2] = {"偏移 A（音频）", "偏移 B（判定）"};
  static const char* const ABOUT[2] = {"相对音乐移动谱面。负数：提前；正数：推迟。", "只移动判定范围。负数：提前；正数：推迟。"};
  const float a = fminf(1.0f, p->shown_sec / PANEL_FADE_SEC);
  const uint32_t ink = with_alpha(GLASS_INK, a), muted = with_alpha(GLASS_MUTED, a);
  panel_glass(320, 140, 1280, 800, a);
  sel_text_fit(960, 208, 48, 1100, ink, 0, "游戏设置");
  if (p->failed) sel_text_fit(960, 263, 24, 1100, with_alpha(GLASS_WARN, a), 0, "保存失败，请重试");
  for (int i = 0; i < 2; ++i) {
    const float y = ROW_Y[i];
    char value[24];
    if (p->row == i) {
      panel_box(360, y - 60, 1200, 156, 24, with_alpha(GLASS_LIT, a));
      panel_rim(360, y - 60, 1200, 156, 24, with_alpha(GLASS_ACCENT, a));
    }
    panel_text_left(410, y, 36, 560, ink, NAMES[i]);
    panel_text_left(410, y + 58, 24, 1100, muted, ABOUT[i]);
    const int ms = i ? s->judge_offset_ms : s->audio_offset_ms;
    snprintf(value, sizeof value, ms ? "%+d ms" : "%d ms", ms);
    panel_box(1010, y - 38, 500, 76, 38, with_alpha(GLASS_FAINT, a));
    sel_text_fit(1260, y, 36, 280, ink, 0, value);
    panel_dot(1055, y, 56, 56, with_alpha(GLASS_LIT, a));
    panel_dot(1465, y, 56, 56, with_alpha(GLASS_LIT, a));
    sel_text_c(1055, y, 60, ink, 0, "‹");
    sel_text_c(1465, y, 60, ink, 0, "›");
  }
  panel_box(710, 762, 500, 76, 38, with_alpha(p->row == 2 ? OTPV_RGBA(255, 255, 255, 92) : GLASS_LIT, a));
  sel_text_fit(960, 800, 36, 460, ink, 0, "返回");
  sel_text_fit(960, 895, 24, 1100, muted, 0, "↑↓ 选择 · ←→ 每次 1 ms · △ 恢复为 0 · 结算页的“判定详情”会给出建议值");
}
