#include "room_play.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "grpc_line.h"
#include "lang.h"
#include "pictures.h"
#include "text.h"

#define STATUS_SEC 0.2f  // MultiMode.StatusSeconds

static const char* const PICTURES[] = {"multi/panel.png", "multi/plate.png", "multi/focus.png", "multi/inset.png", "multi/disc.png",
                                       "multi/bar.png", "multi/check.png", "multi/wait.png", "multi/offline.png"};
const char* room_play_picture(int i) { return i >= 0 && i < (int)(sizeof PICTURES / sizeof *PICTURES) ? PICTURES[i] : NULL; }

// ---------------------------------------------------------------- the round

int room_play_due(const RoomScreen* r) { return room_call(r->now) == ROOM_CALL_LOAD && r->launched_round != r->now->room.round; }

static void show_players(RoomPlay* p, const RoomScreen* r);
int room_play_begin(RoomPlay* p, RoomScreen* r, const OtpvSongEntry* song, const char* code) {
  const MultiState* s = r->now;
  r->launched_round = s->room.round;
  const int course = multi_me(s)->course;
  int slot = -1;
  for (int i = 0; song && i < song->num_courses && slot < 0; ++i)
    if (song->courses[i].course_id == course) slot = i;
  if (slot < 0) {
    if (song) code = "COURSE_MISSING";
    multi_loaded(0, code);
    room_say_error(r, code);
    return 0;
  }
  memset(p, 0, sizeof *p);
  p->round = s->room.round;
  p->song = *song;
  p->song.search = NULL;  // the library's, or the session's
  memset(p->song.names, 0, sizeof p->song.names);
  p->slot = slot;
  p->over_room = r->up;
  r->up = 0;
  show_players(p, r);  // their names are made while the song loads
  return 1;
}

void room_play_failed(RoomPlay* p, const char* code) {
  if (p->said_loaded) return;
  p->said_loaded = 1;
  multi_loaded(0, code);
}

void room_play_end(RoomPlay* p) { p->round = 0; }

static int same(const MultiPlay* a, const MultiPlay* b) {  // the music's time alone is no news
  return a->score == b->score && a->combo == b->combo && a->good == b->good && a->ok == b->ok && a->bad == b->bad && a->drumroll == b->drumroll && a->gauge == b->gauge;
}

// SoulGaugeRules.ForChart, 8000 for a course the room's song does not have.
static int clear_points(const MultiSong* song, int course) {
  for (int i = 0; i < song->course_count; ++i) {
    if (song->courses[i].course != course) continue;
    return song->courses[i].level <= 0 || course >= 3 ? 8000 : course == 0 ? 6000 : 7000;
  }
  return 8000;
}

// ShowPlayers. Another round's room, and one that does not say who plays, change nothing.
static void show_players(RoomPlay* p, const RoomScreen* r) {
  const MultiState* s = r->now;
  const MultiRoom* room = &s->room;
  int playing = 0;
  if (!s->has_room || room->round != p->round) return;
  for (int i = 0; i < room->member_count; ++i) playing += room->members[i].playing != 0;
  if (playing && (p->rooms != s->rooms || !p->card_count)) {
    p->rooms = s->rooms;
    p->card_count = 0;
    for (int i = 0; i < room->member_count; ++i) {
      const MultiMember* m = &room->members[i];
      if (!m->playing) continue;
      int at = p->card_count++;
      for (; at > 0 && p->cards[at - 1].slot > m->slot; --at) p->cards[at] = p->cards[at - 1];
      RoundCard* c = &p->cards[at];
      memset(c, 0, sizeof *c);
      snprintf(c->id, sizeof c->id, "%s", m->id);
      snprintf(c->name, sizeof c->name, "%s", m->name);
      snprintf(c->avatar, sizeof c->avatar, "%s", m->avatar);
      c->slot = m->slot;
      c->mine = !strcmp(m->id, s->me);
      c->loaded = m->loaded;
      c->clear_points = clear_points(&room->song, m->course);
    }
  }
  for (int i = 0; i < p->card_count; ++i)
    if (!p->cards[i].picture[0]) room_face(r, p->cards[i].avatar, p->cards[i].picture, sizeof p->cards[i].picture);
}

