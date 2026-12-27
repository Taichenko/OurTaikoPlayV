#include "room_select.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "game_parts.h"
#include "grpc_line.h"
#include "lang.h"
#include "online.h"
#include "pictures.h"
#include "site_rooms.h"
#include "skin.h"
#include "text.h"

// SongSelectManager.Multi.cs, and MultiDirector.UrgentSeconds
#define ROLL_MS 2600.0
#define ROLL_BOARDS 10
#define UNPICK_SEC 5.0f
#define URGENT_SEC 5

static const MultiRoom* room_of(const OtpvGame* g) { return &g->room.now->room; }
static int choosing(int phase) { return phase == MULTI_SONG_SELECT || phase == MULTI_SONG_DRAW || phase == MULTI_COURSE; }
static int settled(const RoomSelect* s) { return s->drawing && s->roll_done >= s->roll_steps; }

// While the members are beside the wheel; the draw has it to itself, and the search reaches under them.
static int roster_up(const OtpvGame* g) {
  const RoomSelect* s = &g->room_select;
  return s->on && g->cover != 1 && g->room.now->has_room && !s->drawing && !g->search.open &&
         (room_of(g)->phase == MULTI_SONG_SELECT || room_of(g)->phase == MULTI_COURSE);
}

// CanUnpickForRoom
static int can_unpick(const OtpvGame* g) {
  const RoomSelect* s = &g->room_select;
  return s->on && s->waiting && !s->courses && !s->drawing && !s->stamps_open && !g->cover && g->select_phase == 1 &&
         g->room.now->has_room && room_of(g)->phase == MULTI_SONG_SELECT;
}

int room_select_blocks(const OtpvGame* g) {
  const RoomSelect* s = &g->room_select;
  if (!s->on) return 0;
  if (in_round(g) || s->waiting || s->drawing || s->stamps_open || g->room.now->status == MULTI_LEAVING) return 1;
  // The room has gone on, and what it is at is still to be shown.
  return !g->room.now->has_room || (!s->courses && room_of(g)->phase != MULTI_SONG_SELECT);
}

// ---------------------------------------------------------------- the wheel, as the room has it

void close_select_panels(OtpvGame* g) {
  if (g->search.open && g->search.typing) emit(g, OTPV_ACT_TYPE_OVER, NULL, 0, NULL, 0, 0, 0, 0);
  g->search.open = 0;
  g->seats[0].option_open = g->seats[0].option_closing = 0;
  g->room_select.stamps_open = 0;
  g->select_drawing = 0;
  g->pointer.down = 0;
}

static void hold(OtpvGame* g) {
  close_select_panels(g);
  if (g->select_phase == 1) wheel_swipe_stop(&g->wheel, g->sel_ms);
  g->room_select.waiting = 1;
}

// Boards of songs alone. The library is under them again with the next wheel_load, also after a search.
static void show_songs(OtpvGame* g, const int* songs, int count) {
  close_select_panels(g);
  if (g->searching) {
    g->searching = 0;
    show_library(g);
    g->wheel.reopen = g->search_home;
  }
  g->select_phase = 1;
  wheel_show_songs(&g->wheel, songs, count, g->sel_ms);
  g->preview_of = g->titled = g->best_song = g->jacket_song = g->jacket_shown = -1;
}

int room_song(OtpvGame* g, const char** code) {
  const MultiState* now = g->room.now;
  const OtpvSongEntry* song = multi_song(now, g->songs, g->song_count, code);
  if (!song) return -1;
  if (!now->has_song) return (int)(song - g->songs);
  const OtpvSongEntry* listed = rooms_listed(g->songs, g->song_count, now->room.song.source, now->room.song.chart);
  OtpvSongEntry* own = &g->songs[g->song_count];
  *own = *song;
  if (listed) own->genre_frame = listed->genre_frame;
  for (int i = 0; listed && i < own->num_courses; ++i)
    for (int k = 0; k < listed->num_courses; ++k) {
      const OtpvCourseInfo* from = &listed->courses[k];
      OtpvCourseInfo* to = &own->courses[i];
      if (from->course_id != to->course_id) continue;
      to->best_score = from->best_score, to->best_crown = from->best_crown, to->best_rank = from->best_rank;
      to->has_counts = from->has_counts;
      memcpy(to->best_counts, from->best_counts, sizeof to->best_counts);
    }
  return g->song_count;
}

