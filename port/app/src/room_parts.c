#include "room_parts.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "lang.h"
#include "skin.h"
#include "text.h"

// ---------------------------------------------------------------- pictures

static const char* const PICTURES[] = {
    "multi/panel.png", "multi/plate.png", "multi/focus.png", "multi/inset.png", "multi/disc.png", "multi/bubble.png",
    "multi/check.png", "multi/wait.png", "multi/offline.png", "multi/crown_host.png", "multi/open.png", "multi/lock.png", "multi/mark.png",
    "multi/stamps/0.png", "multi/stamps/1.png", "multi/stamps/2.png", "multi/stamps/3.png", "multi/stamps/4.png", "multi/stamps/5.png",
    "multi/stamps/6.png", "multi/stamps/7.png", "multi/stamps/8.png", "multi/stamps/9.png", "multi/stamps/10.png", "multi/stamps/11.png",
    "multi/stamps/12.png", "multi/stamps/13.png", "multi/stamps/14.png", "multi/stamps/15.png",
    "game/lane/lane_difficulty.png"};
#define PICTURE_COUNT ((int)(sizeof PICTURES / sizeof *PICTURES))

const char* room_parts_picture(int i) { return i >= 0 && i < PICTURE_COUNT ? PICTURES[i] : NULL; }

int room_parts_ready(void) {
  int ready = 1;
  for (int i = 0; i < PICTURE_COUNT; ++i) ready &= skin_want(PICTURES[i]);
  return ready;
}

void room_parts_free(void) {
  skin_evict("multi/");
  skin_evict(PICTURES[PICTURE_COUNT - 1]);  // the courses' plates
}

// ---------------------------------------------------------------- the room's number

int code_pad_full(const CodePad* p) { return strlen(p->digits) == ROOM_CODE_DIGITS; }

void code_pad_type(CodePad* p, int digit) {
  const size_t n = strlen(p->digits);
  if (n >= ROOM_CODE_DIGITS || digit < 0 || digit > 9) return;
  p->digits[n] = (char)('0' + digit);
  p->digits[n + 1] = 0;
}

void code_pad_delete(CodePad* p) {
  const size_t n = strlen(p->digits);
  if (n) p->digits[n - 1] = 0;
}

void code_pad_place(Plates* ui, int enabled) {
  for (int i = 0; i < 12; ++i) {
    char key[16], digit[2] = {(char)('0' + (i == 10 ? 0 : i + 1)), 0};
    snprintf(key, sizeof key, "key:%s", i == 9 ? "delete" : i == 11 ? "ok" : digit);
    const int at = plates_text_button(ui, key, 170, 96, 960 + (float)(i % 3 - 1) * 186, 452 + (float)(i / 3) * 110,
                                      i == 9 ? PLATE_SLATE : i == 11 ? PLATE_ORANGE : PLATE_PAPER,
                                      i == 9 ? "<" : i == 11 ? TRC("room", "确定") : digit, i == 9 ? 48 : i == 11 ? 40 : 52, enabled);
    if (at >= 0) ui->plates[at].part = 1;
  }
}

CodeAct code_pad_press(CodePad* p, const char* key) {
  if (!strcmp(key, "key:ok")) return CODE_ENTERED;
  if (!strcmp(key, "key:delete")) code_pad_delete(p);
  else if (!strncmp(key, "key:", 4) && key[4] >= '0' && key[4] <= '9' && !key[5]) code_pad_type(p, key[4] - '0');
  else return CODE_NOT_ITS_KEY;
  return CODE_CHANGED;
}

void code_pad_draw(const CodePad* p, const Plates* ui, const char* heading) {
  plate_panel(960, 500, 760, 720, WHITE);  // upstream's is 60 higher at its foot, for the plate that pastes
  plate_label(heading, 44, 960, 196, 700, 0, 0);
  for (int i = 0; i < ROOM_CODE_DIGITS; ++i) {
    const float x = 960 + (float)(i - 2) * 120;
    const char digit[2] = {i < (int)strlen(p->digits) ? p->digits[i] : 0, 0};
    plate_plate(x, 306, 108, 128, PLATE_PAPER);
    plate_label(digit, 72, x, 300, 0, 1, 0);
  }
  for (int i = 0; i < ui->count; ++i)
    if (!strncmp(ui->plates[i].key, "key:", 4)) plates_draw_one(ui, i);
}

