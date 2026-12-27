#include "room_screen.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "grpc_line.h"
#include "hints.h"
#include "lang.h"
#include "online.h"
#include "pictures.h"
#include "room_result.h"
#include "skin.h"
#include "text.h"

#define RESULT_WAIT_SEC 0.5f
#define FACE_AGAIN_SEC 0.25f  // a lock of the network's side is taken for each

// ---------------------------------------------------------------- pictures

static const char* const PICTURES[] = {"multi/room_bg.png", "multi/clock.png"};
#define OWN_PICTURES ((int)(sizeof PICTURES / sizeof *PICTURES))

const char* room_screen_picture(int i) {
  int results = 0;
  while (room_result_picture(results)) ++results;
  if (i >= 0 && i < OWN_PICTURES) return PICTURES[i];
  i -= OWN_PICTURES;
  return i >= 0 && i < results ? room_result_picture(i) : room_parts_picture(i - results);
}

int room_screen_ready(void) {
  int ready = 1;
  for (int i = 0; i < OWN_PICTURES; ++i) ready &= skin_want(PICTURES[i]);
  for (int i = 0; room_result_picture(i); ++i) ready &= skin_want(room_result_picture(i));
  return room_parts_ready() && ready;
}

// ---------------------------------------------------------------- words

const char* room_phase_text(int phase) {
  switch (phase) {
    case MULTI_LOBBY: return tr("等待玩家");
    case MULTI_SONG_SELECT: return tr("选曲中");
    case MULTI_SONG_DRAW: return tr("歌曲决定");
    case MULTI_COURSE: return tr("选择难度");
    case MULTI_LOADING: return tr("加载歌曲中…");
    case MULTI_PLAYING: return tr("演奏中");
    case MULTI_RESULT: return tr("结果发表");
    default: return "";
  }
}

void room_error_text(const char* code, char* out, size_t size) {
  static const struct { const char *code, *text; } TEXTS[] = {
      {"SIGN_IN_REQUIRED", N_("联机房间需要 OurTaiko 账号。再选一次房间即可登录。")},
      {"AUTH_REQUIRED", N_("登录已过期。再选一次房间即可重新登录。")},
      {"AUTH_UNAVAILABLE", N_("无法连接账号中心，请稍后再试。")},
      {"BANNED", N_("该账号无法使用联机房间。")},
      {"TOO_MANY_MESSAGES", N_("请求过多，连接已断开。")},
      {"NOT_AVAILABLE", N_("联机房间暂不可用。")},
      {"SERVER_UNREACHABLE", N_("无法连接服务器。")},
      {"CONNECTION_LOST", N_("与房间的连接已断开。")},
      {"TIMEOUT", N_("服务器没有响应。")},
      {"UPDATE_REQUIRED", N_("请更新游戏后再联机。")},
      {"ALREADY_IN_ROOM", N_("你已经在房间里了。")},
      {"ROOM_NOT_FOUND", N_("没有这个房间号。")},
      {"BAD_ROOM_CODE", N_("房间号是 5 位数字。")},
      {"ROOM_FULL", N_("房间已满。")},
      {"ROOM_BUSY", N_("该房间正在进行中，请稍后再试。")},
      {"ROOM_CLOSED", N_("房间已解散。")},
      {"SERVER_FULL", N_("服务器房间已满，请稍后再试。")},
      {"NOT_HOST", N_("只有房主可以这样做。")},
      {"BAD_PHASE", N_("现在不能这样做。")},
      {"BAD_REQUEST", N_("房间没有接受这个操作。")},
      {"LEFT_BEHIND", N_("你还没回到房间，下一局就开始了，已被移出房间。")},
      {"NOT_ENOUGH_PLAYERS", N_("人数不足，回到大厅。")},
      {"CHART_NOT_FOUND", N_("这首歌无法在房间里演奏。")},
      {"NO_CHARTS", N_("没有可以抽选的歌曲。")},
      {"LOAD_FAILED", N_("歌曲加载失败，回到大厅。")},
      {"SERVER_ERROR", N_("服务器出错了，请重试。")},
      {"KICKED", N_("你被房主移出了房间。")},
      {"REPLACED", N_("这个账号在别处进入了房间。")},
      {"NOT_IN_ROOM", N_("你已经不在房间里了。")},
      {"RECONNECTED", N_("已重新连上房间。")},
      {"SOURCE_UNKNOWN", N_("当前版本无法演奏这首歌，请更新游戏。")},
      {"COURSE_MISSING", N_("这首歌没有这个难度。")},
      {"CHART_LOAD_FAILED", N_("谱面读取失败。")}};
  const char* text = NULL;
  out[0] = 0;
  if (!code[0]) return;
  for (size_t i = 0; i < sizeof TEXTS / sizeof *TEXTS && !text; ++i)
    if (!strcmp(TEXTS[i].code, code)) text = tr(TEXTS[i].text);
  if (text) snprintf(out, size, "%s", text);
  else snprintf(out, size, tr("出错了（%s）。"), code);
}