static void settle_draw(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  sfx(g, OTPV_ACT_SFX_OK);
  if (s->reveal < 0) return;
  wheel_reveal(&g->wheel, s->reveal, g->sel_ms);
  g->titled = -1;
}

// MultiDirector.ShowDraw, SongSelectManager.ShowRoomDraw. The room has drawn already: the roll tells it.
static void show_draw(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  const MultiRoom* room = room_of(g);
  const char* code;
  int songs[ROOM_PICKS], count = 0, winner = -1;
  RoomMember who[MULTI_MEMBERS];
  const int members = room_members(&g->room, g->room.now, who), drawn = room_song(g, &code);
  hold(g);
  if (drawn < 0 || !members) return;  // the course's turn says why
  for (int i = 0; i < members && count < ROOM_PICKS; ++i) {
    const MultiMember* m = multi_find(g->room.now, who[i].id);
    RoomPick* pick = &s->picks[count];
    memset(pick, 0, sizeof *pick);
    snprintf(pick->id, sizeof pick->id, "%s", m->id);
    snprintf(pick->name, sizeof pick->name, "%s", m->name);
    pick->slot = m->slot;
    songs[count] = -1;
    if (!strcmp(m->id, room->picked_by)) {
      songs[count] = drawn;
      winner = count;
    } else if (m->picked_chart[0]) {
      const OtpvSongEntry* song = rooms_listed(g->songs, g->song_count, m->picked_source, m->picked_chart);
      if (song) songs[count] = (int)(song - g->songs);
      else pick->unknown = 1;
    }
    ++count;
  }
  s->reveal = winner < 0 ? drawn : -1;
  if (winner < 0) winner = abs(room->round) % count;
  s->drawing = 1;
  s->courses = 0;
  s->roll_steps = count < 2 ? 0 : (ROLL_BOARDS + count - 1) / count * count + winner;
  s->roll_done = 0;
  s->roll_from = -1;
  show_songs(g, songs, count);
  if (!s->roll_steps) settle_draw(g);
}

// TickDraw: the boards that should have passed by now do, one a frame.
static void roll(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  if (!s->drawing || settled(s)) return;
  if (s->roll_from < 0) s->roll_from = g->sel_ms;
  const double u = fmin(1, (g->sel_ms - s->roll_from) / ROLL_MS);
  const int due = u >= 1 ? s->roll_steps : (int)floor(s->roll_steps * (1 - (1 - u) * (1 - u) * (1 - u)));
  if (due <= s->roll_done) return;
  ++s->roll_done;
  sfx(g, OTPV_ACT_SFX_MOVE);
  wheel_navigate(&g->wheel, 1, g->sel_ms);
  if (settled(s)) settle_draw(g);
}

// ShowRoomSong: the drawn song alone, its courses open on the one the room has for this player.
static void show_courses(OtpvGame* g, const MultiMember* me) {
  RoomSelect* s = &g->room_select;
  const char* code;
  const int song = room_song(g, &code);
  if (song < 0) {  // nor will its play begin: the room hears of it when it loads
    char text[256];
    room_error_text(code, text, sizeof text);
    room_toast_say(&g->room.toast, text);
    s->waiting = 1;
    return;
  }
  s->waiting = s->drawing = 0;
  s->courses = 1;
  show_songs(g, &song, 1);
  if (me->course >= 0) g->seats[0].last_course = me->course;
  enter_courses(g);
  g->seats[0].auto_play = 0;
}

// ---------------------------------------------------------------- what the room does

