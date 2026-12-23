#include "prompts.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"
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

enum { ROW_AUDIO, ROW_JUDGE, ROW_LYRICS, ROW_BACK, ROWS };
static const float ROW_Y[3] = {362, 520, 678};

// SettingsOverlayView.Update
#define PANEL_OPEN_SEC 0.18f
#define PANEL_CLOSE_SEC 0.12f
#define BUMP_SEC 0.2f

static void row_rect(int row, float out[4]) {
  const float back[4] = {710, 786, 500, 76}, other[4] = {360, row < ROW_BACK ? ROW_Y[row] - 54 : 0, 1200, 142};
  memcpy(out, row == ROW_BACK ? back : other, sizeof back);
}

void settings_panel_open(SettingsPanel* p, const OtpvSettings* s) {
  memset(p, 0, sizeof *p);
  p->knob = s->lyrics ? 24 : -24;
  p->open = p->visible = 1;
  p->bump_sec = BUMP_SEC;
  p->lit[0] = 1;
  row_rect(0, p->ring);
}

void settings_panel_update(SettingsPanel* p, const OtpvSettings* s, float dt_sec) {
  if (!p->visible) return;
  p->fade_sec += dt_sec;
  p->clock += dt_sec;
  p->bump_sec += dt_sec;
  if (!p->open && p->fade_sec >= PANEL_CLOSE_SEC) p->visible = 0;
  float goal[4];
  row_rect(p->row, goal);
  const float ring = 1.0f - expf(-30.0f * dt_sec), light = 1.0f - expf(-20.0f * dt_sec);
  for (int i = 0; i < 4; ++i) p->ring[i] += (goal[i] - p->ring[i]) * ring;
  p->knob += ((s->lyrics ? 24.0f : -24.0f) - p->knob) * (1.0f - expf(-26.0f * dt_sec));
  for (int i = 0; i < ROWS; ++i) p->lit[i] += ((i == p->row ? 1.0f : 0.0f) - p->lit[i]) * light;
}

static SettingsAct change(SettingsPanel* p, OtpvSettings* s, int row, int delta) {
  p->row = row;
  if (row == ROW_LYRICS) {
    s->lyrics = !s->lyrics;
    return SETTINGS_CHANGED;
  }
  int* value = row ? &s->judge_offset_ms : &s->audio_offset_ms;
  *value += delta;
  if (*value > 9999) *value = 9999;
  if (*value < -9999) *value = -9999;
  return SETTINGS_CHANGED;
}

static SettingsAct close_panel(SettingsPanel* p) {
  p->open = 0;
  p->fade_sec = 0;
  return SETTINGS_CLOSED;
}

// The list stops at its ends, where the ring bumps without a sound.
static SettingsAct move_row(SettingsPanel* p, int delta) {
  const int to = p->row + delta;
  if (to < 0 || to >= ROWS) {
    p->bump = delta;
    p->bump_sec = 0;
    return SETTINGS_NOTHING;
  }
  p->row = to;
  return SETTINGS_MOVED;
}

