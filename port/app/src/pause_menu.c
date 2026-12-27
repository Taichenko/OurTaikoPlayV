#include "pause_menu.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"
#include "hints.h"
#include "lang.h"
#include "text.h"

// PauseMenuView, SettingsOverlayView: design px and colours
#define WIDTH PAUSE_WIDTH
#define HEADER 108.0f
#define FOOTER 90.0f
#define PAD 30.0f
#define GAP 12.0f
#define SECTION 34.0f
#define VIEW (1080.0f - HEADER - FOOTER)
#define ARROW 64.0f
#define VALUE 150.0f
#define INNER 6.0f
#define EDGE 16.0f
#define ROUTE_W 88.0f
#define ROUTE_H 56.0f
#define ROUTE_GAP 4.0f
#define ROUTES_W (3 * ROUTE_W + 2 * ROUTE_GAP + 2 * INNER)
#define BAND_TOP 240.0f
#define BAND_BOTTOM 588.0f
#define BUMP_SEC 0.2f
#define PLACE_X 546.0f
#define PLACE_W 960.0f

#define INK OTPV_RGB(0xF4, 0xF7, 0xFB)
#define MUTED OTPV_RGB(0x9F, 0xB0, 0xCC)
#define SECTION_INK OTPV_RGB(0x84, 0x96, 0xB6)
#define DARK OTPV_RGB(0x0E, 0x16, 0x26)
#define CYAN OTPV_RGB(0x4F, 0xD8, 0xEB)
#define AMBER OTPV_RGB(0xFF, 0xC4, 0x6B)
#define BUTTON OTPV_RGB(0x26, 0x32, 0x4D)
#define GROOVE OTPV_RGB(0x1D, 0x28, 0x40)

enum { SETUP, PLAY, OPTIONS, BACKDROP, SECTIONS };
typedef struct {
  int shown[PAUSE_ROWS];
  float top[PAUSE_ROWS], height[PAUSE_ROWS];
  float section[SECTIONS];  // -1: not there
  float list;               // the list's height
} Layout;

static int has_arrows(PauseRow row) { return row < PAUSE_RESUME || (row >= PAUSE_OPT_AUTO && row <= PAUSE_PICTURE); }
static int enabled(const PauseMenu* m, PauseRow row) { return row != PAUSE_MODE || m->mode_offered; }

static void open_section(Layout* l, int which, float* y) {
  l->section[which] = *y;
  *y += SECTION + GAP;
}

static void place(Layout* l, PauseRow row, float height, float* y) {
  l->shown[row] = 1;
  l->top[row] = *y;
  l->height[row] = height;
  *y += height + GAP;
}

// PauseMenuView.Layout
static Layout layout(const PauseMenu* m) {
  Layout l;
  memset(&l, 0, sizeof l);
  for (int i = 0; i < SECTIONS; ++i) l.section[i] = -1;
  const float action = m->practice ? 84.0f : 102.0f;
  float y = 24;
  if (m->practice) {
    open_section(&l, SETUP, &y);
    place(&l, PAUSE_MEASURE, 96, &y);
    place(&l, PAUSE_SPEED, 96, &y);
    if (m->has_route) place(&l, PAUSE_ROUTE, 96, &y);
    y += 22;
  }
  open_section(&l, PLAY, &y);
  place(&l, PAUSE_RESUME, m->practice ? 96 : 102, &y);
  place(&l, PAUSE_RESTART, action, &y);
  place(&l, PAUSE_MODE, action, &y);
  if (m->practice) {
    y += 22;
    open_section(&l, OPTIONS, &y);
    for (int row = PAUSE_OPT_AUTO; row <= PAUSE_OPT_NEIRO; ++row) place(&l, (PauseRow)row, 96, &y);
  }
  if (m->has_picture) {
    y += 22;
    open_section(&l, BACKDROP, &y);
    place(&l, PAUSE_PICTURE, 96, &y);
  }
  float bottom = fmaxf(y + 22 - GAP, VIEW - PAD - action);
  place(&l, PAUSE_BACK, action, &bottom);
  l.list = bottom - GAP + PAD;
  return l;
}

static float clamp_scroll(const Layout* l, float v) { return fmaxf(0.0f, fminf(v, fmaxf(0.0f, l->list - VIEW))); }