static void begin(OtpvGame* g, int song) {
  RoomSelect* s = &g->room_select;
  const int opened = s->opened;
  memset(s, 0, sizeof *s);
  s->on = 1;
  s->opened = opened;
  s->round = room_of(g)->round;
  s->draw_round = s->course_round = s->reveal = -1;
  s->notices = g->room.notices;
  enter_select(g, song);
  g->seats[0].auto_play = 0;  // a round is played by hand
}

// Where the song of the last round is in the lists by now.
static int last_song(OtpvGame* g) {
  const int listed = g->sel_song < g->song_count;
  const OtpvSongEntry last = g->songs[g->sel_song];
  renew_lists(g);
  if (listed) return g->sel_song;
  for (int i = g->local_songs; i < g->song_count; ++i)
    if (last.server && g->songs[i].server == last.server && !strcmp(g->songs[i].online_id, last.online_id)) return i;
  return -1;
}

void room_select_enter(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  s->on = 1;  // for show_library
  room_screen_away(&g->room);
  if (!s->opened) {  // OpenSongSelect
    take_online_library(g);
    g->searching = 0;
    wheel_reset(&g->wheel, g->songs, g->folders, g->folder_count);
    show_library(g);
    g->sel_song = 0;
    s->opened = 1;
    begin(g, -1);
  } else {
    begin(g, last_song(g));
  }
}

void room_select_leave(OtpvGame* g) {
  close_select_panels(g);
  g->room_select.on = g->room.tells_stamps = 0;
  g->select_phase = 1;
  pictures_free();
  skin_evict("song_select/");
  skin_evict("select");  // select/ and select_nijiiro/
}

// The room does not have what this player chose: its newest word is later than whatever may have been lost or refused.
static void take_back(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  s->waiting = 0;
  if (s->courses) g->select_phase = 2;
}

// Whether what was said last is known to have come to nothing, if the room does not show it.
static int doubt_over(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  const MultiState* now = g->room.now;
  if (now->status != MULTI_IN_ROOM || !now->connected) {
    s->doubt = 1;
    s->doubted = now->rooms;
  } else if (s->notices != g->room.notices) {  // it may be of something else: a pick that did arrive is held again
    s->notices = g->room.notices;
    return 1;
  } else if (s->doubt && now->rooms != s->doubted) {
    s->doubt = 0;
    return 1;
  }
  return 0;
}

// MultiDirector.Update and FollowRoom
static void follow(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  const MultiMember* me = multi_me(g->room.now);
  const MultiRoom* room = room_of(g);
  const int over = doubt_over(g), next = s->round != room->round;
  if (in_round(g) || room_play_due(&g->room)) {  // the play begins from here (TryLaunch)
    close_select_panels(g);
    return;
  }
  if (!me || !choosing(room->phase)) {
    close_select_panels(g);
    switch_scene(g, OTPV_SCREEN_ROOM);
    return;
  }
  s->round = room->round;
  if (room->phase == MULTI_SONG_SELECT) {
    if (s->drawing || s->courses) {  // another round, of which nothing was heard in between
      begin(g, last_song(g));
    } else if (!me->picked) {
      s->unpicking = 0;
      if (s->waiting && (over || next)) take_back(g);
    } else if (!s->waiting && s->unpicking <= 0) {
      hold(g);
    }
  } else if (!room->has_song) {
    return;
  } else if (room->phase == MULTI_SONG_DRAW) {
    if (s->draw_round == room->round) return;
    s->draw_round = room->round;
    show_draw(g);
  } else if (s->course_round != room->round) {
    if (s->drawing && !settled(s)) return;  // it is seen out
    s->course_round = room->round;
    show_courses(g, me);
  } else if (me->ready) {
    if (!s->waiting && g->select_phase != 3) hold(g);
  } else if (s->waiting && s->courses && over) {
    take_back(g);
  }
}

// ---------------------------------------------------------------- what the player does

void room_select_ask_leave(OtpvGame* g) {
  if (room_sure(&g->room.sure, &g->room.toast, "leave", TRC("room", "再按一次退出房间。"))) multi_leave();
}