// ---------------------------------------------------------------- who is in the room

#define CARD_H 264.0f

float room_card_width(int slots) {
  if (slots < 1) slots = 1;
  return fminf(336, (1800 - (float)(slots - 1) * 16) / (float)slots);
}

float room_card_x(int slots, int i) {
  if (slots < 1) slots = 1;
  return 960 + ((float)i - (float)(slots - 1) / 2) * (room_card_width(slots) + 16);
}

static void kick_key(const RoomMember* m, char* out) { snprintf(out, PLATE_KEY_BYTES, "kick:%s", m->id); }

void room_card_place_kick(Plates* ui, const RoomMember* m, float x, float y, float width) {
  char key[PLATE_KEY_BYTES];
  kick_key(m, key);
  plates_button(ui, key, 76, 76, x + width / 2 - 44, y - CARD_H / 2 + 44, PLATE_ROSE, 1);
}

void room_number(long long value, char* out, size_t size) {
  char digits[24];
  int n = snprintf(digits, sizeof digits, "%lld", value < 0 ? 0 : value), at = 0;
  for (int i = 0; i < n && at + 2 < (int)size; ++i) {
    if (i && (n - i) % 3 == 0) out[at++] = ',';
    out[at++] = digits[i];
  }
  out[at] = 0;
}

// MemberStatus: the line at the foot of the card.
static void draw_status(const RoomMember* m, RoomPhase phase, float x, float y, float width) {
  char score[32];
  if (!m->connected) {
    plate_icon("multi/offline.png", x - 70, y, 44, 44);
    plate_label(TRC("room", "掉线"), 26, x + 24, y - 2, width - 130, 1, 0);
    return;
  }
  if (phase >= ROOM_LOADING && phase <= ROOM_PLAYING && !m->in_round) {
    plate_label(tr("本局不参加"), 26, x, y - 2, width - 40, 1, 0);
    return;
  }
  switch (phase) {
    case ROOM_LOBBY:
    case ROOM_RESULTS:
      if (!m->away) return;
      plate_icon("multi/wait.png", x - width / 2 + 44, y, 44, 44);
      plate_label(TRC("room", "结算中"), 26, x + 24, y - 2, width - 100, 1, 0);
      return;
    case ROOM_PICKING:
      plate_icon(m->picked ? "multi/check.png" : "multi/wait.png", x, y, 46, 46);
      return;
    case ROOM_DRAWN:
    case ROOM_COURSES:
      plate_course(m->course, m->level, 58, m->ready ? x - 22 : x, y - 2);
      if (m->ready) plate_icon("multi/check.png", x + 84, y, 46, 46);
      return;
    case ROOM_LOADING:
      plate_icon(m->loaded ? "multi/check.png" : "multi/wait.png", x, y, 46, 46);
      return;
    case ROOM_PLAYING:
      room_number(m->score, score, sizeof score);
      plate_label(score, 32, m->finished ? x - 26 : x, y - 2, width - 110, 1, 0);
      if (m->finished) plate_icon("multi/check.png", x + width / 2 - 44, y, 42, 42);
      return;
  }
}

static void stamp_picture(int stamp, float x, float y, float size) {
  char path[32];
  snprintf(path, sizeof path, "multi/stamps/%d.png", stamp);
  plate_icon(path, x, y, size, size);
}

void room_card_draw(const Plates* ui, const RoomMember* m, RoomPhase phase, float x, float y, float width) {
  static const SliceBorder BUBBLE = {62, 34, 34, 58};  // bubble.png.meta
  const float top = y - CARD_H / 2;
  // Somebody new sits down once there is a name to show.
  if (!m || !(plate_label_ahead(plate_name(m->name), 32, width - 44, 0) & plate_avatar_ahead(m->name, 112))) {
    plate_panel(x, y, width, CARD_H, white_a(0.45f));
    plate_label_in(tr("空位"), 30, x, y, width - 40, white_a(0.6f), 1, 0);
    return;
  }
  plate_plate(x, y, width, CARD_H, m->connected ? PLATE_PAPER : PLATE_DIM);
  if (m->mine) plate_inset(x, top + 154, width - 28, 60, PLATE_HIGHLIGHT);
  plate_avatar(m->slot, m->name, m->picture, 112, x, top + 70);
  if (m->host) plate_icon("multi/crown_host.png", x - width / 2 + 42, top + 34, 60, 54);
  plate_label(plate_name(m->name), 32, x, top + 152, width - 44, 1, 0);
  draw_status(m, phase, x, top + 214, width);
  char key[PLATE_KEY_BYTES];
  kick_key(m, key);
  const int kick = plates_find(ui, key);
  if (kick >= 0) {
    plates_draw_one(ui, kick);
    plate_label("X", 38, ui->plates[kick].x, ui->plates[kick].y - 3, 0, 1, 0);
  }
  if (m->stamp >= 0 && m->stamp < ROOM_STAMPS && plate_label_ahead(room_stamp_text(m->stamp), 22, 176, 0)) {
    sel_sliced("multi/bubble.png", x - 105, top - 60, 210, 220, BUBBLE, 120, 132, WHITE);
    stamp_picture(m->stamp, x, top + 10, 118);
    plate_label(room_stamp_text(m->stamp), 22, x, top + 88, 176, 1, 0);
  }
}