static void focus_on(PauseMenu* m, PauseRow row) {
  m->focus = row;
  m->following = 1;
}

void pause_menu_focus_first(PauseMenu* m) {
  m->ring_placed = m->adjusting = m->held = 0;
  m->scroll = m->scroll_to = 0;
  m->bump_sec = BUMP_SEC;
  focus_on(m, m->practice ? PAUSE_MEASURE : PAUSE_RESUME);
}

void pause_menu_open(PauseMenu* m) {
  m->open = 1;
  m->closing = 0;
  m->time = m->alpha = m->alpha_from = 0;
  m->slide = m->slide_from = 0;
  pause_menu_focus_first(m);
}

void pause_menu_close(PauseMenu* m, float seconds) {
  m->closing = 1;
  m->adjusting = m->held = 0;
  m->close_sec = seconds;
  m->time = 0;
  m->alpha_from = m->alpha;
  m->slide_from = m->slide;
}

int pause_menu_update(PauseMenu* m, float dt_sec) {
  if (!m->open) return 0;
  m->time += dt_sec;
  m->clock += dt_sec;
  m->bump_sec += dt_sec;
  const float slid = fminf(1.0f, m->time / PAUSE_OPEN_SEC);
  if (m->closing) {
    m->alpha = m->alpha_from * (1.0f - fminf(1.0f, m->time / m->close_sec));
    m->slide = m->slide_from * (1.0f - slid);
    if (m->time >= m->close_sec && slid >= 1.0f) {
      m->open = m->closing = 0;
      m->alpha = m->slide = 0;
      return 1;
    }
  } else {
    m->alpha = m->slide = slid;
  }
  // Scroll and PlaceRing: both run after the focus.
  const Layout l = layout(m);
  const float top = l.top[m->focus], height = l.height[m->focus], margin = 24;
  if (m->following) {
    if (top - m->scroll_to < margin) m->scroll_to = top - margin;
    if (top + height - m->scroll_to > VIEW - margin) m->scroll_to = top + height - VIEW + margin;
  }
  m->scroll_to = clamp_scroll(&l, m->scroll_to);
  m->scroll += (m->scroll_to - m->scroll) * (1.0f - expf(-22.0f * dt_sec));
  if (fabsf(m->scroll - m->scroll_to) < 0.5f) m->scroll = m->scroll_to;
  const float k = m->ring_placed ? 1.0f - expf(-30.0f * dt_sec) : 1.0f;
  m->ring_placed = 1;
  m->ring[0] += (top - m->ring[0]) * k;
  m->ring[1] += (height - m->ring[1]) * k;
  return 0;
}

static PauseEvent event(PauseAct act, int row, int step) { return (PauseEvent){act, (PauseRow)row, step}; }

// To the next row that can be chosen; the list stops at either end, where the ring bumps.
static PauseEvent move(PauseMenu* m, int direction) {
  const Layout l = layout(m);
  int next = m->focus + direction;
  while (next >= 0 && next < PAUSE_ROWS && (!l.shown[next] || !enabled(m, (PauseRow)next))) next += direction;
  if (next < 0 || next >= PAUSE_ROWS) {
    m->bump_sec = 0;
    m->bump = direction;
    return event(PAUSE_NOTHING, m->focus, 0);
  }
  focus_on(m, (PauseRow)next);
  return event(PAUSE_MOVED, next, 0);
}

static PauseEvent confirm(PauseMenu* m) {
  if (!has_arrows((PauseRow)m->focus)) return event(enabled(m, (PauseRow)m->focus) ? PAUSE_CHOSEN : PAUSE_NOTHING, m->focus, 0);
  m->adjusting = !m->adjusting;
  return event(m->adjusting ? PAUSE_ADJUST : PAUSE_KEEP, m->focus, 0);
}