static void unpick(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  if (!can_unpick(g) || !multi_unpick_song()) return;
  for (int side = 0; side < 2; ++side) {  // the button that did it is still down: it does not move the wheel as well
    g->select_repeat[side].stage = 2;
    g->select_repeat[side].fired_at = INFINITY;
  }
  s->waiting = 0;
  s->unpicking = UNPICK_SEC;
  sfx(g, OTPV_ACT_SFX_MOVE);
}

int room_select_confirm(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  const WheelBoard* b = wheel_focus(&g->wheel);
  if (!s->on) return 0;
  if (b->kind == WHEEL_BACK && b->folder < 0 && !g->searching) {
    room_select_ask_leave(g);
  } else if (b->kind == WHEEL_SONG || b->kind == WHEEL_RANDOM) {
    const OtpvSongEntry* song = b->kind == WHEEL_SONG ? &g->songs[b->song] : NULL;
    const int last = g->seats[0].last_course;
    if (song && (!rooms_source_of(song->server)[0] || !song->online_id[0])) {  // CanShare
      room_toast_say(&g->room.toast, tr("房间里只能选在线服务器上的歌曲。"));
    } else if (multi_pick_song(song, last < 0 ? 3 : last)) {  // PreferredCourse
      hold(g);
      s->unpicking = 0;
    }
  } else {
    return 0;
  }
  return 1;
}

// DecideForRoom
void room_select_decided(OtpvGame* g) {
  RoomSelect* s = &g->room_select;
  g->select_phase = 2;
  if (g->cover || !s->courses || !g->room.now->has_room || room_of(g)->phase != MULTI_COURSE) return;
  s->waiting = multi_pick_course(g->seats[0].diff_focus) && multi_set_ready(1);
}

static void place(OtpvGame* g) {
  Plates* ui = &g->room_select.ui;
  const int stamps = g->room_select.stamps_open;
  plates_begin(ui);
  ui->by_place = 1;
  if (stamps) {
    room_stamps_place(ui, STAMPS_OVER_SCREEN);
  } else {
    if (roster_up(g)) room_roster_place(ui, 1);
    if (can_unpick(g)) {
      const int at = plates_button(ui, "unpick", ROOM_ROSTER_WIDTH, 96, room_roster_middle(1), ROOM_ROSTER_FOOT + 16 + 48, PLATE_PAPER, 1);
      if (at >= 0) ui->plates[at].part = 1;
    }
  }
  ui->hides_focus = !stamps;
  plates_settle(ui, stamps ? "stamps" : "", stamps ? "stamp:0" : "");
}

static void open_stamps(OtpvGame* g, int open) {
  g->room_select.stamps_open = open;
  place(g);
}

static void act_on(OtpvGame* g, PlateAct what) {
  if (what == PLATE_NOTHING) return;
  const char* key = plates_focused(&g->room_select.ui);
  const int stamp = room_stamp_pressed(key);
  if (what == PLATE_PRESSED && !strcmp(key, "unpick")) {
    unpick(g);
    place(g);
    return;
  }
  sfx(g, what == PLATE_PRESSED ? OTPV_ACT_SFX_OK : OTPV_ACT_SFX_MOVE);
  if (what == PLATE_BACK) {
    open_stamps(g, 0);
  } else if (what == PLATE_PRESSED) {
    if (stamp >= 0) multi_send_stamp(stamp);
    open_stamps(g, stamp == STAMP_NOT_ITS_KEY);
  }
}

// Whether × is a way out here, and not out of something that is open.
static int leaves(const OtpvGame* g) {
  const RoomSelect* s = &g->room_select;
  if (g->search.open || g->seats[0].option_open) return 0;
  return s->waiting || s->drawing || s->courses || room_select_blocks(g) || (!g->wheel.open_count && !g->searching);
}