#define ROSTER_W ROOM_ROSTER_WIDTH
float room_roster_middle(int right) { return right ? 1920 - 30 - ROSTER_W / 2 : 30 + ROSTER_W / 2; }

void room_roster_place(Plates* ui, int right) {
  plates_text_button(ui, "stamps", ROSTER_W, 72, room_roster_middle(right), 596, PLATE_VIOLET, tr("贴图（△）"), 30, 1);
}

void room_roster_draw(const RoomMember* members, int count, RoomPhase phase, int right) {
  const float H = 78, x = room_roster_middle(right), left = x - ROSTER_W / 2;
  for (int i = 0; i < count; ++i) {
    const RoomMember* m = &members[i];
    const float y = 160 + (float)i * 86;
    if (!(plate_label_ahead(plate_name(m->name), 28, ROSTER_W - 160, 0) & plate_avatar_ahead(m->name, 58))) continue;
    const int done = phase == ROOM_COURSES ? m->ready : m->picked;
    plate_plate(x, y, ROSTER_W, H, !m->connected ? PLATE_DIM : m->mine ? PLATE_GOLD : PLATE_PAPER);
    plate_avatar(m->slot, m->name, m->picture, 58, left + 48, y - 2);
    plate_label(plate_name(m->name), 28, left + 88, y - 4, ROSTER_W - 160, 1, -1);
    plate_icon(!m->connected ? "multi/offline.png" : done ? "multi/check.png" : "multi/wait.png", left + ROSTER_W - 40, y - 2, 44, 44);
    if (m->stamp < 0 || m->stamp >= ROOM_STAMPS) continue;
    const float beside = right ? left - 64 : left + ROSTER_W + 64;
    plate_plate(beside, y, 112, 100, PLATE_PAPER);
    stamp_picture(m->stamp, beside, y - 2, 80);
  }
}

// ---------------------------------------------------------------- stamps

const char* room_stamp_text(int stamp) {
  static const char* const TEXTS[ROOM_STAMPS] = {
      NC_("stamp", "请多指教！"), NC_("stamp", "不错！"), NC_("stamp", "太厉害了！"), NC_("stamp", "出发！"),
      NC_("stamp", "谢谢！"), NC_("stamp", "吓一跳！"), NC_("stamp", "好可惜…"), NC_("stamp", "抱歉！"),
      NC_("stamp", "轻松！"), NC_("stamp", "燃起来了！"), NC_("stamp", "选哪首？"), NC_("stamp", "稍等一下"),
      NC_("stamp", "辛苦了！"), NC_("stamp", "太难了！"), NC_("stamp", "全连！"), NC_("stamp", "再来一局！")};
  return stamp >= 0 && stamp < ROOM_STAMPS ? trc(TEXTS[stamp]) : "";
}

void room_stamps_place(Plates* ui, StampsAt at) {
  char key[16];
  for (int i = 0; i < ROOM_STAMPS; ++i) {
    snprintf(key, sizeof key, "stamp:%d", i);
    plates_button(ui, key, 172, 190, 960 + ((float)(i % 8) - 3.5f) * 184, (at == STAMPS_IN_ROOM ? 656 : 440) + (float)(i / 8) * 196, PLATE_PAPER, 1);
  }
  const int close = plates_text_button(ui, "closeStamps", 300, 70, 960, at == STAMPS_IN_ROOM ? 1000 : 772, PLATE_SLATE, tr("关闭"), 34, 1);
  if (close >= 0) ui->plates[close].part = 1;
}