void room_play_update(RoomPlay* p, const RoomScreen* r, const MultiPlay* now, int cleared, int begun, float dt_sec) {
  const MultiState* s = r->now;
  const MultiMember* me = multi_me(s);
  room_sure_update(&p->leave, dt_sec);
  p->quiet += dt_sec;
  p->now = *now;
  p->cleared = cleared;
  show_players(p, r);
  if (!s->connected) {
    p->was_cut = 1;
    return;
  }
  if (p->was_cut && me && s->room.round == p->round && me->playing) {
    // Upstream's session loses what is said meanwhile, and the others then wait for this player until the time is up.
    p->was_cut = 0;
    if (p->waiting && !me->loaded) multi_loaded(1, "");
    if (p->said_finish && !me->finished && s->room.phase == MULTI_PLAYING) multi_finish(&p->told, p->cleared);
  }
  if (!begun || p->said_finish || p->quiet < STATUS_SEC || (p->has_told && same(now, &p->told)) || !multi_send_status(now)) return;
  p->told = *now;
  p->has_told = 1;
  p->quiet = 0;
}

int room_play_leave(RoomPlay* p, RoomScreen* r) {
  if (!room_sure(&p->leave, &r->toast, "leave", TRC("play", "再按一次退出房间。"))) return 0;
  multi_leave();
  p->off = 1;
  return 1;
}

RoundStart room_play_wait(RoomPlay* p, RoomScreen* r, int leave_pressed) {
  const MultiState* s = r->now;
  const MultiMember* me = multi_me(s);
  const int mine = me && me->playing && s->room.round == p->round;
  if (!p->said_loaded) {
    p->said_loaded = p->waiting = 1;
    multi_loaded(1, "");
  }
  if (mine && (s->started_round == p->round || s->room.phase == MULTI_PLAYING)) {
    p->waiting = 0;
    return ROUND_BEGINS;
  }
  if (mine && s->room.phase == MULTI_LOADING && !(leave_pressed && room_play_leave(p, r))) return ROUND_WAITS;
  p->waiting = 0;
  p->off = 1;
  return ROUND_IS_OFF;
}

void room_play_finish(RoomPlay* p) {
  if (p->said_finish) return;
  p->said_finish = 1;
  p->told = p->now;
  multi_finish(&p->told, p->cleared);
}

// ---------------------------------------------------------------- the scoreboard

#define CARD_W 172.0f
#define CARD_H 204.0f
#define CARD_GAP 10.0f
#define CARDS_X 980.0f
#define CARDS_TOP 12.0f

uint32_t room_rank_color(int rank) {
  return rank == 1 ? OTPV_RGB(255, 212, 51) : rank == 2 ? OTPV_RGB(209, 219, 235) : rank == 3 ? OTPV_RGB(237, 158, 97) : WHITE;
}

int room_play_on_leave(int x, int y) { return x < 108 && y < 72; }  // as far as the pause button's circle reaches, and into the corner

typedef struct {
  float left;  // of the card
  int score, combo, rank;
  float filled;
  uint32_t gauge;
  const char* mark;
} Standing;

static const MultiStatus* status_of(const MultiState* s, const char* id) {
  for (int i = 0; i < s->status_count; ++i)
    if (!strcmp(s->statuses[i].id, id)) return &s->statuses[i];
  return NULL;
}

static float cards_width(const RoomPlay* p) { return (float)p->card_count * (CARD_W + CARD_GAP) - CARD_GAP; }
// MultiHudView has them around the middle whatever is there: five lie on the judge counter's numbers.
static float cards_left(const RoomPlay* p, float from) { return fmaxf(from, CARDS_X - cards_width(p) / 2); }
float room_play_cards_end(const RoomPlay* p, float from) { return cards_left(p, from) + cards_width(p); }

