#include "login.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "don3d.h"
#include "draw.h"
#include "game.h"
#include "hints.h"
#include "lang.h"
#include "pictures.h"
#include "text.h"
#include "ui_font.h"

// LoginPanel's places
#define LEFT_X 346.0f
#define RIGHT_X 950.0f
#define RIGHT_W 624.0f
#define LIST_TOP 328.0f
#define METHOD_H 124.0f
#define RING_X 616.0f
#define RING_Y 650.0f
#define RING_RADIUS 200.0f
#define RING_RISE 124.0f
#define SWIPE_PX 110.0f     // a ring's step
#define FLICK 2.5f          // items a second
#define TWO_PI 6.2831853f
// While a code waits: the height of the glass but for the lines about it, which makes 5 pixels a module (panel_qr).
#define WAIT_TOP 178.0f
#define WAIT_SIZE 26.0f
#define QR_TOP 222.0f
#define QR_SIDE 464.0f
#define CODE_Y 725.0f
#define CODE_SIZE 64.0f
#define THEN_TOP 761.0f
#define THEN_SIZE 24.0f
#define CANCEL_TOP 836.0f
#define CANCEL_H 64.0f

static int ring_count(const LoginPanel* p) { return LOGIN_ACCOUNTS + p->account_count; }

static void read_accounts(LoginPanel* p) { p->account_count = online_accounts(p->accounts, ONLINE_MAX_ACCOUNTS); }

void login_open(LoginPanel* p) {
  OnlineAccount seated;
  memset(p, 0, sizeof *p);
  p->open = 1;
  read_accounts(p);
  p->cursor = p->account_count ? LOGIN_ACCOUNTS : LOGIN_NEW;
  if (online_last_was_guest()) p->cursor = LOGIN_GUEST;
  if (online_current(&seated))
    for (int i = 0; i < p->account_count; ++i)
      if (!strcmp(p->accounts[i].id, seated.id)) p->cursor = LOGIN_ACCOUNTS + i;
  p->turned = (float)p->cursor;
}

void login_close(LoginPanel* p) {
  if (p->open && (p->stage == LOGIN_WAITING || p->stage == LOGIN_ASK_SAVE)) online_login_cancel();
  p->open = 0;
}

// Items ahead of the front, the short way round.
static float ahead(const LoginPanel* p, float item) {
  const float n = (float)ring_count(p);
  float d = fmodf(item - p->turned, n);
  if (d > n * 0.5f) d -= n;
  if (d < -n * 0.5f) d += n;
  return d;
}

static void back_to_choose(LoginPanel* p, const char* message) {
  p->stage = LOGIN_CHOOSE;
  read_accounts(p);
  if (p->cursor >= ring_count(p)) p->cursor = LOGIN_NEW;
  p->turned = fmodf(p->turned, (float)ring_count(p));
  snprintf(p->message, sizeof p->message, "%s", message);
}

LoginAct login_update(LoginPanel* p, float dt_sec) {
  p->shown_sec += dt_sec;
  if (!p->dragging) {
    const float left = ahead(p, (float)p->cursor);
    p->turned += fabsf(left) < 0.002f ? left : left * (1.0f - expf(-14.0f * dt_sec));
  }
  if (p->stage == LOGIN_CHOOSE) return LOGIN_NOTHING;
  online_login_state(&p->login);
  if (p->login.state == ONLINE_LOGIN_FAILED) {
    back_to_choose(p, p->login.message);
    return LOGIN_NOTHING;
  }
  if (p->stage == LOGIN_WAITING) {
    if (p->login.state == ONLINE_LOGIN_CODE && !p->qr.size) qr_encode(&p->qr, p->login.page);
    if (p->login.state == ONLINE_LOGIN_AUTHORIZED) {
      p->stage = LOGIN_ASK_SAVE;
      p->save = 1;
    }
  } else if (p->stage == LOGIN_WORKING && p->login.state == ONLINE_LOGIN_DONE) {
    return LOGIN_JOINED;
  }
  return LOGIN_NOTHING;
}

static LoginAct cancel(LoginPanel* p) {
  online_login_cancel();
  back_to_choose(p, "");
  return LOGIN_KA;
}

static LoginAct move(LoginPanel* p, int delta) {
  // Upstream any ka gives the wait up. Here the console is in one hand and the phone in the other, and a shoulder
  // button or a stick that drifts must not take the code away: × and its button alone do.
  if (p->stage == LOGIN_WORKING || p->stage == LOGIN_WAITING) return LOGIN_NOTHING;
  if (p->stage == LOGIN_ASK_SAVE) p->save = !p->save;
  else p->cursor = (p->cursor + delta + ring_count(p)) % ring_count(p);
  return LOGIN_KA;
}

