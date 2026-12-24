#include "about.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"

#ifndef OTPV_VERSION
#define OTPV_VERSION "0.50"
#endif
#define REPOSITORY "https://github.com/OurTaiko/OurTaikoPlay"

#define RIGHT 1884.0f
#define BUTTON_Y 80.0f
#define BUTTON 80.0f
#define BUTTON_GAP 14.0f
#define PILL_TOP 150.0f
#define PILL 50.0f
#define SINK 4.0f
#define INK OTPV_RGB(0x1A, 0x1A, 0x1A)
#define PRESSED OTPV_RGB(0xFF, 0xE9, 0x4D)
#define SHADOW OTPV_RGBA(0, 0, 0, 89)

#define GITHUB_X (RIGHT - BUTTON / 2)
#define FEEDBACK_X (RIGHT - BUTTON * 1.5f - BUTTON_GAP)

static const char* const REQUEST = "喜欢的话，点个 Star 吧！";

// GitHubProject.Abbreviate: rounded down.
void about_abbreviate(int count, char out[16]) {
  if (count < 1000) {
    snprintf(out, 16, "%d", count);
    return;
  }
  const int millions = count >= 1000000, tenths = count / (millions ? 100000 : 100);
  if (tenths % 10) snprintf(out, 16, "%d.%d%c", tenths / 10, tenths % 10, millions ? 'M' : 'k');
  else snprintf(out, 16, "%d%c", tenths / 10, millions ? 'M' : 'k');
}

// EntryAbout.ShowStars: star, count, a line, the request.
typedef struct { char count[16]; float count_x, line_x, request_x, width; } Pill;
static Pill pill(int stars) {
  Pill p = {.count = ""};
  float x = 14 + 30 + 10;
  if (stars >= 0) {
    about_abbreviate(stars, p.count);
    p.count_x = x;
    p.line_x = x + sel_text_width(26, p.count) + 10;
    x = p.line_x + 3 + 10;
  }
  p.request_x = x;
  p.width = x + sel_text_width(22, REQUEST) + 20;
  return p;
}

AboutPart about_at(int x, int y, int stars) {
  if (panel_hit(x, y, GITHUB_X - BUTTON / 2, BUTTON_Y - BUTTON / 2, BUTTON, BUTTON)) return ABOUT_GITHUB;
  if (panel_hit(x, y, FEEDBACK_X - BUTTON / 2, BUTTON_Y - BUTTON / 2, BUTTON, BUTTON)) return ABOUT_FEEDBACK;
  const float width = pill(stars).width;
  return panel_hit(x, y, RIGHT - width, PILL_TOP, width, PILL) ? ABOUT_STARS : ABOUT_NONE;
}

const char* about_url(AboutPart part) { return part == ABOUT_FEEDBACK ? REPOSITORY "/issues" : REPOSITORY; }

// RoundButton.cs
static void button(float x, const char* icon, float size, int held) {
  const float y = BUTTON_Y + (held ? SINK : 0);
  panel_dot(x, BUTTON_Y + 5, BUTTON, BUTTON, SHADOW);
  panel_dot(x, y, BUTTON, BUTTON, INK);
  panel_dot(x, y, BUTTON - 10, BUTTON - 10, held ? PRESSED : WHITE);
  sel_tex(icon, x - size / 2, y - size / 2, size, size, INK);
}

void about_draw(int stars, AboutPart held) {
  static const char* const VERSION = "v" OTPV_VERSION;
  sel_text_c(18 + sel_text_width(22, VERSION) * 0.5f, 18, 22, WHITE, 1, VERSION);
  button(GITHUB_X, "about/github.png", 50, held == ABOUT_GITHUB);
  button(FEEDBACK_X, "about/feedback.png", 44, held == ABOUT_FEEDBACK);

  const Pill p = pill(stars);
  const float left = RIGHT - p.width, top = PILL_TOP + (held == ABOUT_STARS ? SINK : 0), y = top + PILL / 2;
  panel_box(left, PILL_TOP + 4, p.width, PILL, PILL / 2, SHADOW);
  panel_box(left, top, p.width, PILL, PILL / 2, INK);
  panel_box(left + 4, top + 4, p.width - 8, PILL - 8, PILL / 2 - 4, held == ABOUT_STARS ? PRESSED : WHITE);
  sel_tex("about/star.png", left + 14, y - 15, 30, 30, WHITE);
  if (p.count[0]) {
    panel_text_left(left + p.count_x, y, 26, 0, INK, p.count);
    panel_box(left + p.line_x, y - 11, 3, 22, 1.5f, with_alpha(INK, 0.25f));
  }
  panel_text_left(left + p.request_x, y, 22, 0, INK, REQUEST);
}

#define CARD_OPEN_SEC 0.18f  // SettingsOverlayView's
#define CARD_CLOSE_SEC 0.12f

void page_card_open(PageCard* c, AboutPart part) {
  memset(c, 0, sizeof *c);
  c->open = c->visible = 1;
  c->part = part;
  qr_encode(&c->qr, about_url(part));
}

void page_card_close(PageCard* c) {
  c->open = 0;
  c->fade_sec = 0;
}

void page_card_update(PageCard* c, float dt_sec) {
  c->fade_sec += dt_sec;
  if (!c->open && c->fade_sec >= CARD_CLOSE_SEC) c->visible = 0;
}

void page_card_draw(const PageCard* c) {
  const float t = 1.0f - fminf(1.0f, c->fade_sec / (c->open ? CARD_OPEN_SEC : CARD_CLOSE_SEC));
  const float eased = 1.0f - t * t * t, a = c->open ? eased : 1.0f - eased;
  if (a <= 0.0f) return;
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGBA(7, 12, 24, 158), a));
  panel_box(500, 140, 920, 800, 36, with_alpha(OTPV_RGBA(13, 20, 36, 240), a));
  sel_text_fit(960, 214, 48, 840, with_alpha(GLASS_INK, a), 0, c->part == ABOUT_FEEDBACK ? "反馈问题" : "OurTaikoPlay 的 GitHub 主页");
  panel_qr(740, 276, 440, &c->qr, a);
  sel_text_fit(960, 770, 28, 860, with_alpha(GLASS_INK, a), 0, about_url(c->part) + strlen("https://"));
  sel_text_fit(960, 826, 24, 860, with_alpha(GLASS_MUTED, a), 0, "用手机扫描二维码打开");
  sel_text_fit(960, 892, 24, 860, with_alpha(GLASS_MUTED, a), 0, "○ × 或点按屏幕返回");
}