SettingsAct settings_panel_input(SettingsPanel* p, OtpvSettings* s, uint32_t pressed, uint32_t held, float dt_sec) {
  const uint32_t less = OTPV_BTN_LEFT | OTPV_BTN_L, more = OTPV_BTN_RIGHT | OTPV_BTN_R;
  const uint32_t arrows = less | more | OTPV_BTN_UP | OTPV_BTN_DOWN;
  if (pressed & (OTPV_BTN_CROSS)) return close_panel(p);
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) {
    if (p->row == ROW_BACK) return close_panel(p);
    if (p->row == ROW_LYRICS) return change(p, s, p->row, 0);
    return move_row(p, 1);
  }
  if ((pressed & OTPV_BTN_TRI) && p->row < ROW_LYRICS)  // back to the default
    return change(p, s, p->row, p->row ? -s->judge_offset_ms : -s->audio_offset_ms);
  // SettingsOverlay.Press: a held key repeats from 0.35 s on, faster the longer it is held.
  uint32_t key = pressed & arrows;
  if (key) {
    p->held_sec = 0;
    p->repeat_at = 0.35f;
  } else {
    key = held & arrows;
    if (!key) return SETTINGS_NOTHING;
    p->held_sec += dt_sec;
    if (p->held_sec < p->repeat_at) return SETTINGS_NOTHING;
    p->repeat_at = p->held_sec + (p->held_sec > 1.5f ? 0.025f : p->held_sec > 0.8f ? 0.05f : 0.09f);
  }
  if (key & (OTPV_BTN_UP | OTPV_BTN_DOWN)) {
    const int delta = key & OTPV_BTN_UP ? -1 : 1;
    // A held key does not go on bumping.
    if (!(pressed & arrows) && (p->row + delta < 0 || p->row + delta >= ROWS)) return SETTINGS_NOTHING;
    return move_row(p, delta);
  }
  if (p->row == ROW_BACK) return SETTINGS_NOTHING;
  // A switch turns to the side it is pushed to, and held it stays there.
  if (p->row == ROW_LYRICS && (!(pressed & key) || s->lyrics == !(key & less))) return SETTINGS_NOTHING;
  return change(p, s, p->row, key & less ? -1 : 1);
}

SettingsAct settings_panel_tap(SettingsPanel* p, OtpvSettings* s, int x, int y) {
  for (int i = 0; i < 2; ++i) {
    if (fabsf((float)y - ROW_Y[i]) > 48) continue;
    if (x >= 1010 && x < 1110) return change(p, s, i, -1);
    if (x >= 1410 && x < 1510) return change(p, s, i, 1);
  }
  if (panel_hit(x, y, 1396, (int)ROW_Y[ROW_LYRICS] - 48, 134, 96)) return change(p, s, ROW_LYRICS, 0);
  if (panel_hit(x, y, 710, 786, 500, 76)) return close_panel(p);
  return SETTINGS_NOTHING;
}

// The panel grows into its place about the middle of the screen; everything on it is placed through these.
static float s_grown = 1.0f;
static float at_x(float x) { return 960.0f + (x - 960.0f) * s_grown; }
static float at_y(float y) { return 540.0f + (y - 540.0f) * s_grown; }
static void box(float x, float y, float w, float h, float radius, uint32_t color) {
  panel_box(at_x(x), at_y(y), w * s_grown, h * s_grown, radius * s_grown, color);
}
static void rim(float x, float y, float w, float h, float radius, uint32_t color) {
  panel_rim(at_x(x), at_y(y), w * s_grown, h * s_grown, radius * s_grown, color);
}
static void words(float cx, float cy, float size, float max_w, uint32_t color, const char* s) {
  sel_text_fit(at_x(cx), at_y(cy), size * s_grown, max_w * s_grown, color, 0, s);
}
static void words_left(float x, float cy, float size, float max_w, uint32_t color, const char* s) {
  panel_text_left(at_x(x), at_y(cy), size * s_grown, max_w * s_grown, color, s);
}

static uint32_t mix(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;
  for (int k = 0; k < 32; k += 8) {
    const float from = (float)((a >> k) & 255), to = (float)((b >> k) & 255);
    out |= (uint32_t)(from + (to - from) * t + 0.5f) << k;
  }
  return out;
}