static LoginAct confirm(LoginPanel* p) {
  if (p->stage == LOGIN_WORKING || p->stage == LOGIN_WAITING) return LOGIN_NOTHING;
  if (p->stage == LOGIN_ASK_SAVE) {
    online_sign_in(p->save);
    p->stage = LOGIN_WORKING;
    return LOGIN_DON;
  }
  p->message[0] = 0;
  if (p->cursor == LOGIN_GUEST) {
    online_use_guest();
    return LOGIN_GUEST_JOINED;
  }
  if (p->cursor == LOGIN_NEW) {  // at once: upstream goes to its list of ways first, and here there is one
    memset(&p->login, 0, sizeof p->login);
    p->qr.size = 0;
    online_authorize();
    p->stage = LOGIN_WAITING;
  } else {
    online_use_account(p->accounts[p->cursor - LOGIN_ACCOUNTS].id);
    p->stage = LOGIN_WORKING;
  }
  return LOGIN_DON;
}

LoginAct login_input(LoginPanel* p, uint32_t pressed) {
  if (pressed & OTPV_BTN_CROSS) {
    // LoginPanelFlow.Back: a sign-in under way and the question after one are not left this way.
    if (p->stage == LOGIN_WAITING) return cancel(p);
    if (p->stage != LOGIN_CHOOSE) return LOGIN_NOTHING;
    login_close(p);
    return LOGIN_CLOSED;
  }
  if (pressed & (OTPV_BTN_CIRCLE | OTPV_BTN_START)) return confirm(p);
  if (pressed & (OTPV_BTN_LEFT | OTPV_BTN_UP | OTPV_BTN_L)) return move(p, -1);
  if (pressed & (OTPV_BTN_RIGHT | OTPV_BTN_DOWN | OTPV_BTN_R)) return move(p, 1);
  return LOGIN_NOTHING;
}

// ---------------------------------------------------------------- the ring

typedef struct { float x, y, scale, around; } Pedestal;

static Pedestal pedestal(const LoginPanel* p, int item) {
  const float turn = ahead(p, (float)item) * TWO_PI / (float)ring_count(p);
  Pedestal at;
  at.around = (cosf(turn) + 1) * 0.5f;
  at.x = RING_X + RING_RADIUS * sinf(turn);
  at.y = RING_Y - RING_RISE * (1 - at.around);
  at.scale = 0.44f + (0.72f - 0.44f) * at.around;
  return at;
}

// The items from the far side to the near one.
static void by_depth(const LoginPanel* p, int order[LOGIN_ACCOUNTS + ONLINE_MAX_ACCOUNTS]) {
  for (int i = 0; i < ring_count(p); ++i) {
    int k = i;
    for (; k > 0 && pedestal(p, order[k - 1]).around > pedestal(p, i).around; --k) order[k] = order[k - 1];
    order[k] = i;
  }
}

LoginAct login_tap(LoginPanel* p, int x, int y) {
  if (p->stage == LOGIN_CHOOSE && panel_hit(x, y, 1514, 192, 60, 60)) return login_input(p, OTPV_BTN_CROSS);
  if (p->stage == LOGIN_WAITING && panel_hit(x, y, RIGHT_X, CANCEL_TOP, RIGHT_W, CANCEL_H)) return cancel(p);
  if (p->stage == LOGIN_ASK_SAVE)
    for (int i = 0; i < 2; ++i)
      if (panel_hit(x, y, RIGHT_X + 324 * (float)i, 600, 300, 92)) {
        if (p->save == !i) return confirm(p);
        p->save = !i;
        return LOGIN_KA;
      }
  if (p->stage != LOGIN_CHOOSE) return LOGIN_NOTHING;
  if (panel_hit(x, y, 354, 696, 56, 56) || panel_hit(x, y, 822, 696, 56, 56)) return move(p, x < 616 ? -1 : 1);
  if (panel_hit(x, y, RIGHT_X, LIST_TOP, RIGHT_W, METHOD_H)) {
    p->cursor = LOGIN_NEW;
    return confirm(p);
  }
  int target = -1, order[LOGIN_ACCOUNTS + ONLINE_MAX_ACCOUNTS];
  by_depth(p, order);
  for (int k = ring_count(p) - 1; k >= 0 && target < 0; --k) {
    const Pedestal at = pedestal(p, order[k]);
    const float lx = ((float)x - at.x) / at.scale, up = (at.y - (float)y) / at.scale;
    if (fabsf(lx) <= 100 && up >= -30 && up <= 300) target = order[k];
  }
  if (target < 0) return LOGIN_NOTHING;
  if (target == p->cursor) return confirm(p);  // the front one; another comes to the front
  p->cursor = target;
  return LOGIN_KA;
}