void room_say_error(RoomScreen* r, const char* code) {
  char text[sizeof r->toast.text];
  room_error_text(code, text, sizeof text);
  room_toast_say(&r->toast, text);
}

// ---------------------------------------------------------------- a join, from the press to what came of it

static void forget_room(RoomScreen* r) {
  r->in_session = r->heard = 0;
  r->returned_in = 0;
  memset(r->stamps, 0, sizeof r->stamps);
}

static void ask_sign_in(RoomScreen* r, const char* code) {
  snprintf(r->asked_for, sizeof r->asked_for, "%s", code);
  r->wish = ROOM_WISH_SIGN_IN;
}

// JoinRoom
static void join(RoomScreen* r, int ask_again) {
  if (r->busy || r->now->status != MULTI_OUT) return;
  const int begun = r->way == ROOM_BY_NUMBER ? multi_join(r->number) : r->way == ROOM_PRIVATE ? multi_create_private() : multi_quick_match();
  r->now = multi_look();
  forget_room(r);
  r->shown_round = r->launched_round = r->reviewing = 0;  // its rounds are counted anew
  r->ask_again = ask_again;
  r->busy = begun;
  if (begun) snprintf(r->message, sizeof r->message, "%s", tr("连接中…"));
  else room_error_text("CONNECTION_LOST", r->message, sizeof r->message);
}

// Connect
static void connect_by(RoomScreen* r, int way) {
  if (r->busy || r->now->status != MULTI_OUT) return;
  r->way = way;
  snprintf(r->number, sizeof r->number, "%s", way == ROOM_BY_NUMBER ? r->pad.digits : "");
  if (multi_signed_in()) join(r, 1);
  else ask_sign_in(r, "SIGN_IN_REQUIRED");
}

void room_screen_signed_in(RoomScreen* r, int joined) {
  char code[sizeof r->asked_for];
  if (!r->asked_for[0]) return;
  memcpy(code, r->asked_for, sizeof code);
  r->asked_for[0] = 0;
  if (r->has_left) return;
  if (joined && multi_signed_in()) join(r, 0);
  else room_error_text(code, r->message, sizeof r->message);
}

static void joined(RoomScreen* r) {
  const MultiState* s = r->now;
  r->busy = 0;
  if (s->status == MULTI_OUT && !s->had_room) {
    if (r->ask_again && (!strcmp(s->code, "AUTH_REQUIRED") || !strcmp(s->code, "SIGN_IN_REQUIRED"))) {
      r->message[0] = 0;
      ask_sign_in(r, s->code);
    } else {
      room_error_text(s->code, r->message, sizeof r->message);
    }
    return;
  }
  r->in_session = 1;
  r->message[0] = 0;
  r->entering = 0;
  memset(&r->pad, 0, sizeof r->pad);
}

// OnClosed, the screen's and MultiDirector's
static void ended(RoomScreen* r) {
  room_error_text(r->now->code, r->message, sizeof r->message);
  if (!r->up) room_toast_say(&r->toast, r->message);
  r->stamps_open = r->entering = 0;
  memset(&r->sure, 0, sizeof r->sure);
  forget_room(r);
}

// ---------------------------------------------------------------- what the room does

// Hear: somebody new in the lobby, and the round's beginning. The first sight of a room makes no sound.
static void hear(RoomScreen* r) {
  const MultiState* s = r->now;
  if (!s->has_room) { r->heard = 0; return; }
  if (r->heard && s->rooms == r->seen) return;
  if (r->heard) {
    int came = 0;
    for (int i = 0; i < s->room.member_count; ++i) {
      int known = 0;
      for (int k = 0; k < r->heard_count; ++k) known |= !strcmp(r->heard_members[k], s->room.members[i].id);
      came |= !known;
    }
    if (r->heard_phase == MULTI_LOBBY && s->room.phase == MULTI_SONG_SELECT) r->sounds |= ROOM_SOUND_STARTED;
    else if (s->room.phase == MULTI_LOBBY && came) r->sounds |= ROOM_SOUND_JOINED;
  }
  r->heard = 1;
  r->seen = s->rooms;
  r->heard_phase = s->room.phase;
  r->heard_count = s->room.member_count;
  for (int i = 0; i < s->room.member_count; ++i) memcpy(r->heard_members[i], s->room.members[i].id, MULTI_ID);
}

