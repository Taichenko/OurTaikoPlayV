#include "room_gallery.h"

#if defined(OTPV_BENCH) || !defined(__vita__)

#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "game.h"
#include "lang.h"

#define SEATS 5  // the server's maxMembers
#define LONG_NAME "一位名字特别特别特别特别特别特别特别特别特别长的玩家"  // lang: keep

static struct {
  GalleryPage page;
  int state;
  Plates ui;
  CodePad code;
  RoomToast toast;
  RoomSure sure;
  ConfirmBox box;
  int stamps_open, stamp;  // the stamp the player sent last
  float stamp_left;
  char message[256], did[64], picture[256];
} s;

GalleryPage room_gallery_page(void) { return s.page; }
const Plates* room_gallery_plates(void) { return s.box.open ? &s.box.ui : &s.ui; }
const char* room_gallery_code(void) { return s.code.digits; }
const char* room_gallery_toast(void) { return room_toast_text(&s.toast); }
const char* room_gallery_did(void) { return s.did; }
void room_gallery_picture(const char* path) { snprintf(s.picture, sizeof s.picture, "%s", path); }

// 0-4: so many in the lobby; then each phase; the last with the longest names.
enum { MEMBERS_AWAY = SEATS, MEMBERS_PICKING, MEMBERS_COURSES, MEMBERS_LOADING, MEMBERS_PLAYING, MEMBERS_LONG, MEMBERS_GUEST, MEMBERS_STATES };

int room_gallery_states(GalleryPage page) {
  static const int STATES[GALLERY_PAGES] = {[GALLERY_PLATES] = 2, [GALLERY_CODE] = 2, [GALLERY_MEMBERS] = MEMBERS_STATES,
                                            [GALLERY_STAMPS] = 1, [GALLERY_ROSTER] = 4, [GALLERY_LINES] = 3, [GALLERY_CONFIRM] = 2};
  return STATES[page];
}

static int members(RoomMember out[SEATS]) {
  static const char* const NAMES[SEATS] = {"Don", "かつ", "鼓打", "", "Tetsuo"};  // lang: keep, players' names
  static const char* const LONG[SEATS] = {"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", LONG_NAME,
                                          "とてもとてもとてもとてもとてもとてもとてもながいなまえ",  // lang: keep
                                          "i", "ＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷＷ"};
  const int all = s.page == GALLERY_ROSTER || s.state >= SEATS;
  const int n = all ? SEATS : s.state + 1, long_names = s.page == GALLERY_ROSTER ? s.state >= 2 : s.state == MEMBERS_LONG;
  memset(out, 0, SEATS * sizeof *out);
  for (int i = 0; i < n; ++i) {
    RoomMember* m = &out[i];
    snprintf(m->id, sizeof m->id, "account-%d", i);
    snprintf(m->name, sizeof m->name, "%s", long_names ? LONG[i] : NAMES[i]);
    if (i == 1) snprintf(m->picture, sizeof m->picture, "%s", s.picture);
    m->slot = i;
    m->host = i == (s.state == MEMBERS_GUEST);
    m->mine = i == 0;
    m->connected = !(all && i == 3);
    m->away = s.state == MEMBERS_AWAY && i >= 2;
    m->picked = m->ready = m->loaded = m->finished = i % 2 == 0;
    m->in_round = i != 2;
    m->course = i == 4 ? -1 : 4 - i;
    m->level = i == 4 ? 0 : 10 - 2 * i;
    m->score = 1234560 - 412345L * i;
    m->stamp = i == 0 && s.stamp_left > 0 ? s.stamp : s.page == GALLERY_ROSTER && i % 3 == 1 ? 5 * i : -1;
  }
  return n;
}

static RoomPhase phase(void) {
  static const RoomPhase PHASES[MEMBERS_STATES] = {[MEMBERS_PICKING] = ROOM_PICKING, [MEMBERS_COURSES] = ROOM_COURSES, [MEMBERS_LOADING] = ROOM_LOADING, [MEMBERS_PLAYING] = ROOM_PLAYING};
  if (s.page == GALLERY_ROSTER) return s.state % 2 ? ROOM_COURSES : ROOM_PICKING;
  return PHASES[s.state];
}

// ---------------------------------------------------------------- what can be pressed