// LoginPanel.DragRing: the cursor follows the pedestal nearest the front as they pass.
LoginAct login_drag(LoginPanel* p, float dx, float dt_sec) {
  if (p->stage != LOGIN_CHOOSE) {
    p->dragging = 0;
    return LOGIN_NOTHING;
  }
  if (!p->dragging) {
    p->dragging = 1;
    p->drag_speed = 0;
  }
  const float n = (float)ring_count(p), turned = -dx / SWIPE_PX;
  p->turned = fmodf(fmodf(p->turned + turned, n) + n, n);
  p->drag_speed += (turned / fmaxf(dt_sec, 0.001f) - p->drag_speed) * 0.5f;
  const int nearest = (int)lroundf(p->turned) % ring_count(p);
  if (nearest == p->cursor) return LOGIN_NOTHING;
  p->cursor = nearest;
  return LOGIN_KA;
}

// LoginPanel.ReleaseRing: flicked on while it was already leaving the cursor's pedestal, it goes to the next.
LoginAct login_drag_end(LoginPanel* p) {
  if (!p->dragging) return LOGIN_NOTHING;
  p->dragging = 0;
  if (p->stage != LOGIN_CHOOSE) return LOGIN_NOTHING;
  const float past = -ahead(p, (float)p->cursor);
  if (fabsf(p->drag_speed) < FLICK || past * p->drag_speed <= 0) return LOGIN_NOTHING;
  p->cursor = (p->cursor + (p->drag_speed > 0 ? 1 : -1) + ring_count(p)) % ring_count(p);
  return LOGIN_KA;
}

int login_leaves_ring(const LoginPanel* p, float* x, float* y, float* scale) {
  if (p->cursor == LOGIN_NEW) return 0;
  const Pedestal at = pedestal(p, p->cursor);
  *x = at.x;
  *y = at.y;
  *scale = at.scale;
  return 1;
}

// ---------------------------------------------------------------- drawing

// LoginPanel's labels are placed by their top edge.
static void label(float x, float top, float size, float max_w, uint32_t color, const char* s) {
  panel_text_left(x, top + size * 0.8f, size, max_w, color, s);
}
static void centred(float top, float size, uint32_t color, const char* s) {
  sel_text_fit(RIGHT_X + RIGHT_W * 0.5f, top + size * 0.8f, size, RIGHT_W, color, 0, s);
}

// LoginPanel.Paragraph: as many lines as it takes.
static void paragraph(float top, float size, uint32_t color, const char* s) {
  if (sel_text_width(size, s) <= RIGHT_W) centred(top, size, color, s);
  else panel_text_wrap(RIGHT_X + RIGHT_W * 0.5f, top, size, RIGHT_W, color, 0, s);
}

static void choice(float x, float y, float w, float h, int selected, float a) {
  panel_box(x, y, w, h, 18, with_alpha(selected ? GLASS_LIT : GLASS_FAINT, a));
  if (selected) panel_rim(x, y, w, h, 18, with_alpha(GLASS_ACCENT, a));
}

static const char* name_of(const OnlineAccount* who) { return who->nickname[0] ? who->nickname : who->username; }

// The first letter of a name on a disc: an account without a picture, or whose picture is on its way.
static void emblem(float cx, float cy, float size, const char* name, float a) {
  char first[8] = "?";
  int n = 1;
  while (name[0] && (name[n] & 0xC0) == 0x80 && n < 4) ++n;
  memcpy(first, name, name[0] ? (size_t)n : 0);
  if (first[0] >= 'a' && first[0] <= 'z') first[0] = (char)(first[0] - 32);
  panel_dot(cx, cy, size, size, with_alpha(GLASS_ACCENT, a));
  sel_text_c(cx, cy, size * 0.52f, white_a(a), 0, first);
}

// don3d.h's: the guest's, and then the accounts'.
static int still_of(int item) { return item == LOGIN_GUEST ? 0 : 1 + item - LOGIN_ACCOUNTS; }

// LoginPanel.MakeStill: the nearest to the player first.
void login_stills(LoginPanel* p, int dons) {
  p->discs = !dons;
  if (!dons) return;
  int order[LOGIN_ACCOUNTS + ONLINE_MAX_ACCOUNTS];
  by_depth(p, order);
  for (int k = ring_count(p) - 1; k >= 0; --k)
    if (order[k] != LOGIN_NEW) don3d_still_of(still_of(order[k]), order[k] == LOGIN_GUEST ? "" : p->accounts[order[k] - LOGIN_ACCOUNTS].id, online_last_don);
}