int room_stamp_pressed(const char* key) {
  if (!strcmp(key, "closeStamps")) return STAMP_CLOSE;
  if (strncmp(key, "stamp:", 6) || key[6] < '0' || key[6] > '9') return STAMP_NOT_ITS_KEY;
  const int stamp = atoi(key + 6);
  return stamp < ROOM_STAMPS ? stamp : STAMP_NOT_ITS_KEY;
}

void room_stamps_draw(const Plates* ui, StampsAt at) {
  if (at == STAMPS_OVER_SCREEN) gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 128));
  if (at == STAMPS_IN_ROOM) plate_panel(960, 790, 1560, 500, WHITE);
  else plate_panel(960, 560, 1560, 520, WHITE);
  for (int i = 0; i < ui->count; ++i) {
    const Plate* p = &ui->plates[i];
    const int stamp = room_stamp_pressed(p->key);
    if (stamp == STAMP_NOT_ITS_KEY) continue;
    plates_draw_one(ui, i);
    if (stamp < 0) continue;
    stamp_picture(stamp, p->x, p->y - 25, 112);
    plate_label(room_stamp_text(stamp), 21, p->x, p->y + 53, 150, 1, 0);
  }
}

void room_stamps_ahead(void) {
  for (int i = 0; i < ROOM_STAMPS; ++i) {
    plate_label_ahead(room_stamp_text(i), 21, 150, 0);
    plate_label_ahead(room_stamp_text(i), 22, 176, 0);
  }
  plate_label_ahead(tr("关闭"), 34, 264, 0);
}

// ---------------------------------------------------------------- lines over a screen

static const struct { float x, y, w, h, size, room; uint32_t color; } LINES[LINE_STYLES] = {
    [LINE_BANNER] = {960, 52, 980, 84, 36, 920, WHITE},
    [LINE_TOAST] = {960, 160, 1100, 92, 38, 1040, WHITE},
    [LINE_INFO] = {960, 716, 1100, 110, 38, 1040, WHITE},
    [LINE_MESSAGE] = {960, 800, 1500, 96, 36, 1440, WHITE},
    [LINE_REMOTE_NOTICE] = {1090, 52, 980, 76, 32, 910, PLATE_GOLD},
    [LINE_REMOTE_TOAST] = {960, 1016, 1320, 104, 36, 1250, WHITE},
};

// Nobody knows before what a room says next, and its line comes a frame or two later with its text rather than without.
// One that counts seconds is another every time: the digits for it are made with the first, and for any place.
static int line_begins(LineStyle style, const char* text) {
  static const char DIGITS[] = "0123456789";
  const float size = LINES[style].size, w = sel_text_width(size, text);
  const int counts = strpbrk(text, DIGITS) != NULL;
  if (counts) plate_label_ahead(DIGITS, w > LINES[style].room ? size * LINES[style].room / w : size, 0, 1);
  if (!plate_label_ahead(text, size, LINES[style].room, 1)) return 0;
  text_moving(counts);
  return 1;
}

void room_line_draw_at(LineStyle style, float x, float y, const char* text) {
  if (!text || !*text || !line_begins(style, text)) return;
  plate_panel(x, y, LINES[style].w, LINES[style].h, WHITE);
  const float up = style == LINE_INFO || style == LINE_MESSAGE ? 2 : 0;  // those two are PlateUi's labels
  plate_label_in(text, LINES[style].size, x, y - up, LINES[style].room, LINES[style].color, 1, 0);
  text_moving(0);
}

int room_line_ahead(LineStyle style, const char* text) { return plate_label_ahead(text, LINES[style].size, LINES[style].room, 1); }

void room_banner_draw(const char* text, int urgent) {
  const float x = LINES[LINE_BANNER].x, y = LINES[LINE_BANNER].y;
  if (!line_begins(LINE_BANNER, text)) return;
  plate_panel(x, y, LINES[LINE_BANNER].w, LINES[LINE_BANNER].h, WHITE);
  plate_label_in(text, LINES[LINE_BANNER].size, x, y, LINES[LINE_BANNER].room, urgent ? OTPV_RGB(255, 115, 102) : WHITE, 1, 0);  // UrgentColor
  text_moving(0);
}