static void stamped(RoomScreen* r, const MultiEvent* e) {
  RoomStamp* at = &r->stamps[0];
  for (int i = 0; i < MULTI_MEMBERS; ++i)  // theirs, or the one that has the least left
    if (r->stamps[i].left > 0 && !strcmp(r->stamps[i].id, e->who)) { at = &r->stamps[i]; break; }
    else if (r->stamps[i].left < at->left) at = &r->stamps[i];
  memcpy(at->id, e->who, sizeof at->id);
  at->stamp = e->stamp;
  at->left = ROOM_STAMP_SEC;
  const MultiMember* who = r->tells_stamps ? multi_find(r->now, e->who) : NULL;
  if (!who || !room_stamp_text(e->stamp)[0]) return;
  char text[sizeof r->toast.text];
  snprintf(text, sizeof text, TRC("room", "%s：%s"), plate_name(who->name), room_stamp_text(e->stamp));
  room_toast_say(&r->toast, text);
}

// Their pictures: asked for now and then until each is here, or there is none.
static const RoomFace* face_of(const RoomScreen* r, const char* url) {
  for (int i = 0; i < ROOM_FACES; ++i)
    if (!strcmp(r->faces[i].url, url)) return &r->faces[i];
  return NULL;
}
int room_face(const RoomScreen* r, const char* url, char* path, size_t size) {
  const RoomFace* f = url[0] ? face_of(r, url) : NULL;
  snprintf(path, size, "%s", f && f->state == 1 ? f->path : "");
  return path[0] != 0;
}
static void find_faces(RoomScreen* r, float dt_sec) {
  const MultiState* s = r->now;
  const char* wanted[ROOM_FACES];
  int count = 0;
  for (int i = 0; s->has_room && i < s->room.member_count; ++i) wanted[count++] = s->room.members[i].avatar;
  for (int i = 0; s->has_result && i < s->result.player_count; ++i) wanted[count++] = s->result.players[i].avatar;
  for (int i = 0; i < count; ++i) {
    const char* url = wanted[i];
    if (!url[0]) continue;
    RoomFace* f = (RoomFace*)face_of(r, url);
    for (int k = 0; !f && k < ROOM_FACES; ++k) {  // that of somebody who is gone makes room
      int used = 0;
      for (int m = 0; m < count; ++m) used |= !strcmp(r->faces[k].url, wanted[m]);
      if (used && r->faces[k].url[0]) continue;
      f = &r->faces[k];
      memset(f, 0, sizeof *f);
      snprintf(f->url, sizeof f->url, "%s", url);
    }
    if (!f || f->state || (f->wait -= dt_sec) > 0) continue;
    f->wait = FACE_AGAIN_SEC;
    f->state = online_picture(f->url, f->path, sizeof f->path);
  }
}

// TellReturned: this screen being up is being back, and the room's answer the only proof that it has heard so.
static void tell_returned(RoomScreen* r, float dt_sec) {
  const MultiMember* me = multi_me(r->now);
  r->returned_in = fmaxf(0, r->returned_in - dt_sec);
  if (!me || !me->away || !r->now->connected || r->returned_in > 0) return;
  r->returned_in = 1;  // ReturnedSeconds
  multi_returned();
}

void room_follow(RoomScreen* r, float dt_sec) {
  const MultiState* s = r->now = multi_look();
  MultiEvent e;
  room_toast_update(&r->toast, dt_sec);
  for (int i = 0; i < MULTI_MEMBERS; ++i) r->stamps[i].left = fmaxf(0, r->stamps[i].left - dt_sec);
  if (r->busy && s->status != MULTI_JOINING) joined(r);
  while (multi_take(&e)) {
    if (e.kind == MULTI_NOTICE) room_say_error(r, e.code), ++r->notices;
    else if (e.kind == MULTI_STAMP) stamped(r, &e);
  }
  if (r->in_session && s->status == MULTI_OUT) ended(r);
  if (s->status == MULTI_RECONNECTING) {
    room_toast_say(&r->toast, tr("连接中断，正在重连…"));
    r->toast.left = 0.5f;
  }
  find_faces(r, dt_sec);
}

RoomCall room_call(const MultiState* s) {
  const MultiMember* me = multi_me(s);
  if (!me) return ROOM_CALL_NOTHING;
  if (s->room.phase >= MULTI_SONG_SELECT && s->room.phase <= MULTI_COURSE && me->connected) return ROOM_CALL_CHOOSE;
  return s->room.phase == MULTI_LOADING && me->playing && !me->loaded && s->room.has_song ? ROOM_CALL_LOAD : ROOM_CALL_NOTHING;
}