uint32_t room_select_update(OtpvGame* g, float dt_sec, uint32_t pressed) {
  static const uint32_t KA = OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_L | OTPV_BTN_R;
  RoomSelect* s = &g->room_select;
  if (!s->on) return pressed;
  g->room.tells_stamps = !roster_up(g);
  room_sure_update(&g->room.sure, dt_sec);
  room_follow(&g->room, dt_sec);
  s->unpicking = fmaxf(0, s->unpicking - dt_sec);
  if (!g->cover) follow(g);
  roll(g);
  if (!roster_up(g)) s->stamps_open = 0;
  place(g);

  // The last seconds of a choice that the player has not made tick.
  const MultiMember* me = multi_me(g->room.now);
  const int64_t left = multi_left_ms(g->room.now, grpc_now());
  const int second = left > 0 && me && ((room_of(g)->phase == MULTI_SONG_SELECT && !me->picked) || (room_of(g)->phase == MULTI_COURSE && !me->ready))
                         ? (int)fmin(3600, (double)((left + 999) / 1000)) : 0;
  const int urgent = second > 0 && second <= URGENT_SEC && g->cover != 1 ? second : 0;
  if (urgent && urgent != s->ticked) sfx(g, OTPV_ACT_SFX_MOVE);
  s->ticked = urgent;

  if (g->cover || in_round(g)) return 0;
  pressed &= ~(uint32_t)OTPV_BTN_SELECT;  // AUTO
  if (s->stamps_open) {
    act_on(g, plates_input(&s->ui, plates_hold(&s->ui, pressed, g->menu_held, dt_sec) & ~(uint32_t)(OTPV_BTN_L | OTPV_BTN_R)));
    return 0;
  }
  if (g->search.open) return pressed;
  if ((pressed & OTPV_BTN_TRI) && roster_up(g) && !g->seats[0].option_open) {
    sfx(g, OTPV_ACT_SFX_OK);
    open_stamps(g, 1);
    return 0;
  }
  if ((pressed & OTPV_BTN_CROSS) && leaves(g)) {
    room_select_ask_leave(g);
    return 0;
  }
  if ((pressed & KA) && can_unpick(g)) {
    unpick(g);
    return 0;
  }
  return room_select_blocks(g) ? 0 : pressed;
}

int room_select_tap(OtpvGame* g, int x, int y) {
  RoomSelect* s = &g->room_select;
  if (!s->on) return 0;
  if (in_round(g)) return 1;
  if (g->search.open || g->seats[0].option_open) return 0;
  const PlateAct what = plates_tap(&s->ui, x, y);
  if (what == PLATE_PRESSED && !strcmp(plates_focused(&s->ui), "stamps")) {
    sfx(g, OTPV_ACT_SFX_OK);
    open_stamps(g, 1);
    return 1;
  }
  act_on(g, what);
  // Beside the rows is no wheel to touch, though its boards go on under them.
  return what != PLATE_NOTHING || room_select_blocks(g) ||
         (roster_up(g) && fabsf((float)x - room_roster_middle(1)) <= ROOM_ROSTER_WIDTH / 2 && y > 120 && y < ROOM_ROSTER_FOOT);
}

// ---------------------------------------------------------------- drawing

const RoomPick* room_select_pick(const OtpvGame* g, const WheelBoard* b) {
  return g->room_select.on && g->room_select.drawing && b->ordinal >= 0 && b->ordinal < ROOM_PICKS ? &g->room_select.picks[b->ordinal] : NULL;
}

#define PICK_DISC 84.0f
#define PICK_NAME 28.0f
#define PICK_NAME_W 300.0f
static int pick_ready(const char* name) { return plate_label_ahead(plate_name(name), PICK_NAME, PICK_NAME_W, 1) & plate_avatar_ahead(name, PICK_DISC); }

// SongSelectScene.ShowPick
void room_select_draw_pick(const OtpvGame* g, const WheelBoard* b) {
  const float DISC = PICK_DISC, x = (float)b->x - 396, y = (float)b->y;
  const RoomPick* pick = room_select_pick(g, b);
  if (!pick || !pick_ready(pick->name)) return;
  RoomMember who[MULTI_MEMBERS];
  const char* picture = "";
  const int n = room_members(&g->room, g->room.now, who);
  for (int i = 0; i < n; ++i)
    if (!strcmp(who[i].id, pick->id)) picture = who[i].picture;
  plate_avatar(pick->slot, pick->name, picture, DISC, x, y);
  plate_label(plate_name(pick->name), PICK_NAME, x + DISC / 2 + 12, y - DISC / 2 + 6, PICK_NAME_W, 0, -1);
}