PauseEvent pause_menu_input(PauseMenu* m, uint32_t pressed) {
  if (!m->open || m->closing) return event(PAUSE_NOTHING, 0, 0);
  if (pressed & (OTPV_BTN_START | OTPV_BTN_CROSS)) {  // TogglePause
    if (!m->adjusting) return event(PAUSE_CHOSEN, PAUSE_RESUME, 0);
    m->adjusting = 0;
    return event(PAUSE_REVERT, m->focus, 0);
  }
  const int ka = !!(pressed & OTPV_BTN_R) - !!(pressed & OTPV_BTN_L);
  const int side = !!(pressed & OTPV_BTN_RIGHT) - !!(pressed & OTPV_BTN_LEFT);
  const int down = !!(pressed & OTPV_BTN_DOWN) - !!(pressed & OTPV_BTN_UP);
  if (ka) return m->adjusting ? event(PAUSE_STEP, m->focus, ka) : move(m, ka);
  if (down) {
    m->adjusting = 0;
    return move(m, down);
  }
  if (side) return has_arrows((PauseRow)m->focus) ? event(PAUSE_STEP, m->focus, side) : move(m, side);
  if (pressed & OTPV_BTN_CIRCLE) return confirm(m);
  return event(PAUSE_NOTHING, 0, 0);
}

// The row under a finger, -1 for none, and what of the row: its arrow or by how far its route changes.
static int row_at(const PauseMenu* m, int x, int y, int* step) {
  *step = 0;
  if ((float)y < HEADER || (float)y >= 1080 - FOOTER || (float)x < PAD || (float)x >= WIDTH - PAD) return -1;
  const Layout l = layout(m);
  const float at = (float)y - HEADER + m->scroll, right = WIDTH - PAD - EDGE;
  for (int row = 0; row < PAUSE_ROWS; ++row) {
    if (!l.shown[row] || at < l.top[row] || at >= l.top[row] + l.height[row]) continue;
    const float middle = l.top[row] + l.height[row] * 0.5f;
    if (row == PAUSE_ROUTE) {
      for (int i = 0; i < 3; ++i)
        if (panel_hit(x, (int)at, right - ROUTES_W + INNER + (float)i * (ROUTE_W + ROUTE_GAP), middle - ROUTE_H * 0.5f, ROUTE_W, ROUTE_H))
          *step = i - m->route;
    } else if (has_arrows((PauseRow)row)) {
      if (panel_hit(x, (int)at, right - ARROW, middle - ARROW * 0.5f, ARROW, ARROW)) *step = 1;
      else if (panel_hit(x, (int)at, right - 2 * ARROW - 2 * INNER - VALUE, middle - ARROW * 0.5f, ARROW, ARROW)) *step = -1;
    }
    return row;
  }
  return -1;
}

// PauseMenuButton.OnPointerDown, of the arrows that repeat.
PauseEvent pause_menu_press(PauseMenu* m, int x, int y) {
  int step;
  m->held = m->pressed = 0;
  if (!m->open || m->closing) return event(PAUSE_NOTHING, 0, 0);
  const int row = row_at(m, x, y, &step);
  if (row < 0 || !step || row == PAUSE_ROUTE || row == PAUSE_PICTURE) return event(PAUSE_NOTHING, 0, 0);
  m->pressed = 1;
  m->adjusting = 0;
  if (row != m->focus) {
    focus_on(m, (PauseRow)row);
    return event(PAUSE_MOVED, row, 0);
  }
  m->held = step;
  m->held_sec = 0;
  m->repeat_at = 0.35f;
  return event(PAUSE_STEP, row, step);
}

void pause_menu_drag(PauseMenu* m, int dy) {
  m->held = 0;
  if (!m->open || m->closing) return;
  const Layout l = layout(m);
  m->following = 0;
  m->scroll = m->scroll_to = clamp_scroll(&l, m->scroll - (float)dy);
}

void pause_menu_release(PauseMenu* m) { m->held = 0; }

PauseEvent pause_menu_tap(PauseMenu* m, int x, int y) {
  int step;
  if (!m->open || m->closing || m->pressed) return event(PAUSE_NOTHING, 0, 0);
  const int row = row_at(m, x, y, &step);
  if (row < 0 || !enabled(m, (PauseRow)row)) return event(PAUSE_NOTHING, 0, 0);
  if (row != m->focus) {
    m->adjusting = 0;
    focus_on(m, (PauseRow)row);
    return event(PAUSE_MOVED, row, 0);
  }
  if (!step) return row == PAUSE_ROUTE && (float)x >= WIDTH - PAD - EDGE - ROUTES_W ? event(PAUSE_NOTHING, 0, 0) : confirm(m);
  m->adjusting = 0;
  return event(PAUSE_STEP, row, step);
}