int room_result_waits(const RoomScreen* r, const MultiState* s) {
  if (!s->has_result) return 0;
  if (r->reviewing) return 1;
  if (s->result.round <= r->shown_round) return 0;
  return !s->has_room || s->room.phase == MULTI_RESULT || s->room.phase == MULTI_LOBBY;
}
void room_result_seen(RoomScreen* r, const MultiState* s) {
  if (s->has_result && s->result.round > r->shown_round) r->shown_round = s->result.round;
  r->reviewing = 0;
}

int room_members(const RoomScreen* r, const MultiState* s, RoomMember out[MULTI_MEMBERS]) {
  const MultiRoom* room = &s->room;
  if (!s->has_room) return 0;
  for (int i = 0; i < room->member_count; ++i) {
    const MultiMember* from = &room->members[i];
    int at = i;
    for (; at > 0 && out[at - 1].slot > from->slot; --at) out[at] = out[at - 1];
    RoomMember* m = &out[at];
    memset(m, 0, sizeof *m);
    snprintf(m->id, sizeof m->id, "%s", from->id);
    snprintf(m->name, sizeof m->name, "%s", from->name);
    m->slot = from->slot;
    m->host = !strcmp(from->id, room->host);
    m->mine = !strcmp(from->id, s->me);
    m->connected = from->connected;
    m->away = from->away && (room->phase == MULTI_LOBBY || room->phase == MULTI_RESULT);
    m->picked = from->picked, m->ready = from->ready, m->loaded = from->loaded, m->finished = from->finished;
    m->in_round = from->playing;
    m->course = from->course;
    m->stamp = -1;
    for (int k = 0; room->has_song && k < room->song.course_count; ++k)
      if (room->song.courses[k].course == from->course) m->level = room->song.courses[k].level;
    for (int k = 0; k < s->status_count; ++k)
      if (!strcmp(s->statuses[k].id, from->id)) m->score = s->statuses[k].play.score;
    for (int k = 0; k < MULTI_MEMBERS; ++k)
      if (r->stamps[k].left > 0 && !strcmp(r->stamps[k].id, from->id)) m->stamp = r->stamps[k].stamp;
    room_face(r, from->avatar, m->picture, sizeof m->picture);
  }
  return room->member_count;
}

// ---------------------------------------------------------------- what can be pressed

RoomPhase room_card_phase(int phase) {
  static const RoomPhase PHASES[] = {ROOM_RESULTS, ROOM_LOBBY, ROOM_PICKING, ROOM_DRAWN, ROOM_COURSES, ROOM_LOADING, ROOM_PLAYING, ROOM_RESULTS};
  return phase >= 0 && phase <= MULTI_RESULT ? PHASES[phase] : ROOM_RESULTS;  // which says nothing of anybody
}

static int slots_of(const MultiRoom* room) {
  const int n = room->max_members > room->member_count ? room->max_members : room->member_count;
  return n < 1 ? 1 : n > MULTI_MEMBERS ? MULTI_MEMBERS : n;
}

// Who is in the room: connected, and back from the last round.
typedef struct { int present, needed, away; } Lobby;
static Lobby lobby_of(const MultiRoom* room) {
  Lobby l = {0, room->min_players > 1 ? room->min_players : 1, 0};
  for (int i = 0; i < room->member_count; ++i) {
    l.present += room->members[i].connected && !room->members[i].away;
    l.away += room->members[i].away != 0;
  }
  return l;
}

static const char* place_room(RoomScreen* r) {
  Plates* ui = &r->ui;
  const MultiState* s = r->now;
  const MultiRoom* room = &s->room;
  const int lobby = room->phase == MULTI_LOBBY, host = multi_is_host(s);
  const char* wanted = "stamps";
  if (r->stamps_open) {
    room_stamps_place(ui, STAMPS_IN_ROOM);
    return "stamp:0";
  }
  if (host && lobby) {
    RoomMember who[MULTI_MEMBERS];
    const int n = room_members(r, s, who), slots = slots_of(room);
    const Lobby l = lobby_of(room);
    for (int i = 0; i < n; ++i)
      if (!who[i].mine) room_card_place_kick(ui, &who[i], room_card_x(slots, i), ROOM_CARD_Y, room_card_width(slots));
    if (!room->is_public) plates_button(ui, "open", 420, 150, 480, 716, PLATE_TEAL, 1);
    plates_button(ui, "start", 460, 150, 960, 716, PLATE_ORANGE, l.present >= l.needed);
    if (l.present >= l.needed) wanted = "start";
  }
  plates_text_button(ui, "stamps", 300, 92, 210, 950, PLATE_VIOLET, tr("贴图"), 36, 1);
  if (s->has_result && lobby) plates_text_button(ui, "lastResult", 340, 92, 560, 950, PLATE_SLATE, tr("上一局结果"), 34, 1);
  plates_text_button(ui, "leave", 300, 92, 1710, 950, PLATE_ROSE, tr("退出房间"), 36, 1);
  return wanted;
}