static void draw_ring(const LoginPanel* p, float a) {
  int order[LOGIN_ACCOUNTS + ONLINE_MAX_ACCOUNTS];
  panel_ring(616, 588, 530, 174, with_alpha(GLASS_LINE, a));
  by_depth(p, order);
  for (int k = 0; k < ring_count(p); ++k) {
    const int item = order[k];
    const Pedestal at = pedestal(p, item);
    const float s = at.scale, alpha = a * (0.4f + 0.6f * at.around), cy = at.y - 120 * s;
    const int faces = item == p->cursor;
    panel_dot(at.x, at.y, 190 * s, 54 * s, with_alpha(faces ? GLASS_LIT : GLASS_FAINT, alpha));
    if (faces) panel_ring(at.x, at.y, 198 * s, 60 * s, with_alpha(GLASS_ACCENT, alpha));
    if (item == LOGIN_NEW) {
      panel_dot(at.x, cy, 150 * s, 150 * s, with_alpha(GLASS_FAINT, alpha));
      panel_ring(at.x, cy, 150 * s, 150 * s, with_alpha(GLASS_ACCENT, alpha));
      panel_stroke(at.x - 32 * s, cy, 64 * s, 8 * s, 0, with_alpha(GLASS_INK, alpha));
      panel_stroke(at.x, cy - 32 * s, 64 * s, 8 * s, 90, with_alpha(GLASS_INK, alpha));
    } else if (p->discs && item == LOGIN_GUEST) {
      panel_dot(at.x, cy, 160 * s, 160 * s, with_alpha(GLASS_LIT, alpha));
    } else if (p->discs) {
      text_moving(2);
      emblem(at.x, cy, 160 * s, name_of(&p->accounts[item - LOGIN_ACCOUNTS]), alpha);
      text_moving(0);
    } else {
      don3d_still(still_of(item), at.x, at.y, s, alpha);
    }
  }
  const int shown = p->cursor;
  char note[80] = "";
  const char* name = shown == LOGIN_GUEST ? tr("游客游玩") : tr("登录其他账号");
  if (shown >= LOGIN_ACCOUNTS) {
    const OnlineAccount* const account = &p->accounts[shown - LOGIN_ACCOUNTS];
    name = name_of(account);
    if (account->once) snprintf(note, sizeof note, "%s", tr("仅本次"));
    else snprintf(note, sizeof note, "@%s", account->username);
  }
  sel_text_fit(RING_X, 694 + 36 * 0.8f, 36, 370, with_alpha(GLASS_INK, a), 0, name);
  sel_text_fit(RING_X, 752 + 22 * 0.8f, 22, 500, with_alpha(GLASS_MUTED, a), 0, note);
  for (int side = -1; side <= 1 && p->stage == LOGIN_CHOOSE; side += 2) {
    const float cx = side < 0 ? 382 : 850, tip = cx + 7 * (float)side;
    panel_box(cx - 28, 696, 56, 56, 18, with_alpha(GLASS_FAINT, a));
    panel_stroke(tip, 724, 20, 3, side < 0 ? 45 : 135, with_alpha(GLASS_MUTED, a));
    panel_stroke(tip, 724, 20, 3, side < 0 ? -45 : -135, with_alpha(GLASS_MUTED, a));
  }
}

// LoginPanel.DrawWaiting, in the height that the glass has: as large a code as goes, for a phone to read off this screen.
static void draw_waiting(const LoginPanel* p, float a) {
  const uint32_t ink = with_alpha(GLASS_INK, a), muted = with_alpha(GLASS_MUTED, a);
  const char* const then = tr("扫码后请确认页面显示相同的验证码，然后确认授权。");
  label(RIGHT_X, WAIT_TOP, WAIT_SIZE, RIGHT_W, muted, tr("扫码登录"));
  if (p->login.state == ONLINE_LOGIN_CODE) {
    char code[20];
    snprintf(code, sizeof code, "%.4s %s", p->login.user_code, strlen(p->login.user_code) > 4 ? p->login.user_code + 4 : "");
    panel_qr(RIGHT_X + (RIGHT_W - QR_SIDE) * 0.5f, QR_TOP, QR_SIDE, &p->qr, a);
    text_draw_spaced(DSX(RIGHT_X + RIGHT_W * 0.5f), DSY(CODE_Y), CODE_SIZE * 0.5f, 4, ink, 0, code);
    paragraph(THEN_TOP, THEN_SIZE, muted, then);
  } else {
    paragraph(478, 30, ink, tr("正在向账号中心发起请求…"));
    text_ahead(CODE_SIZE * 0.5f, 0, "ABCDEFGHJKLMNPQRSTUVWXYZ 23456789");
    text_ahead(THEN_SIZE * 0.5f, 0, then);
  }
  choice(RIGHT_X, CANCEL_TOP, RIGHT_W, CANCEL_H, 0, a);
  hint_text(HINT_CROSS, RIGHT_X + RIGHT_W * 0.5f, CANCEL_TOP + CANCEL_H * 0.5f, 28, ink, 0, tr("取消"));
}