PauseEvent pause_menu_repeat(PauseMenu* m, float dt_sec) {
  if (!m->open || m->closing || !m->held) return event(PAUSE_NOTHING, 0, 0);
  m->held_sec += dt_sec;
  if (m->held_sec < m->repeat_at) return event(PAUSE_NOTHING, 0, 0);
  m->repeat_at = m->held_sec + (m->held_sec > 1.5f ? 0.025f : m->held_sec > 0.8f ? 0.05f : 0.09f);
  m->adjusting = 0;
  return event(PAUSE_STEP, m->focus, m->held);
}

// ---------------------------------------------------------------- drawing
static float s_x, s_a;  // where the drawer's left edge is, and how much of it shows

static void left_text(float x, float cy, float size, float max_w, uint32_t color, const char* s) {
  const float w = sel_text_width(size, s);
  if (w > max_w) size *= max_w / w;
  text_draw(DSX(s_x + x), DSY(cy), size * 0.5f, with_alpha(color, s_a), 1, s);
}
static void middle_text(float cx, float cy, float size, float max_w, uint32_t color, int outline, const char* s) {
  sel_text_fit(s_x + cx, cy, size, max_w, with_alpha(color, s_a), outline, s);
}
static void box(float x, float y, float w, float h, float radius, uint32_t color) {
  panel_box(s_x + x, y, w, h, radius, with_alpha(color, s_a));
}

static uint32_t mix(uint32_t a, uint32_t b, float t) {
  uint32_t out = 0;
  for (int k = 0; k < 32; k += 8) {
    const float from = (float)((a >> k) & 255), to = (float)((b >> k) & 255);
    out |= (uint32_t)(from + (to - from) * t + 0.5f) << k;
  }
  return out;
}

// The label beside a value, whose room is made for two characters of Chinese: of more than one word it goes on
// two lines before it is too small to read.
static void label_text(float x, float cy, float max_w, uint32_t color, const char* s) {
  const char* space = strchr(s, ' ');
  if (!space || sel_text_width(34, s) * 0.7f <= max_w) {
    left_text(x, cy, 34, max_w, color, s);
    return;
  }
  char first[32];
  snprintf(first, sizeof first, "%.*s", (int)(space - s), s);
  const float size = 28 * fminf(1, max_w / fmaxf(sel_text_width(28, first), sel_text_width(28, space + 1)));
  left_text(x, cy - size * 0.55f, size, max_w, color, first);
  left_text(x, cy + size * 0.55f, size, max_w, color, space + 1);
}

static void draw_section(float y, const char* name) {
  char title[64];
  snprintf(title, sizeof title, "%s", name);
  for (char* c = title; *c; ++c)
    if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);  // FontStyles.UpperCase
  if (y > HEADER - SECTION && y < 1080 - FOOTER)
    text_draw_spaced(DSX(s_x + PAD + 12) + text_spaced_width(11, 6 * 0.11f, title) * 0.5f, DSY(y + SECTION * 0.5f), 11, 6 * 0.11f,
                     with_alpha(SECTION_INK, s_a), 1, title);
}