static void place(void) {
  char context[32];
  const char* wanted = "";
  RoomMember who[SEATS];
  plates_begin(&s.ui);
  switch (s.page) {
    case GALLERY_PLATES:
      plates_board(&s.ui, "quick", 380, 500, PLATE_ORANGE, !s.state);
      plates_board(&s.ui, "create", 960, 500, PLATE_TEAL, !s.state);
      plates_board(&s.ui, "join", 1540, 500, PLATE_VIOLET, !s.state);
      plates_text_button(&s.ui, "back", 300, 92, 210, 950, PLATE_SLATE, tr("返回"), 38, 1);
      plates_text_button(&s.ui, "lastResult", 340, 92, 560, 950, PLATE_SLATE, tr("上一局结果"), 34, !s.state);
      plates_text_button(&s.ui, "leave", 300, 92, 1710, 950, PLATE_ROSE, tr("退出房间"), 36, 1);
      break;
    case GALLERY_CODE:
      code_pad_place(&s.ui, !s.state);
      plates_text_button(&s.ui, "back", 300, 92, 210, 950, PLATE_SLATE, tr("返回"), 38, !s.state);
      wanted = "key:ok";
      break;
    case GALLERY_MEMBERS: {
      const int n = members(who), stamps = s.stamps_open;
      for (int i = 1; i < n && !stamps && phase() == ROOM_LOBBY && who[0].host; ++i)
        room_card_place_kick(&s.ui, &who[i], room_card_x(SEATS, i), ROOM_CARD_Y, room_card_width(SEATS));
      wanted = stamps ? "stamp:0" : "stamps";
      if (stamps) { room_stamps_place(&s.ui, STAMPS_IN_ROOM); break; }
      plates_text_button(&s.ui, "stamps", 300, 92, 210, 950, PLATE_VIOLET, tr("贴图"), 36, 1);
      plates_text_button(&s.ui, "leave", 300, 92, 1710, 950, PLATE_ROSE, tr("退出房间"), 36, 1);
      break;
    }
    case GALLERY_STAMPS:
      room_stamps_place(&s.ui, STAMPS_OVER_SCREEN);
      wanted = "stamp:0";
      break;
    case GALLERY_ROSTER: room_roster_place(&s.ui, s.state % 2); break;
    case GALLERY_CONFIRM: plates_text_button(&s.ui, "block", 460, 110, 960, 540, PLATE_ROSE, tr("屏蔽"), 40, 1); break;
    default: break;
  }
  snprintf(context, sizeof context, "%d/%d/%d", (int)s.page, s.state, s.stamps_open);
  plates_settle(&s.ui, context, wanted);
}

void room_gallery_open(GalleryPage page, int state) {
  char picture[sizeof s.picture];
  memcpy(picture, s.picture, sizeof picture);
  memset(&s, 0, sizeof s);
  memcpy(s.picture, picture, sizeof picture);
  s.page = page;
  s.state = state;
  if (page == GALLERY_CONFIRM) {
    char question[256];
    snprintf(question, sizeof question, tr("要屏蔽 %s 吗？之后你们在大厅里互相看不见。"), state ? LONG_NAME : "Katsu");
    confirm_open(&s.box, tr("屏蔽"), question, tr("屏蔽"), PLATE_ROSE);
  }
  place();
}

// ---------------------------------------------------------------- what the plates do

static void act(PlateAct what) {
  char text[256];
  const char* key = plates_focused(&s.ui);
  if (what == PLATE_BACK) {
    if (s.page == GALLERY_CODE) memset(&s.code, 0, sizeof s.code);
    if (s.stamps_open) s.stamps_open = 0;
    else if (s.page == GALLERY_MEMBERS) { key = "leave"; what = PLATE_PRESSED; }
  }
  if (what != PLATE_PRESSED) return;
  const int stamp = room_stamp_pressed(key);
  if (stamp != STAMP_NOT_ITS_KEY) {
    if (stamp >= 0) {
      s.stamp = stamp;
      s.stamp_left = ROOM_STAMP_SEC;
      snprintf(s.did, sizeof s.did, "stamp %d", stamp);
    }
    s.stamps_open = 0;
  } else if (!strcmp(key, "stamps")) {
    s.stamps_open = 1;
  } else if (!strcmp(key, "leave")) {
    if (room_sure(&s.sure, &s.toast, key, TRC("room", "再按一次退出房间。"))) snprintf(s.did, sizeof s.did, "leave");
  } else if (!strncmp(key, "kick:", 5)) {
    RoomMember who[SEATS];
    members(who);
    snprintf(text, sizeof text, tr("再按一次将 %s 移出房间。"), plate_name(who[(key[strlen(key) - 1] - '0') % SEATS].name));
    if (room_sure(&s.sure, &s.toast, key, text)) snprintf(s.did, sizeof s.did, "%.60s", key);
  } else if (!strcmp(key, "block")) {
    room_gallery_open(GALLERY_CONFIRM, s.state);
  } else {
    const CodeAct typed = code_pad_press(&s.code, key);
    if (typed == CODE_ENTERED && code_pad_full(&s.code)) snprintf(s.did, sizeof s.did, "join %s", s.code.digits);
    else if (typed == CODE_ENTERED) room_toast_say(&s.toast, tr("房间号是 5 位数字。"));
  }
}