// MultiHudView.Show: the player's own is newer here than what the room has sent back.
static void stand(const RoomPlay* p, const MultiState* s, float from, Standing out[MULTI_MEMBERS]) {
  for (int i = 0; i < p->card_count; ++i) {
    const RoundCard* c = &p->cards[i];
    const MultiStatus* sent = status_of(s, c->id);
    const MultiPlay* play = c->mine ? &p->now : sent ? &sent->play : NULL;
    const int connected = c->mine || !sent || sent->connected, gauge = play ? play->gauge : 0;
    Standing* o = &out[i];
    o->left = cards_left(p, from) + (float)i * (CARD_W + CARD_GAP);
    o->score = play ? play->score : 0;
    o->combo = play ? play->combo : 0;
    o->filled = fmaxf(0, fminf(1, (float)gauge / 10000));
    o->gauge = (c->mine ? p->cleared : gauge >= c->clear_points) ? OTPV_RGB(255, 217, 51) : OTPV_RGB(255, 92, 77);
    o->mark = !connected ? "multi/offline.png" : p->waiting && !c->loaded ? "multi/wait.png" : p->waiting || (sent && sent->finished) ? "multi/check.png" : NULL;
  }
  for (int i = 0; i < p->card_count; ++i) {
    out[i].rank = 1;  // equal scores share a place
    for (int k = 0; k < p->card_count; ++k) out[i].rank += out[k].score > out[i].score;
  }
}

static void bar(float left, float y, float w, float h, uint32_t color) {
  static const SliceBorder ENDS = {12, 0, 12, 0};  // bar.png.meta
  sel_sliced("multi/bar.png", left, y - h / 2, w, h, ENDS, 32, 24, color);
}

#define CARD_NAME 22.0f
#define CARD_NAME_W (CARD_W - 44)
// Layer by layer and not card by card, which would change the picture with every part.
static void draw_cards(const RoomPlay* p, const MultiState* s, float from) {
  Standing all[MULTI_MEMBERS];
  GfxTexture* photos[MULTI_MEMBERS];
  char text[64];
  const int n = p->card_count;
  const float mid = CARD_W / 2;
  stand(p, s, from, all);
  for (int i = 0; i < n; ++i) plate_panel(all[i].left + mid, CARDS_TOP + CARD_H / 2, CARD_W, CARD_H, WHITE);
  for (int i = 0; i < n; ++i) {
    photos[i] = p->cards[i].picture[0] ? pictures_get(p->cards[i].picture, (int)DSW(CARD_H), PICTURE_CARD) : NULL;
    if (photos[i])
      gfx_texture_draw(photos[i], DSX(all[i].left + 6), DSY(CARDS_TOP + 6), PICTURE_CARD_W, PICTURE_CARD_H, WHITE);
  }
  for (int i = 0; i < n; ++i)
    if (photos[i]) plate_inset(all[i].left + mid, CARDS_TOP + CARD_H / 2, CARD_W - 12, CARD_H - 12, OTPV_RGBA(13, 8, 31, 128));
  for (int i = 0; i < n; ++i) {
    bar(all[i].left + 28, CARDS_TOP + 34, CARD_W - 28, 34, plate_slot_color(p->cards[i].slot));
    bar(all[i].left + 16, CARDS_TOP + 170, CARD_W - 32, 18, OTPV_RGBA(0, 0, 0, 179));
    if (all[i].filled > 0.01f) bar(all[i].left + 19, CARDS_TOP + 170, (CARD_W - 38) * all[i].filled, 12, all[i].gauge);
  }
  for (int i = 0; i < n; ++i) sel_tex("multi/disc.png", all[i].left + 2, CARDS_TOP + 9, 50, 50, room_rank_color(all[i].rank));
  for (int i = 0; i < n; ++i) {
    const float x = all[i].left + mid;
    plate_label_in(plate_name(p->cards[i].name), CARD_NAME, x + 14, CARDS_TOP + 34, CARD_NAME_W, WHITE, 1, 0);
    snprintf(text, sizeof text, "%d", all[i].rank);
    plate_label_in(text, 28, all[i].left + 27, CARDS_TOP + 33, 0, OTPV_RGB(0, 0, 0), 0, 0);
    // No digit is made anew for each place it comes to, nor for each width a score is squeezed to.
    room_number(all[i].score, text, sizeof text);
    text_moving(sel_text_width(36, text) > CARD_W - 20 ? 2 : 1);
    plate_label_in(text, 36, x, CARDS_TOP + 92, CARD_W - 20, WHITE, 1, 0);
    text_moving(1);
    if (all[i].combo >= 10) {
      snprintf(text, sizeof text, tr("%d 连击"), all[i].combo);
      plate_label_in(text, 22, x, CARDS_TOP + 134, 0, WHITE, 1, 0);
    }
    text_moving(0);
  }
  for (int i = 0; i < n; ++i)
    if (all[i].mark) plate_icon(all[i].mark, all[i].left + CARD_W - 22, CARDS_TOP + 134, 40, 40);
  for (int i = 0; i < n; ++i)
    if (p->cards[i].mine) sel_nineslice("multi/focus.png", all[i].left - 14, CARDS_TOP - 14, CARD_W + 28, CARD_H + 28, 44, 120, 120, WHITE);
}