void login_draw(const LoginPanel* p) {
  const float a = fminf(1.0f, p->shown_sec / PANEL_FADE_SEC);
  const uint32_t ink = with_alpha(GLASS_INK, a), muted = with_alpha(GLASS_MUTED, a);
  panel_glass(290, 150, 1340, 780, a);
  label(LEFT_X, 198, 48, 1100, ink, tr("1P：选择游玩账号"));
  label(LEFT_X, 282, 26, 540, muted, tr("本机账号"));
  gfx_rect(DSX(917), DSY(290), DSW(2), DSH(530), with_alpha(GLASS_LINE, a));
  if (p->stage == LOGIN_CHOOSE) panel_box(1514, 192, 60, 60, 18, with_alpha(GLASS_FAINT, a));
  for (int i = -1; i <= 1 && p->stage == LOGIN_CHOOSE; i += 2) {
    const float d = 14 * 0.70710678f;
    panel_stroke(1544 - d, 222 - d * (float)i, 28, 3, 45 * (float)i, muted);
  }
  draw_ring(p, a);

  if (p->stage == LOGIN_WORKING) {
    centred(478, 36, ink, tr("正在登录…"));
    if (p->login.message[0]) paragraph(LIST_TOP + 230, 24, muted, p->login.message);  // LoginPanel.Activity
    return;
  }
  if (p->stage == LOGIN_ASK_SAVE) {
    const char* name = name_of(&p->login.who);
    GfxTexture* face = pictures_get(p->login.picture, 128, 1);  // LoginPanel.Avatar
    label(RIGHT_X, 282, 26, RIGHT_W, muted, tr("登录其他账号"));
    if (face) gfx_texture_draw(face, DSX(RIGHT_X + RIGHT_W * 0.5f - 48), DSY(LIST_TOP + 10), DSW(96), DSH(96), white_a(a));
    else emblem(RIGHT_X + RIGHT_W * 0.5f, LIST_TOP + 58, 96, name, a);
    sel_text_fit(RIGHT_X + RIGHT_W * 0.5f, 446 + 40 * 0.8f, 40, RIGHT_W - 40, ink, 0, name);
    centred(528, 32, ink, tr("要把这个账号保存在本机吗？"));
    for (int i = 0; i < 2; ++i) {
      choice(RIGHT_X + 324 * (float)i, 600, 300, 92, p->save == !i, a);
      sel_text_fit(RIGHT_X + 324 * (float)i + 150, 618 + 34 * 0.8f, 34, 270, ink, 0, i ? tr("仅本次使用") : tr("保存"));
    }
    paragraph(716, 24, muted, tr("保存后下次可直接选择，无需重新登录。"));
  } else if (p->stage == LOGIN_WAITING) {
    draw_waiting(p, a);
    return;
  } else {
    label(RIGHT_X, 282, 26, RIGHT_W, muted, tr("登录其他账号"));
    choice(RIGHT_X, LIST_TOP, RIGHT_W, METHOD_H, p->cursor == LOGIN_NEW, a);
    label(RIGHT_X + 30, LIST_TOP + 16, 36, RIGHT_W - 60, ink, tr("扫码登录"));
    label(RIGHT_X + 30, LIST_TOP + 72, 24, RIGHT_W - 60, muted, tr("用手机扫描二维码授权"));
    text_ahead(WAIT_SIZE * 0.5f, 0, tr("扫码登录"));  // as it is once it has been chosen
    if (p->message[0]) paragraph(LIST_TOP + 160, 26, with_alpha(GLASS_WARN, a), p->message);
  }
  const Hint KEYS[] = {{HINT_DPAD, HINT_NONE, TRC("login", "切换"), 0}, {HINT_CIRCLE, HINT_NONE, tr("确认"), 0}, {HINT_CROSS, HINT_NONE, tr("关闭"), 0}};
  hints_line(KEYS, p->stage == LOGIN_ASK_SAVE ? 2 : 3, 960, 876, ink, 1);
}