// The ranking takes the room's place in one piece.
static int result_up(RoomScreen* r) {
  if (!room_result_waits(r, r->now)) {
    r->result_in = RESULT_WAIT_SEC;
    return 0;
  }
  return r->view == ROOM_VIEW_RESULT || room_result_ready(&r->now->result) || r->result_in <= 0;
}

static void place(RoomScreen* r) {
  char context[32];
  const char* wanted = "";
  const MultiState* s = r->now;
  r->view = result_up(r) ? ROOM_VIEW_RESULT : s->has_room ? ROOM_VIEW_ROOM : r->entering ? ROOM_VIEW_CODE : ROOM_VIEW_MENU;
  plates_begin(&r->ui);
  r->ui.by_place = 1;  // upstream's keys go round everything in one line
  if (r->view == ROOM_VIEW_MENU) {
    plates_board(&r->ui, "quick", 380, 500, PLATE_ORANGE, !r->busy);
    plates_board(&r->ui, "create", 960, 500, PLATE_TEAL, !r->busy);
    plates_board(&r->ui, "join", 1540, 500, PLATE_VIOLET, !r->busy);
  } else if (r->view == ROOM_VIEW_CODE) {
    code_pad_place(&r->ui, !r->busy);
    wanted = "key:ok";
  } else if (r->view == ROOM_VIEW_RESULT) {
    wanted = room_result_place(&r->ui, s->has_room, r->stamps_open);
  } else {
    wanted = place_room(r);
  }
  if (r->view == ROOM_VIEW_MENU || r->view == ROOM_VIEW_CODE) plates_text_button(&r->ui, "back", 300, 92, 210, 950, PLATE_SLATE, TRC("board", "返回"), 38, !r->busy);
  snprintf(context, sizeof context, "%d/%d/%d", r->view, s->has_room ? s->room.phase : 0, r->stamps_open);
  plates_settle(&r->ui, context, wanted);
}

// ---------------------------------------------------------------- what the plates do

static void back(RoomScreen* r) {
  if (r->stamps_open) {
    r->stamps_open = 0;
  } else if (r->view == ROOM_VIEW_RESULT) {
    room_result_seen(r, r->now);
  } else if (r->view == ROOM_VIEW_CODE) {  // also while that room is joined: the menu says how it goes
    r->entering = 0;
    memset(&r->pad, 0, sizeof r->pad);
  } else if (r->view == ROOM_VIEW_ROOM) {
    if (room_sure(&r->sure, &r->toast, "leave", TRC("room", "再按一次退出房间。"))) multi_leave();
  } else if (!r->busy) {
    r->has_left = 1;
    multi_forget();
    r->now = multi_look();
    r->wish = ROOM_WISH_LEAVE;
  }
}

static void press(RoomScreen* r, const char* key) {
  const int stamp = room_stamp_pressed(key);
  if (stamp != STAMP_NOT_ITS_KEY) {
    if (stamp >= 0) multi_send_stamp(stamp);
    r->stamps_open = 0;
  } else if (!strcmp(key, "back")) {
    r->sounds |= ROOM_SOUND_KA;  // over the don, as Back plays it
    back(r);
  } else if (!strcmp(key, "leave")) {
    back(r);
  } else if (!strcmp(key, "ok")) {
    room_result_seen(r, r->now);
  } else if (!strcmp(key, "lastResult")) {
    r->reviewing = 1;
  } else if (!strcmp(key, "quick")) {
    connect_by(r, ROOM_OPEN_TO_ALL);
  } else if (!strcmp(key, "create")) {
    connect_by(r, ROOM_PRIVATE);
  } else if (!strcmp(key, "join")) {
    r->entering = 1;
    r->message[0] = 0;
    memset(&r->pad, 0, sizeof r->pad);
  } else if (!strcmp(key, "stamps")) {
    r->stamps_open = 1;
  } else if (!strcmp(key, "start")) {
    multi_lock_members();
  } else if (!strcmp(key, "open")) {
    if (room_sure(&r->sure, &r->toast, key, tr("再按一次公开房间，之后不能改回。"))) multi_open_room();
  } else if (!strncmp(key, "kick:", 5)) {
    char question[256];
    const MultiMember* who = multi_find(r->now, key + 5);
    if (!who) return;
    snprintf(question, sizeof question, tr("再按一次将 %s 移出房间。"), plate_name(who->name));
    if (room_sure(&r->sure, &r->toast, key, question)) multi_kick(who->id);
  } else if (code_pad_press(&r->pad, key) == CODE_ENTERED) {
    if (code_pad_full(&r->pad)) connect_by(r, ROOM_BY_NUMBER);
    else room_say_error(r, "BAD_ROOM_CODE");
  }
}