const char* room_select_random_title(const OtpvGame* g, const WheelBoard* b) {
  const RoomPick* pick = room_select_pick(g, b);
  return pick && pick->unknown ? tr("？？？") : TRC("room", "随机");
}

const char* room_select_random_line(const WheelBoard* b) { return b->folder < 0 ? "" : tr("抽到哪首全看运气"); }

int room_select_hints(const OtpvGame* g, Hint out[HINTS_MAX]) {
  const RoomSelect* s = &g->room_select;
  const int options = g->seats[0].option_open && !g->seats[0].option_closing;
  int n = 0;
  if (g->search.open || s->stamps_open) return 0;
  if (!room_select_blocks(g) && !g->select_drawing) {
    const Hint* all = out;
    const int count = g->select_phase == 1 ? hints_wheel(g, out) : hints_courses(g, out);
    const int random = g->select_phase == 1 && wheel_focus(&g->wheel)->kind == WHEEL_RANDOM;
    for (int i = 0; i < count; ++i) {
      if (all[i].icon == HINT_SELECT || all[i].icon == HINT_CROSS) continue;
      out[n] = all[i];
      if (out[n].icon == HINT_CIRCLE && random) out[n].text = TRC("room", "随机");
      if (out[n].icon == HINT_CIRCLE && s->courses && !options && g->seats[0].diff_focus >= 0) out[n].text = tr("确定");
      ++n;
    }
    if (g->select_phase == 3) return 0;
  } else if (can_unpick(g)) {
    out[n++] = (Hint){HINT_LEFT_RIGHT, HINT_NONE, tr("取消选择"), 0};
  }
  if (roster_up(g) && !g->seats[0].option_open && n < HINTS_MAX) out[n++] = (Hint){HINT_TRIANGLE, HINT_NONE, tr("贴图"), 0};
  if (n < HINTS_MAX)
    out[n++] = (Hint){HINT_CROSS, HINT_NONE, options ? tr("关闭") : leaves(g) ? tr("退出房间") : g->searching && !g->wheel.open_count ? tr("退出搜索") : tr("返回"), 0};
  return n;
}

// DrawnBy
static void drawn_by(const MultiMember* who, char* out, size_t size) {
  if (who) snprintf(out, size, tr("%s 选的歌"), plate_name(who->name));
  else snprintf(out, size, "%s", tr("随机抽中的歌"));
}

static void draw_banner(const OtpvGame* g) {
  const RoomSelect* s = &g->room_select;
  const MultiRoom* room = room_of(g);
  const MultiMember* me = multi_me(g->room.now);
  char number[64], phase[160], left[64] = "", text[320];
  const int owes = me && ((room->phase == MULTI_SONG_SELECT && !me->picked) || (room->phase == MULTI_COURSE && !me->ready));
  const int64_t ms = multi_left_ms(g->room.now, grpc_now());
  if (settled(s)) drawn_by(room->picked_by[0] ? multi_find(g->room.now, room->picked_by) : NULL, phase, sizeof phase);
  else snprintf(phase, sizeof phase, "%s", choosing(room->phase) && !owes && !s->drawing && room->phase != MULTI_SONG_DRAW ? TRC("room", "等待其他玩家…") : room_phase_text(room->phase));
  snprintf(number, sizeof number, tr("房间 %s"), room->code);
  if (ms >= 0) snprintf(left, sizeof left, tr("剩余 %d 秒"), (int)fmin(86400, (double)((ms + 999) / 1000)));
  snprintf(text, sizeof text, "%s　%s%s%s", number, phase, left[0] ? "　" : "", left);
  room_banner_draw(text, s->ticked > 0);
}