static void answered(ConfirmAct answer) {
  if (answer == CONFIRM_YES) snprintf(s.did, sizeof s.did, "blocked");
}

void room_gallery_update(float dt_sec, uint32_t pressed) {
  room_toast_update(&s.toast, dt_sec);
  room_sure_update(&s.sure, dt_sec);
  if (s.stamp_left > 0) s.stamp_left -= dt_sec;
  const int turn = !!(pressed & OTPV_BTN_TRI) - !!(pressed & OTPV_BTN_SELECT);
  if (turn) room_gallery_open((GalleryPage)(((int)s.page + turn + GALLERY_PAGES) % GALLERY_PAGES), 0);
  else if (pressed & OTPV_BTN_SQUARE) room_gallery_open(s.page, (s.state + 1) % room_gallery_states(s.page));
  else if (s.box.open) answered(confirm_input(&s.box, pressed));
  else act(plates_input(&s.ui, pressed));
  place();
}

void room_gallery_tap(int x, int y) {
  if (s.box.open) answered(confirm_tap(&s.box, x, y));
  else act(plates_tap(&s.ui, x, y));
  place();
}

// ---------------------------------------------------------------- drawing

void room_gallery_draw(void) {
  RoomMember who[SEATS];
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(72, 60, 118));
  switch (s.page) {
    case GALLERY_PLATES:
      plates_draw_board(&s.ui, "quick", "multi/open.png", tr("自由房间"), tr("加入正在等人的房间，"), tr("或者开一个谁都能进的房间"));
      plates_draw_board(&s.ui, "create", "multi/lock.png", tr("私人房间"), tr("创建房间，把房间号"), tr("告诉朋友"));
      plates_draw_board(&s.ui, "join", "multi/mark.png", TRC("room menu", "输入房间号"), tr("用 5 位房间号"), tr("加入朋友的房间"));
      if (s.state) room_line_draw(LINE_MESSAGE, tr("连接中…"));
      break;
    case GALLERY_CODE: code_pad_draw(&s.code, &s.ui, TRC("room", "输入房间号")); break;
    case GALLERY_MEMBERS: {
      const int n = members(who);
      for (int i = 0; i < SEATS; ++i) room_card_draw(&s.ui, i < n ? &who[i] : NULL, phase(), room_card_x(SEATS, i), ROOM_CARD_Y, room_card_width(SEATS));
      if (s.stamps_open) room_stamps_draw(&s.ui, STAMPS_IN_ROOM);
      else room_line_draw(LINE_INFO, tr("等待房主开始…"));
      break;
    }
    case GALLERY_STAMPS: room_stamps_draw(&s.ui, STAMPS_OVER_SCREEN); break;
    case GALLERY_ROSTER: room_roster_draw(who, members(who), phase(), s.state % 2); break;
    case GALLERY_LINES:
      if (s.state < 2) {
        const char* text = s.state ? tr("你还没回到房间，下一局就开始了，已被移出房间。") : TRC("room", "等待其他玩家…");
        for (int i = 0; i < LINE_MESSAGE; ++i) room_line_draw((LineStyle)i, text);
        room_line_draw_at(LINE_MESSAGE, 960, 860, text);
        room_line_draw(LINE_REMOTE_TOAST, text);
      } else {
        float top = ROOM_CORNER_TOP;
        room_line_draw_at(LINE_REMOTE_NOTICE, 520, 400, tr("连接中断，正在重连…"));
        top = room_line_draw_corner(LINE_BANNER, top, TRC("room", "等待其他玩家…"));
        top = room_line_draw_corner(LINE_REMOTE_TOAST, top, tr("你还没回到房间，下一局就开始了，已被移出房间。"));
        room_line_draw_corner(LINE_REMOTE_NOTICE, top, tr("连接中断，正在重连…"));
      }
      break;
    default: break;
  }
  plates_draw(&s.ui);
  room_line_draw(LINE_TOAST, room_toast_text(&s.toast));
  confirm_draw(&s.box);
}

#endif