static RoomWish done(RoomScreen* r) {
  const RoomWish wish = r->wish;
  r->wish = ROOM_WISH_NOTHING;
  return wish;
}

static RoomWish act(RoomScreen* r, PlateAct what) {
  char key[PLATE_KEY_BYTES];
  if (what == PLATE_NOTHING) return done(r);
  r->sounds |= what == PLATE_PRESSED ? ROOM_SOUND_DON : ROOM_SOUND_KA;
  snprintf(key, sizeof key, "%s", plates_focused(&r->ui));
  if (what == PLATE_PRESSED) press(r, key);
  else if (what == PLATE_BACK) back(r);
  if (what != PLATE_MOVED) place(r);
  return done(r);
}

static int listens(const RoomScreen* r) { return !r->has_left && !r->asked_for[0]; }

RoomWish room_screen_update(RoomScreen* r, float dt_sec, uint32_t pressed) {
  room_sure_update(&r->sure, dt_sec);
  room_follow(r, dt_sec);
  hear(r);
  tell_returned(r, dt_sec);
  r->result_in -= dt_sec;
  place(r);
  pressed &= ~(uint32_t)(OTPV_BTN_L | OTPV_BTN_R);  // they turn pages, and nothing here has a second one
  return act(r, listens(r) ? plates_input(&r->ui, pressed) : PLATE_NOTHING);
}

RoomWish room_screen_tap(RoomScreen* r, int x, int y) { return act(r, listens(r) ? plates_tap(&r->ui, x, y) : PLATE_NOTHING); }

unsigned room_screen_sounds(RoomScreen* r) {
  const unsigned sounds = r->sounds;
  r->sounds = 0;
  return sounds;
}

void room_screen_open(RoomScreen* r, int visit) {
  if (visit) memset(r, 0, sizeof *r);
  r->up = 1;
  r->has_left = r->entering = r->stamps_open = r->heard = r->reviewing = 0;
  r->asked_for[0] = 0;
  r->wish = ROOM_WISH_NOTHING;
  r->returned_in = 0;
  memset(&r->sure, 0, sizeof r->sure);
  r->now = multi_look();
  if (visit) r->in_session = r->now->has_room;
  r->view = ROOM_VIEW_MENU;
  r->result_in = 0;  // the cover waits for it
  place(r);
}

void room_screen_close(RoomScreen* r) {
  if (r->busy) multi_leave();
  r->up = r->busy = 0;
  pictures_free();
  for (int i = 0; room_result_picture(i); ++i) skin_evict(room_result_picture(i));
  room_parts_free();
}

void room_screen_away(RoomScreen* r) {
  r->up = r->stamps_open = 0;
  for (int i = 0; i < OWN_PICTURES; ++i) skin_evict(PICTURES[i]);
}

// ---------------------------------------------------------------- drawing

static void two_lines(const Plates* ui, const char* key, const char* title, float size, float y, const char* under, float small, float below, float room) {
  const int i = plates_find(ui, key);
  if (i < 0) return;
  const float x = ui->plates[i].x, top = ui->plates[i].y - ui->plates[i].h / 2;
  plates_draw_one(ui, i);
  plate_label(title, size, x, top + y, room, 1, 0);
  plate_label(under, small, x, top + below, room, 1, 0);
}

static void draw_lobby(const RoomScreen* r) {
  const MultiRoom* room = &r->now->room;
  char under[128];
  if (!multi_is_host(r->now)) {
    room_line_draw(LINE_INFO, tr("等待房主开始…"));
    return;
  }
  const Lobby l = lobby_of(room);
  if (l.present < l.needed) snprintf(under, sizeof under, tr("还差 %d 人"), l.needed - l.present);
  else if (l.away > 0) snprintf(under, sizeof under, tr("还没回来的 %d 人会被移出房间"), l.away);
  else snprintf(under, sizeof under, tr("%d 人"), l.present);
  two_lines(&r->ui, "open", tr("公开房间"), 36, 54, tr("之后任何人都能加入，不能改回"), 22, 104, 380);
  two_lines(&r->ui, "start", tr("开始"), 48, 54, under, 24, 106, 420);
}