static void draw_row(const PauseMenu* m, PauseRow row, float y, float h) {
  static const char* const LABELS[PAUSE_ROWS] = {N_("小节"), NC_("practice", "速度"), N_("分支"), N_("继续"), NC_("pause", "重新开始"), NULL, N_("自动"),
                                                 N_("流速"), N_("隐身"), N_("反转"), N_("随机"), N_("音色"), N_("背景图片"), N_("返回选曲")};
  static const char* const ROUTES[3] = {NC_("branch", "普通"), NC_("branch", "玄人"), NC_("branch", "达人")};
  const char* label = row == PAUSE_MODE     ? (m->practice ? tr("切换到普通演奏") : tr("切换到练习模式"))
                      : row == PAUSE_RESUME && m->practice ? tr("开始练习")
                      : row == PAUSE_BACK && m->back       ? m->back
                                                           : trc(LABELS[row]);
  const float cy = y + h * 0.5f, right = WIDTH - PAD - EDGE, x = PAD + PAD;
  const uint32_t back = row == m->focus ? (m->adjusting ? with_alpha(AMBER, 0.14f) : OTPV_RGBA(79, 217, 235, 26))
                        : row == PAUSE_BACK ? 0 : OTPV_RGBA(255, 255, 255, 9);
  if (back) box(PAD, y, WIDTH - 2 * PAD, h, 24, back);
  uint32_t ink = row == PAUSE_BACK ? MUTED : INK;
  if (!enabled(m, row)) ink = with_alpha(ink, 0.5f);
  if (row == PAUSE_ROUTE) {
    const float left = right - ROUTES_W;
    label_text(x, cy, left - 10 - x, ink, label);
    box(left, cy - ROUTE_H * 0.5f - INNER, ROUTES_W, ROUTE_H + 2 * INNER, 18, GROOVE);
    for (int i = 0; i < 3; ++i) {
      const float at = left + INNER + (float)i * (ROUTE_W + ROUTE_GAP);
      if (i == m->route) box(at, cy - ROUTE_H * 0.5f, ROUTE_W, ROUTE_H, 12, CYAN);
      middle_text(at + ROUTE_W * 0.5f, cy, 24, ROUTE_W - 8, i == m->route ? DARK : MUTED, i != m->route, trc(ROUTES[i]));
    }
  } else if (has_arrows(row)) {
    const float previous = right - 2 * ARROW - 2 * INNER - VALUE;
    label_text(x, cy, previous - 10 - x, ink, label);
    box(right - ARROW, cy - ARROW * 0.5f, ARROW, ARROW, 16, BUTTON);
    box(previous, cy - ARROW * 0.5f, ARROW, ARROW, 16, BUTTON);
    middle_text(right - ARROW * 0.5f, cy, 44, ARROW, INK, 1, "›");
    middle_text(previous + ARROW * 0.5f, cy, 44, ARROW, INK, 1, "‹");
    middle_text(right - ARROW - INNER - VALUE * 0.5f, cy, 32, VALUE, INK, 1, m->value[row]);
  } else if (row == PAUSE_RESUME && m->practice) {
    left_text(x, y + 10 + (h - 50) * 0.5f, 34, WIDTH - PAD - 16 - x, ink, label);
    left_text(x, y + 54 + (h - 64) * 0.5f, 22, WIDTH - PAD - 16 - x, MUTED, m->detail);
  } else {
    left_text(x, cy, 34, WIDTH - PAD - 16 - x, ink, label);
  }
}

// ShowHints: what the buttons do on the focused row. The buttons' pictures leave some words less room than they
// ask for: these stand closer together, and are smaller. Returns the size, and where the last one ends.
static float footer_hints(const PauseMenu* m, Hint hints[3], float* apart, float* end) {
  const Hint are[3] = {
      {m->adjusting ? HINT_LEFT_RIGHT : HINT_UP_DOWN, HINT_STICK, m->adjusting ? tr("改值") : TRC("pause", "移动"), 0},
      {HINT_CIRCLE, HINT_NONE, m->adjusting ? TRC("pause", "确定") : has_arrows((PauseRow)m->focus) ? TRC("pause", "调整") : TRC("pause", "决定"), 0},
      {HINT_START, HINT_NONE, m->adjusting ? tr("还原") : m->practice ? tr("开始") : tr("继续"), 0}};
  float icons = 0, words = 0, size = 22;
  memcpy(hints, are, sizeof are);
  for (int i = 0; i < 3; ++i) {
    icons += hint_icon_width(are[i].icon) + (are[i].also ? 4 + hint_icon_width(are[i].also) : 0) + 8;
    words += sel_text_width(22, are[i].text);
  }
  const float room = WIDTH - 18 - 30 - icons;
  *apart = 22;
  if (words + 2 * *apart > room) {
    *apart = 12;
    size *= fminf(1, (room - 2 * *apart) / words);
  }
  *end = 30 + icons + words * size / 22 + 2 * *apart;
  return size;
}

float pause_menu_hints_end(const PauseMenu* m) {
  Hint hints[3];
  float apart, end;
  footer_hints(m, hints, &apart, &end);
  return end;
}