void settings_panel_draw(const SettingsPanel* p, const OtpvSettings* s) {
  static const char* const NAMES[3] = {"偏移 A（音频）", "偏移 B（判定）", "歌词"};
  static const char* const ABOUT[3] = {"相对音乐移动谱面。负数：提前；正数：推迟。", "只移动判定范围。负数：提前；正数：推迟。",
                                       "谱面指定了歌词文件（LYRICS：.lrc、.srt、.vtt、.ass）时显示歌词。"};
  const float t = 1.0f - fminf(1.0f, p->fade_sec / (p->open ? PANEL_OPEN_SEC : PANEL_CLOSE_SEC));
  const float eased = 1.0f - t * t * t, a = p->open ? eased : 1.0f - eased;
  if (a <= 0.0f) return;
  s_grown = p->open ? 0.975f + 0.025f * eased : 1.0f - 0.015f * eased;
  text_moving(t > 0 ? 2 : 0);
  const uint32_t ink = with_alpha(GLASS_INK, a), muted = with_alpha(GLASS_MUTED, a);
  // SettingsOverlayView.Build: its Shade, and the Panel's Box
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGBA(7, 12, 24, 158), a));
  box(320, 140, 1280, 800, 36, with_alpha(OTPV_RGBA(13, 20, 36, 240), a));
  words(960, 208, 48, 1100, ink, "游戏设置");
  if (p->failed) words(960, 263, 24, 1100, with_alpha(GLASS_WARN, a), "保存失败，请重试");
  // SettingsOverlayView.RowColor, RowFocus
  uint32_t row_color[ROWS];
  for (int i = 0; i < ROWS; ++i) row_color[i] = with_alpha(mix(OTPV_RGBA(255, 255, 255, 9), OTPV_RGBA(79, 217, 235, 26), p->lit[i]), a);
  for (int i = 0; i < ROW_BACK; ++i) {
    const float y = ROW_Y[i];
    char value[24];
    box(360, y - 54, 1200, 142, 24, row_color[i]);
    words_left(410, y, 36, 560, ink, NAMES[i]);
    words_left(410, y + 54, 24, 1100, muted, ABOUT[i]);
    if (i == ROW_LYRICS) {  // RowView's Toggle
      box(1396, y - 33, 114, 66, 33, with_alpha(s->lyrics ? OTPV_RGB(0x2F, 0xA9, 0xBE) : OTPV_RGB(0x3A, 0x47, 0x63), a));
      panel_dot(at_x(1453 + p->knob), at_y(y), 51 * s_grown, 51 * s_grown, with_alpha(WHITE, a));
      continue;
    }
    const int ms = i ? s->judge_offset_ms : s->audio_offset_ms;
    snprintf(value, sizeof value, ms ? "%+d ms" : "%d ms", ms);
    box(1010, y - 38, 500, 76, 38, with_alpha(GLASS_FAINT, a));
    words(1260, y, 36, 280, ink, value);
    panel_dot(at_x(1055), at_y(y), 56 * s_grown, 56 * s_grown, with_alpha(GLASS_LIT, a));
    panel_dot(at_x(1465), at_y(y), 56 * s_grown, 56 * s_grown, with_alpha(GLASS_LIT, a));
    words(1055, y, 60, 100, ink, "‹");
    words(1465, y, 60, 100, ink, "›");
  }
  box(710, 786, 500, 76, 24, row_color[ROW_BACK]);
  words(960, 824, 36, 460, ink, "返回");
  words(960, 902, 24, 1100, muted, "↑↓ 选择 · ←→ 每次 1 ms · △ 恢复为 0 · 结算页的“判定详情”会给出建议值");
  text_moving(0);
  // PlaceRing: 6 px about the row, breathing over 1.3 s while its glow spreads.
  {
    const uint32_t cyan = OTPV_RGB(0x4F, 0xD8, 0xEB);
    const float pulse = 0.5f + 0.5f * sinf(p->clock * 6.2831853f / 1.3f), b = p->bump_sec / BUMP_SEC;
    const float bump = b < 1.0f ? (float)p->bump * 14.0f * sinf(b * 3.14159265f) * (1.0f - b) : 0.0f;
    const float x = p->ring[0] - 6, y = p->ring[1] - 6 + bump, w = p->ring[2] + 12, h = p->ring[3] + 12;
    const float spread = 6 + 9 * (1 - pulse);
    rim(x - spread, y - spread, w + 2 * spread, h + 2 * spread, 30 + spread, with_alpha(cyan, 0.28f * (1 - pulse) * a));
    rim(x, y, w, h, 30, with_alpha(mix(cyan, WHITE, 0.35f * pulse), a));
  }
}