static void draw_room(const RoomScreen* r) {
  RoomMember who[MULTI_MEMBERS];
  char text[64];
  const MultiState* s = r->now;
  const MultiRoom* room = &s->room;
  const MultiMember* me = multi_me(s);
  const int slots = slots_of(room), n = room_members(r, s, who);
  plate_panel(960, 198, 1800, 116, WHITE);
  plate_icon(room->is_public ? "multi/open.png" : "multi/lock.png", 112, 196, 64, 64);
  snprintf(text, sizeof text, tr("房间 %s"), room->code);
  plate_label(text, 54, 160, 194, 0, 0, -1);
  // 190: up to the longest phase, which the English "Open to anyone" would run into in this face
  plate_label(room->is_public ? tr("公开") : tr("私人"), 28, 560, 200, 190, 0, -1);
  plate_label(room_phase_text(room->phase), 44, 1010, 194, 560, 0, 0);
  const int64_t left = multi_left_ms(s, grpc_now());
  if (left >= 0) {
    snprintf(text, sizeof text, "%lld", (long long)(left / 1000 + (left % 1000 > 0)));
    plate_icon("multi/clock.png", 1650, 196, 58, 58);
    plate_label(text, 56, 1700, 194, 0, 0, -1);
  }
  for (int i = 0; i < slots; ++i)
    room_card_draw(&r->ui, i < n ? &who[i] : NULL, room_card_phase(room->phase), room_card_x(slots, i), ROOM_CARD_Y, room_card_width(slots));
  if (r->stamps_open) {
    room_stamps_draw(&r->ui, STAMPS_IN_ROOM);
    return;
  }
  switch (room->phase) {
    case MULTI_LOBBY: draw_lobby(r); break;
    case MULTI_SONG_SELECT:
    case MULTI_SONG_DRAW:
    case MULTI_COURSE: room_line_draw(LINE_INFO, room_phase_text(room->phase)); break;
    case MULTI_LOADING:
      if (me && me->playing) { room_line_draw(LINE_INFO, room_phase_text(MULTI_LOADING)); break; }
      // fall through
    case MULTI_PLAYING: room_line_draw(LINE_INFO, tr("本局正在进行，请等待结束。")); break;
    default: room_line_draw(LINE_INFO, tr("即将回到大厅…")); break;
  }
}

static const struct { const char *key, *icon, *title, *info0, *info1; } BOARD[] = {
    {"quick", "multi/open.png", N_("自由房间"), N_("加入正在等人的房间，"), N_("或者开一个谁都能进的房间")},
    {"create", "multi/lock.png", N_("私人房间"), N_("创建房间，把房间号"), N_("告诉朋友")},
    {"join", "multi/mark.png", NC_("room menu", "输入房间号"), N_("用 5 位房间号"), N_("加入朋友的房间")}};
