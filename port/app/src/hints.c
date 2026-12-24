#include "hints.h"

#include <math.h>

#include "draw.h"
#include "skin.h"

// ---------------------------------------------------------------- what they say

static int add(Hint* out, int n, HintIcon icon, HintIcon also, const char* text) {
  out[n] = (Hint){icon, also, text};
  return n + 1;
}

int hints_entry(const OtpvGame* g, Hint out[HINTS_MAX]) {
  int n = 0;
  if (g->login.open || g->overlay.visible || g->page_card.visible) return 0;  // they have their own
  if (!g->entry_joined || g->entry_shown_at < 0) return 0;  // the credit row has ○ in it
  n = add(out, n, HINT_DPAD, HINT_STICK, "选择");
  n = add(out, n, HINT_CIRCLE, HINT_NONE, "确定");
  return add(out, n, HINT_CROSS, HINT_NONE, "返回");
}

static int add_auto(const OtpvGame* g, Hint* out, int n) {
  return add(out, n, HINT_SELECT, HINT_NONE, g->auto_play ? "自动：开" : "自动：关");
}

// Every word for ○ is as wide as the others: the plate stays as it is while the wheel turns.
int hints_wheel(const OtpvGame* g, Hint out[HINTS_MAX]) {
  static const char* const DOES[] = {[WHEEL_SONG] = "确定", [WHEEL_FOLDER] = "打开", [WHEEL_BACK] = "返回",
                                     [WHEEL_RANDOM] = "随机", [WHEEL_SEARCH] = "搜索"};
  int n = 0;
  if (g->search.open || g->select_drawing) return 0;
  n = add(out, n, HINT_DPAD, HINT_STICK, "选曲");
  n = add(out, n, HINT_L, HINT_R, "跳选");
  n = add(out, n, HINT_CIRCLE, HINT_NONE, DOES[wheel_focus(&g->wheel)->kind]);
  n = add(out, n, HINT_CROSS, HINT_NONE, g->searching && !g->wheel.open_count ? "退出搜索" : "返回");
  return add_auto(g, out, n);
}

static int has_course(const OtpvGame* g, int id) {
  const OtpvSongEntry* s = &g->songs[g->sel_song];
  for (int i = 0; i < s->num_courses; ++i)
    if (s->courses[i].course_id == id) return 1;
  return 0;
}

int hints_courses(const OtpvGame* g, Hint out[HINTS_MAX]) {
  int n = 0;
  if (g->select_phase != 2) return 0;  // decided: nothing is taken any more
  if (g->option_open && !g->option_closing) {
    n = add(out, n, HINT_UP_DOWN, HINT_NONE, "选项");
    if (g->option_row != 5) n = add(out, n, HINT_LEFT_RIGHT, HINT_NONE, "更改");  // greyed (change_option_value)
    n = add(out, n, HINT_CIRCLE, HINT_NONE, g->option_row < 6 ? "下一项" : "完成");
    return add(out, n, HINT_CROSS, HINT_NONE, "关闭");
  }
  n = add(out, n, HINT_LEFT_RIGHT, HINT_STICK, "选择");
  n = add(out, n, HINT_CIRCLE, HINT_NONE, g->diff_focus == -2 ? "返回" : g->diff_focus == -1 ? "选项" : "开始");
  n = add(out, n, HINT_CROSS, HINT_NONE, "返回");
  if (g->diff_focus >= 3 && has_course(g, 3) && has_course(g, 4))  // course_right: the tenth press turns the column
    n = add(out, n, HINT_RIGHT, HINT_NONE, g->diff_ura ? "连按切换表谱面" : "连按切换里谱面");
  return add_auto(g, out, n);
}

// ---------------------------------------------------------------- how they look

#define SHEET "hints/buttons.png"
#define LETTERS 28.0f
#define BAR_TOP 507.0f    // px: under the nameplates, and where the frame rate's panel begins
#define BAR_Y 1050.0f
#define NEAR_TEXT 8.0f    // from a button to its word
#define APART 40.0f       // from one hint to the next

float hint_icon_width(HintIcon icon) { return 2.0f * otpv_hint_cells[icon][2]; }

// Its texels lie on the screen's pixels.
void hint_icon(HintIcon icon, float cx, float cy, float alpha) {
  const unsigned char* c = otpv_hint_cells[icon];
  const GfxTexture* t = skin_get(SHEET);
  if (!t || !c[2] || alpha <= 0) return;
  gfx_texture_draw_uv(t, c[0], c[1], c[2], c[3], floorf(DSX(cx) - c[2] * 0.5f + 0.5f), floorf(DSY(cy) - c[3] * 0.5f + 0.5f),
                      c[2], c[3], white_a(alpha));
}

static float hint_width(const Hint* h) {
  return hint_icon_width(h->icon) + (h->also ? 4 + hint_icon_width(h->also) : 0) + NEAR_TEXT + sel_text_width(LETTERS, h->text);
}

static float line_width(const Hint* hints, int n) {
  float w = APART * (float)(n - 1);
  for (int i = 0; i < n; ++i) w += hint_width(&hints[i]);
  return w;
}

void hints_line(const Hint* hints, int n, float cx, float cy, uint32_t ink, float alpha) {
  float x = cx - line_width(hints, n) * 0.5f;
  for (int i = 0; i < n; ++i) {
    const Hint* h = &hints[i];
    const HintIcon icons[2] = {h->icon, h->also};
    for (int k = 0; k < 2 && icons[k]; ++k) {
      const float w = hint_icon_width(icons[k]);
      if (k) x += 4;
      hint_icon(icons[k], x + w * 0.5f, cy, alpha);
      x += w;
    }
    x += NEAR_TEXT;
    const float w = sel_text_width(LETTERS, h->text);
    sel_text_c(x + w * 0.5f, cy, LETTERS, with_alpha(ink, alpha), 0, h->text);
    x += w + APART;
  }
}

// Opaque and from edge to edge: the wheel's and the list's last board runs out of the screen here.
void hints_bar(const Hint* hints, int n, float bar, float alpha) {
  const uint32_t ink = OTPV_RGB(44, 37, 31);
  gfx_rect(0, BAR_TOP, OTPV_SCREEN_W, OTPV_SCREEN_H - BAR_TOP, with_alpha(ink, bar));
  gfx_rect(0, BAR_TOP + 2, OTPV_SCREEN_W, OTPV_SCREEN_H - BAR_TOP - 2, with_alpha(OTPV_RGB(255, 250, 232), bar));
  if (n > 0 && alpha > 0.002f) hints_line(hints, n, 960, BAR_Y, ink, alpha);
}

int hints_bar_covers(int y) { return DSY(y) >= BAR_TOP; }

void hint_text(HintIcon icon, float cx, float cy, float size, uint32_t color, int outline, const char* s) {
  const float w = hint_icon_width(icon), text = sel_text_width(size, s), left = cx - (w + NEAR_TEXT + text) * 0.5f;
  hint_icon(icon, left + w * 0.5f, cy, (float)(color >> 24) / 255.0f);
  sel_text_c(left + w + NEAR_TEXT + text * 0.5f, cy, size, color, outline, s);
}