// Every second it is another text: its characters are made for any place, or it would be gone until they are there.
static void draw_waiting(int left_sec) {
  char text[256];
  int n = snprintf(text, sizeof text, "%s", TRC("play", "等待其他玩家…"));
  if (left_sec >= 0 && n < (int)sizeof text) {
    n += snprintf(text + n, sizeof text - (size_t)n, "　");
    if (n < (int)sizeof text) snprintf(text + n, sizeof text - (size_t)n, tr("剩余 %d 秒"), left_sec);
  }
  plate_panel(960, 660, 980, 110, WHITE);
  text_moving(1);
  plate_label_in(text, 44, 960, 660, 920, WHITE, 1, 0);
  text_moving(0);
}

void room_play_draw(const RoomPlay* p, const RoomScreen* r, float from) {
  draw_cards(p, r->now, from);
  plate_plate(54, 26, 80, 48, PLATE_ROSE);
  plate_label_in(TRC("play", "退出"), 22, 54, 26, 54, OTPV_RGB(0, 0, 0), 0, 0);  // 68 there, where "Leave" ends on the black rim
  if (!p->waiting) return;
  const int64_t left = multi_left_ms(r->now, grpc_now());
  draw_waiting(left < 0 ? -1 : (int)((left + 999) / 1000));
}

void room_play_draw_ahead(const RoomPlay* p) {
  char text[64];
  for (int i = 0; i < p->card_count; ++i) plate_label_ahead(plate_name(p->cards[i].name), CARD_NAME, CARD_NAME_W, 1);
  draw_waiting(1234567890);
  text_moving(1);
  plate_label_in("0123456789,", 36, 960, 540, 0, WHITE, 1, 0);
  text_moving(2);  // in the sizes that a longer score is squeezed to
  for (float size = 36; size > 20; size *= 0.84f) plate_label_in("0123456789,", size, 960, 540, 0, WHITE, 1, 0);
  text_moving(1);
  snprintf(text, sizeof text, tr("%d 连击"), 1234567890);
  plate_label_in(text, 22, 960, 540, 0, WHITE, 1, 0);
  text_moving(0);
  room_line_ahead(LINE_TOAST, TRC("play", "再按一次退出房间。"));
  room_line_ahead(LINE_TOAST, tr("连接中断，正在重连…"));
  room_line_ahead(LINE_TOAST, tr("已重新连上房间。"));
}

#endif  // OTPV_ROOMS