static void draw_hints(const PauseMenu* m) {
  Hint hints[3];
  float apart, end, x = 30;
  const float cy = 1080 - FOOTER * 0.5f, size = footer_hints(m, hints, &apart, &end);
  for (int i = 0; i < 3; ++i) {
    const HintIcon icons[2] = {hints[i].icon, hints[i].also};
    for (int k = 0; k < 2 && icons[k]; ++k) {
      const float w = hint_icon_width(icons[k]);
      hint_icon(icons[k], s_x + x + w * 0.5f, cy, s_a);
      x += w + 4;
    }
    x += 4;
    left_text(x, cy, size, WIDTH, INK, hints[i].text);
    x += sel_text_width(size, hints[i].text) + apart;
  }
}

void pause_menu_draw(const PauseMenu* m) {
  static const char* const TITLES[SECTIONS] = {N_("练习设定"), N_("演奏"), N_("演奏选项"), N_("背景")};
  if (!m->open || m->alpha <= 0.0f) return;
  s_a = m->alpha;
  // The whole stage is shaded, or all of it but the lane band.
  const uint32_t shade = with_alpha(OTPV_RGBA(7, 12, 24, 204), s_a);
  if (m->practice) {
    gfx_rect(0, 0, OTPV_SCREEN_W, DSY(BAND_TOP), shade);
    gfx_rect(0, DSY(BAND_BOTTOM), OTPV_SCREEN_W, OTPV_SCREEN_H - DSY(BAND_BOTTOM), shade);
    // The port's own: over the lane, where the finger that drags it is not in the way; and that it can be.
    s_x = 0;
    left_text(PLACE_X, BAND_TOP - 42, 48, PLACE_W, INK, m->place);
    left_text(PLACE_X, BAND_BOTTOM + 40, 30, 1920 - PLACE_X - 40, INK, tr("在音符轨道上左右拖动，松手处就是练习的起点"));
  } else {
    gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, shade);
  }
  // SetSlide: CubicOut from out of sight past the left edge; the box runs on past it, as only its right
  // corners are round.
  const float left = 1.0f - m->slide;
  s_x = -(WIDTH + 36) * left * left * left;
  box(-36, 0, WIDTH + 36, 1080, 36, OTPV_RGB(13, 20, 36));
  text_moving(left > 0);
  left_text(36, 42, 40, WIDTH - 72, INK, m->practice ? TRC("pause", "练习模式") : TRC("pause", "暂停"));
  left_text(36, 81, 22, WIDTH - 72, MUTED, m->song);
  const uint32_t line = with_alpha(OTPV_RGBA(255, 255, 255, 18), s_a);
  gfx_rect(DSX(s_x), DSY(HEADER - 2), DSW(WIDTH), DSH(2), line);
  gfx_rect(DSX(s_x), DSY(1080 - FOOTER), DSW(WIDTH), DSH(2), line);

  const Layout l = layout(m);
  const float origin = HEADER - m->scroll;
  gfx_clip(DSY(HEADER), DSY(1080 - FOOTER));
  for (int i = 0; i < SECTIONS; ++i)
    if (l.section[i] >= 0) draw_section(origin + l.section[i], tr(TITLES[i]));
  for (int row = 0; row < PAUSE_ROWS; ++row) {
    const float y = origin + l.top[row];
    if (l.shown[row] && y > HEADER - l.height[row] && y < 1080 - FOOTER) draw_row(m, (PauseRow)row, y, l.height[row]);
  }
  {
    // PlaceRing: 6 px about the row, breathing over 1.3 s while its glow spreads, bumping at the list's ends.
    const float pulse = 0.5f + 0.5f * sinf(fmodf(m->clock, 1.3f) * 6.2831853f / 1.3f), b = m->bump_sec / BUMP_SEC;
    const float bump = b < 1.0f ? (float)m->bump * 14.0f * sinf(b * 3.14159265f) * (1.0f - b) : 0.0f;
    const float x = s_x + PAD - 6, y = origin + m->ring[0] - 6 + bump, w = WIDTH - 2 * PAD + 12, h = m->ring[1] + 12;
    const float spread = 6 + 9 * (1 - pulse);
    const uint32_t color = m->adjusting ? AMBER : CYAN;
    panel_rim(x - spread, y - spread, w + 2 * spread, h + 2 * spread, 30 + spread, with_alpha(color, 0.28f * (1 - pulse) * s_a));
    panel_rim(x, y, w, h, 30, with_alpha(mix(color, WHITE, 0.35f * pulse), s_a));
  }
  gfx_clip_off();
  draw_hints(m);
  text_moving(0);
}