#define BOARDS ((int)(sizeof BOARD / sizeof *BOARD))
// Of the menu and of the room's own view, whatever it is at by then. The names in it are not known yet: their cards wait.
static void room_ahead(void) {
  static const char DIGITS[] = "0123456789,★";
  static const char* const LINES[] = {N_("等待房主开始…"), N_("本局正在进行，请等待结束。"), N_("即将回到大厅…")};
  static const char* const NOTES[] = {N_("还差 %d 人"), N_("还没回来的 %d 人会被移出房间"), N_("%d 人")};
  char text[128];
  snprintf(text, sizeof text, tr("房间 %s"), DIGITS);
  plate_label_ready(text, 54, 0, 1);
  plate_label_ready(DIGITS, 56, 0, 1);
  plate_label_ready(tr("公开"), 28, 190, 1);
  plate_label_ready(tr("私人"), 28, 190, 1);
  for (int phase = MULTI_LOBBY; phase <= MULTI_RESULT; ++phase) {
    plate_label_ready(room_phase_text(phase), 44, 560, 1);
    if (phase > MULTI_LOBBY && phase < MULTI_PLAYING) room_line_ready(LINE_INFO, room_phase_text(phase));
  }
  for (size_t i = 0; i < sizeof LINES / sizeof *LINES; ++i) room_line_ready(LINE_INFO, tr(LINES[i]));
  plate_label_ready(tr("公开房间"), 36, 380, 0);
  plate_label_ready(tr("之后任何人都能加入，不能改回"), 22, 380, 0);
  plate_label_ready(tr("开始"), 48, 420, 0);
  for (size_t i = 0; i < sizeof NOTES / sizeof *NOTES; ++i) {
    snprintf(text, sizeof text, tr(NOTES[i]), 5);
    plate_label_ready(text, 24, 420, 0);
  }
  plate_label_ready(DIGITS, 24, 0, 0);
  plate_label_ready(tr("贴图"), 36, 264, 0);
  plate_label_ready(tr("上一局结果"), 34, 304, 0);
  plate_label_ready(tr("退出房间"), 36, 264, 0);
  plate_label_ready(tr("空位"), 30, room_card_width(MULTI_MEMBERS) - 40, 1);
  for (int i = 0; i < BOARDS; ++i) plates_board_ready(trc(BOARD[i].title), tr(BOARD[i].info0), tr(BOARD[i].info1));
  plate_label_ready(TRC("board", "返回"), 38, 264, 0);
  plate_label_ready("X", 38, 0, 0);
  plate_label_ready(tr("贴图（△）"), 30, ROOM_ROSTER_WIDTH - 36, 0);  // beside song select, which comes next
  const float card = room_card_width(5);  // the site's rooms are of five
  plate_label_ready(TRC("room", "掉线"), 26, card - 130, 0);
  plate_label_ready(TRC("room", "结算中"), 26, card - 100, 0);
  plate_label_ready(tr("本局不参加"), 26, card - 40, 0);
  plate_label_ready(DIGITS, 32, 0, 0);
  plate_label_ready(DIGITS, 58 * 0.44f, 0, 1);
  room_line_ready(LINE_TOAST, TRC("room", "再按一次退出房间。"));
  room_line_ready(LINE_TOAST, tr("再按一次公开房间，之后不能改回。"));
  room_line_ready(LINE_TOAST, tr("连接中断，正在重连…"));
  room_line_ready(LINE_TOAST, tr("已重新连上房间。"));
  room_line_ready(LINE_MESSAGE, tr("连接中…"));
  plate_label_ready(tr("连接中…"), 34, 1100, 1);
  room_line_ready(LINE_TOAST, tr("房间号是 5 位数字。"));
}

void room_screen_draw(const RoomScreen* r) {
  static unsigned frames;
  // Again now and then: at the first time not all may have been taken, and what stays unused goes with its sheet.
  text_only_asked(1);
  if (++frames % 16 == 0) room_ahead();
  if (frames % 16 == 8) room_stamps_ahead();
  text_only_asked(0);
  Hint hints[HINTS_MAX] = {{HINT_DPAD, HINT_STICK, tr("选择"), 0}, {HINT_CIRCLE, HINT_NONE, tr("确定"), 0}, {HINT_CROSS, HINT_NONE, tr("返回"), 0}};
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, PLATE_INK);
  sel_tex("multi/room_bg.png", 0, 0, 1920, 1080, WHITE);
  plate_icon("multi/mark.png", 92, 76, 104, 104);
  plate_label(tr("联机演奏"), 58, 160, 74, 0, 0, -1);
  hints_line(hints, 3, 960, 1048, WHITE, 1);
  if (r->view == ROOM_VIEW_MENU) {
    for (int i = 0; i < BOARDS; ++i) plates_draw_board(&r->ui, BOARD[i].key, BOARD[i].icon, trc(BOARD[i].title), tr(BOARD[i].info0), tr(BOARD[i].info1));
    room_line_draw(LINE_MESSAGE, r->message);
  } else if (r->view == ROOM_VIEW_CODE) {
    code_pad_draw(&r->pad, &r->ui, TRC("room", "输入房间号"));
    plate_label(r->message, 34, 960, 968, 1100, 0, 0);
  } else if (r->view == ROOM_VIEW_RESULT) {
    room_result_draw(r);
  } else {
    draw_room(r);
  }
  plates_draw(&r->ui);
  room_line_draw(LINE_TOAST, room_toast_text(&r->toast));
}

void room_screen_draw_ahead(const RoomScreen* r, int part) {
  static Plates ui;
  if (part == 0 && r->view == ROOM_VIEW_MENU) {
    plates_begin(&ui);
    code_pad_place(&ui, 1);
    plates_ready(&ui);
    plate_label_ready(TRC("room", "输入房间号"), 44, 700, 1);
    plate_label_ready("0123456789", 72, 0, 0);
  } else if (part == 0) {
    room_result_ahead(r->now);
  } else if (part == 1) {
    room_ahead();
  } else {
    room_stamps_ahead();
  }
}

#endif  // OTPV_ROOMS