// What the room may say here at its word or at a press.
static void words_ahead(void) {
  static const char* const HINTS[] = {N_("取消选择"), N_("贴图"), N_("关闭"), N_("退出房间"), N_("退出搜索"), N_("返回"), N_("确定")};
  char text[160];
  room_line_ahead(LINE_TOAST, TRC("room", "再按一次退出房间。"));
  room_line_ahead(LINE_TOAST, tr("连接中断，正在重连…"));
  room_line_ahead(LINE_TOAST, tr("已重新连上房间。"));
  room_line_ahead(LINE_TOAST, tr("房间里只能选在线服务器上的歌曲。"));
  plate_label_ahead(tr("已选择"), 44, 480, 1);
  plate_label_ahead(tr("贴图（△）"), 30, ROOM_ROSTER_WIDTH - 36, 0);
  plate_label_ahead(tr("取消选择"), 32, 0, 0);
  for (size_t i = 0; i < sizeof HINTS / sizeof *HINTS; ++i) hint_ahead(tr(HINTS[i]));
  hint_ahead(TRC("room", "随机"));
  drawn_by(NULL, text, sizeof text);
  room_line_ahead(LINE_BANNER, text);
  room_line_ahead(LINE_BANNER, TRC("room", "等待其他玩家…"));
  for (int phase = MULTI_SONG_SELECT; phase <= MULTI_LOADING; ++phase) room_line_ahead(LINE_BANNER, room_phase_text(phase));
  snprintf(text, sizeof text, tr("房间 %s"), "0123456789");
  room_line_ahead(LINE_BANNER, text);
  snprintf(text, sizeof text, tr("剩余 %d 秒"), 0);
  room_line_ahead(LINE_BANNER, text);
}

// While the songs are chosen: what the draw has of the members, whom nobody knows before the room is there.
static void draw_ahead(const OtpvGame* g) {
  const MultiRoom* room = room_of(g);
  char text[160];
  for (int i = 0; i < room->member_count; ++i) {
    pick_ready(room->members[i].name);
    drawn_by(&room->members[i], text, sizeof text);
    room_line_ahead(LINE_BANNER, text);
  }
}

// MultiDirector.Show
void room_select_draw(const OtpvGame* g) {
  const RoomSelect* s = &g->room_select;
  const Plates* ui = &s->ui;
  static unsigned frames;
  if (!s->on) return;
  text_only_asked(1);
  if (++frames % 16 == 0) words_ahead();  // room_screen_draw has why
  if (frames % 16 == 8) room_stamps_ahead();
  if (g->room.now->has_room && room_of(g)->phase == MULTI_SONG_SELECT) draw_ahead(g);
  text_only_asked(0);
  if (g->room.now->has_room) {
    const int picked = roster_up(g) && s->waiting && room_of(g)->phase == MULTI_SONG_SELECT;
    if (picked) gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 89));  // PickedDimAlpha, 0.35
    if (roster_up(g)) {
      RoomMember who[MULTI_MEMBERS];
      const int n = room_members(&g->room, g->room.now, who);
      room_roster_draw(who, n > ROOM_PICKS ? ROOM_PICKS : n, room_card_phase(room_of(g)->phase), 1);
    }
    if (s->stamps_open) room_stamps_draw(ui, STAMPS_OVER_SCREEN);
    plates_draw(ui);
    const int at = plates_find(ui, "unpick");
    if (at >= 0) {
      // Upstream's plate has the ka of its control guide moving over these words.
      plates_draw_one(ui, at);
      hint_text(HINT_LEFT_RIGHT, ui->plates[at].x, ui->plates[at].y - 2, 32, PLATE_INK, 0, tr("取消选择"));
    }
    if (picked && !s->stamps_open) {
      plate_panel(960, 712, 520, 92, WHITE);
      plate_label_in(tr("已选择"), 44, 960, 712, 480, WHITE, 1, 0);
    }
    draw_banner(g);
  }
  room_line_draw(LINE_TOAST, room_toast_text(&g->room.toast));
}

void room_select_draw_ahead(int part) {
  if (part == 1) words_ahead();
  else if (part == 2) room_stamps_ahead();
}

#endif  // OTPV_ROOMS