void room_line_draw(LineStyle style, const char* text) { room_line_draw_at(style, LINES[style].x, LINES[style].y, text); }

// RemoteDirector.CornerLeft and the others
#define CORNER_SIZE 25
#define CORNER_SMALLER 23
int room_line_corner_ahead(const char* text) { return plate_label_ahead(text, CORNER_SIZE, 0, 1) & plate_label_ahead(text, CORNER_SMALLER, 0, 1); }

float room_line_draw_corner(LineStyle style, float top, const char* text) {
  const float X = 1466 + 220, W = 440, SIZE = CORNER_SIZE, SMALLER = CORNER_SMALLER, GAP = 6, MARGIN = 16;
  if (!text || !*text) return top;
  // Upstream's line breaks take care that no full stop stands on a line of its own; here it is a little smaller then.
  const float full = panel_text_height(SIZE, W - 2 * MARGIN, text), less = panel_text_height(SMALLER, W - 2 * MARGIN, text);
  const float size = less < full - SIZE * 0.6f ? SMALLER : SIZE, h = (size < SIZE ? less : full) + 2 * MARGIN;
  plate_panel(X, top + h / 2, W, h, WHITE);
  panel_text_wrap(X, top + MARGIN, size, W - 2 * MARGIN, LINES[style].color, 1, text);
  return top + h + GAP;
}

void room_toast_say(RoomToast* t, const char* text) {
  if (!text || !*text) return;
  snprintf(t->text, sizeof t->text, "%s", text);
  t->left = 3.5f;  // MultiDirector.ToastSeconds, and RemoteDirector's
}

void room_toast_update(RoomToast* t, float dt_sec) { t->left = fmaxf(0, t->left - dt_sec); }
const char* room_toast_text(const RoomToast* t) { return t->left > 0 ? t->text : ""; }

// ---------------------------------------------------------------- is the player sure

// MultiRoomScene.Sure
int room_sure(RoomSure* s, RoomToast* toast, const char* key, const char* question) {
  const int again = s->left > 0 && !strcmp(s->key, key);
  snprintf(s->key, sizeof s->key, "%s", again ? "" : key);
  s->left = again ? 0 : 3;  // ConfirmSeconds
  if (!again) room_toast_say(toast, question);
  else if (!strcmp(toast->text, question)) toast->left = 0;  // it has its answer
  return again;
}

void room_sure_update(RoomSure* s, float dt_sec) { s->left = fmaxf(0, s->left - dt_sec); }

void confirm_open(ConfirmBox* c, const char* title, const char* question, const char* yes, uint32_t color) {
  memset(c, 0, sizeof *c);
  c->open = 1;
  c->color = color;
  snprintf(c->title, sizeof c->title, "%s", title);
  snprintf(c->question, sizeof c->question, "%s", question);
  snprintf(c->yes, sizeof c->yes, "%s", yes);
  plates_text_button(&c->ui, "no", 420, 96, 720, 648, PLATE_SLATE, tr("返回"), 34, 1);
  plates_text_button(&c->ui, "yes", 420, 96, 1200, 648, color, c->yes, 34, 1);
  plates_settle(&c->ui, "", "no");
}

static ConfirmAct confirm_act(ConfirmBox* c, PlateAct act) {
  if (act == PLATE_NOTHING) return CONFIRM_NOTHING;
  if (act == PLATE_MOVED) return CONFIRM_MOVED;
  c->open = 0;
  return act == PLATE_PRESSED && !strcmp(plates_focused(&c->ui), "yes") ? CONFIRM_YES : CONFIRM_NO;
}
ConfirmAct confirm_input(ConfirmBox* c, uint32_t pressed) { return c->open ? confirm_act(c, plates_input(&c->ui, pressed)) : CONFIRM_NOTHING; }
ConfirmAct confirm_tap(ConfirmBox* c, int x, int y) { return c->open ? confirm_act(c, plates_tap(&c->ui, x, y)) : CONFIRM_NOTHING; }

void confirm_draw(const ConfirmBox* c) {
  if (!c->open) return;
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(10, 5, 26, 140));  // WorldLobbyScene.Shade
  plate_panel(960, 540, 1120, 420, WHITE);
  plate_label(c->title, 46, 960, 392, 1000, 0, 0);
  plate_label(c->question, 34, 960, 514, 1000, 0, 0);
  plates_draw(&c->ui);
}
