#include "remote_scene.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "curtain.h"
#include "don3d.h"
#include "draw.h"
#include "game_parts.h"
#include "lang.h"
#include "online.h"
#include "pictures.h"
#include "plate.h"
#include "remote_load.h"
#include "remote_play.h"
#include "second_seat.h"
#include "site_rooms.h"
#include "skin.h"
#include "stage.h"

static const RemoteState* now_of(const OtpvGame* g) { return g->remote.screen.now; }

static int has_rows(const OtpvGame* g) { return g->remote.on && g->screen == OTPV_SCREEN_RESULT && remote_outcome(); }

int remote_side(const OtpvGame* g) {
  if (has_rows(g)) return remote_outcome()->seat;  // the rows stay while the next room is being looked for
  return g->remote.on && now_of(g) && now_of(g)->has_room ? now_of(g)->seat : 0;
}

// ---------------------------------------------------------------- the two players

static const DonDress PLAIN[2] = {{.look = DON_LOOK_DEFAULT}, {.look = DON_LOOK_SECOND}};

// RemoteDirector.FollowPartner: the site is asked for the partner's look once in each phase of the room, but not while a
// song loads or is played. 1 when more of it is known, or of somebody else. Who has left is still on the two rows.
static int follow_look(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  const RemoteState* const s = now_of(g);
  const RemoteMember* const partner = s ? remote_partner(s) : NULL;
  if (partner && (g->screen == OTPV_SCREEN_REMOTE || g->screen == OTPV_SCREEN_SELECT || g->screen == OTPV_SCREEN_RESULT) && !remote_play_on() &&
      s->room.phase != REMOTE_LOADING && (strcmp(r->look_of, partner->id) || r->look_phase != s->room.phase)) {
    snprintf(r->look_of, sizeof r->look_of, "%s", partner->id);
    r->look_phase = s->room.phase;
    online_partner(partner->id, 1 - s->seat);
  }
  const int before = r->look_version;
  r->look_has = online_partner_look(&r->look_plate, &r->look_don, &r->look_version);
  // DonLooks.For(seat, side): what the account has not chosen is the side's.
  if (r->look_has & ONLINE_PARTNER_DON && don_look_same(&r->look_don.look, &PLAIN[0].look)) r->look_don = PLAIN[1 - remote_side(g)];
  return r->look_version != before;
}

const OnlinePlate* remote_partner_plate(const OtpvGame* g) { return g->remote.look_has & ONLINE_PARTNER_PLATE ? &g->remote.look_plate : NULL; }
const DonDress* remote_partner_don(const OtpvGame* g) { return g->remote.look_has & ONLINE_PARTNER_DON ? &g->remote.look_don : NULL; }

// Who they are is the play's from its launch until another screen than its own is there (play_with). Unlike upstream,
// as the user wants nothing to be seen that changes at once into something else, whoever sits down is not there before
// their look is; where that cannot be had, or takes too long, they look as whoever has not chosen one.
#define LOOK_WAIT_SEC 1.5f
#define READ_WAIT_SEC 2.5f  // and then for its files
static void dress(OtpvGame* g, float dt_sec) {
  RemoteScene* const r = &g->remote;
  if (g->second) {
    r->side = r->partner = -1;
    if (g->screen == OTPV_SCREEN_PLAY) r->dons_at[0] = r->dons_at[1] = 0;  // it places them itself
    return;
  }
  const int side = remote_side(g), partner = g->screen == OTPV_SCREEN_REMOTE && remote_screen_sitter(&r->screen, 1 - side) == REMOTE_OTHER;
  if (r->side != side) {
    plate_side(side);
    r->partner = -1;
  }
  const int changed = follow_look(g);
  if (r->partner != partner) {
    r->dressed = 0;
    r->look_waits = LOOK_WAIT_SEC;
    r->hidden_sec[1] = 0;
    r->there &= ~REMOTE_OTHER;
    if (!partner) don3d_second(NULL), plate_wear_other(NULL);
  }
  r->look_waits -= dt_sec;
  if (partner && (r->dressed ? changed : !(r->look_has & ONLINE_PARTNER_ASKED) || r->look_waits <= 0)) {
    OnlinePlate plain;
    const DonDress* const don = remote_partner_don(g);
    const OnlinePlate* const plate = remote_partner_plate(g);
    don3d_second(don ? don : &PLAIN[1 - side]);
    plate_wear_other(plate ? plate : online_plain_plate(1 - side, &plain) ? &plain : NULL);
    r->dressed = 1;
  }
  r->side = side;
  r->partner = partner;
}

enum { NOWHERE, IN_ROOM, ON_CURTAIN, ON_RESULT };
static int dons_place(const OtpvGame* g) {
  if (!g->remote.on) return NOWHERE;
  if (g->screen == OTPV_SCREEN_REMOTE) return g->login.open ? NOWHERE : IN_ROOM;
  if (g->screen == OTPV_SCREEN_LOADING && remote_play_on()) return g->loading_timer < CURTAIN_SEC ? IN_ROOM : ON_CURTAIN;
  return remote_result_up(g) ? ON_RESULT : NOWHERE;
}

static void place_don(int place, int seat) {
  if (place == IN_ROOM) don3d_place(REMOTE_SEAT_X(seat), REMOTE_DON_Y, 1, DON_ANIM_ENTRY_LOOP);
  else if (place == ON_CURTAIN) don3d_place(REMOTE_LOAD_X(seat), REMOTE_LOAD_DON_Y, REMOTE_LOAD_DON_SCALE, DON_ANIM_ENTRY_LOOP);
  else don3d_place(REMOTE_ROW_DON_X, REMOTE_ROW_Y(seat) + 86, REMOTE_ROW_DON_SCALE, DON_ANIM_ENTRY_LOOP);
  if (seat) don3d_mirror();
}

int remote_dons(const OtpvGame* g) { return dons_place(g) != NOWHERE; }
static int two_dons(const OtpvGame* g) { return g->second || (g->remote.partner > 0 && g->remote.dressed); }

void remote_dons_update(OtpvGame* g, int anew, float dt_sec) {
  RemoteScene* const r = &g->remote;
  const RemoteMember* const partner = now_of(g) ? remote_partner(now_of(g)) : NULL;
  const int side = remote_side(g), place = dons_place(g), at = place * 2 + side + 1, dons = 1 + two_dons(g);
  if (dons < 2) r->dons_at[1] = 0;
  for (int who = 0; who < dons; ++who) {
    const int bit = who ? REMOTE_OTHER : REMOTE_OWN;
    don3d_as(who);
    // One who stays where they are goes on, whoever else comes. Under the own result's page the other keeps their row.
    if (r->dons_at[who] != at || (anew && !(who && place == ON_RESULT))) {
      place_don(place, who ? 1 - side : side);
      r->dons_at[who] = at;
      r->hidden_sec[who] = 0;
      r->there &= ~bit;
    }
    don3d_update(g->don_ms);
    r->hidden_sec[who] += dt_sec;
    if ((don3d_there(who) & plate_there(who, !who ? player_tag_name(g) : partner ? plate_name(partner->name) : "")) || r->hidden_sec[who] > READ_WAIT_SEC) r->there |= bit;
  }
  don3d_as(0);
  r->screen.unseen = !g->second && !(r->there & REMOTE_OTHER);
}

int remote_scene_whole(const OtpvGame* g) {
  const RemoteScene* const r = &g->remote;
  if (!r->on || g->login.open) return 1;
  if (remote_result_up(g)) return r->there & REMOTE_OWN && (!two_dons(g) || r->there & REMOTE_OTHER);
  int whole = 1;
  for (int seat = 0; seat < 2 && g->screen == OTPV_SCREEN_REMOTE; ++seat) {
    const RemoteSitter sits = remote_screen_sitter(&r->screen, seat);
    whole &= sits == REMOTE_NOBODY || (r->there & sits);
  }
  return whole;
}

void remote_scene_hidden(OtpvGame* g, float dt_sec) {
  if (g->remote.on && g->screen == OTPV_SCREEN_REMOTE) dress(g, dt_sec);
}

// RemotePlayers.Don, Plate: a seat's, `x` the middle of both.
static void draw_player(const OtpvGame* g, int seat, const char* partner, float x, float top, float don_alpha, float alpha) {
  const int own = seat == remote_side(g);
  if (!own) don3d_as(1);
  if (g->remote.there & (own ? REMOTE_OWN : REMOTE_OTHER)) don3d_draw_at(0, don_alpha);
  don3d_as(0);
  if (own) player_tag(g, x - 204, top, alpha);
  else plate_draw_other(plate_name(partner), x - 204, top, alpha);
}

// ---------------------------------------------------------------- where the room wants the player

static RemotePlace place_of(const OtpvGame* g) {
  return g->screen == OTPV_SCREEN_REMOTE ? REMOTE_AT_ROOM : g->screen == OTPV_SCREEN_SELECT && g->remote.pick ? REMOTE_AT_SELECT
         : g->screen == OTPV_SCREEN_RESULT ? REMOTE_AT_RESULT : REMOTE_AT_ELSEWHERE;
}

// RemoteDirector.Go: 1 once something else than this screen has the frame.
static int go(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  RemoteScreen* const s = &r->screen;
  if (g->cover || g->login.open) return 0;
  if (s->pending && s->now->play.abandoned) s->pending = 0;
  if (g->screen == OTPV_SCREEN_REMOTE && !s->now->has_match && !remote_play_on()) remote_play_launch(g, s->now, OTPV_SCREEN_REMOTE);  // forgets the last room's
  if (g->screen == OTPV_SCREEN_REMOTE && (s->pending || remote_play_on())) {
    const int round = s->now->play.round;
    if (remote_play_launch(g, s->now, OTPV_SCREEN_REMOTE)) {
      s->launched = round;
      s->pending = 0;
      curtain_hintless(1);
      return 1;
    }
    s->pending = 0;
  }
  if (g->screen == OTPV_SCREEN_RESULT && !remote_outcome()) return 0;
  switch (remote_way_on(place_of(g), s->now, r->pick, s->met)) {
    case REMOTE_GO_ROOM: switch_scene(g, OTPV_SCREEN_REMOTE); return 1;
    case REMOTE_GO_SELECT:
      r->pick = 1;
      switch_scene(g, OTPV_SCREEN_SELECT);
      return 1;
    default: return 0;
  }
}

static void sound(OtpvGame* g) {
  const unsigned sounds = remote_screen_sounds(&g->remote.screen);
  if (sounds & REMOTE_SOUND_DON) sfx(g, OTPV_ACT_SFX_OK);
  if (sounds & REMOTE_SOUND_KA) sfx(g, OTPV_ACT_SFX_MOVE);
  if (sounds & REMOTE_SOUND_JOINED) sfx(g, OTPV_ACT_SFX_ROOM_JOINED);
  if (sounds & REMOTE_SOUND_STARTED) sfx(g, OTPV_ACT_SFX_ENTRY_SELECT);  // MultiArt.started is the same file
}

static void tell_screen(OtpvGame* g) {
  RemoteScreen* const s = &g->remote.screen;
  s->songs = g->songs;
  s->song_count = g->song_count;
  s->defaults = (RemoteOptions){g->own.speed, g->own.inverse, g->own.vanish, g->own.random};
  s->last_course = g->seats[0].last_course;
  s->in_play = g->screen == OTPV_SCREEN_PLAY || g->screen == OTPV_SCREEN_LOADING;
}

void remote_scene_follow(OtpvGame* g, float dt_sec) {
  if (!g->remote.on || g->screen == OTPV_SCREEN_REMOTE) return;  // whose own update does
  tell_screen(g);
  remote_screen_follow(&g->remote.screen, dt_sec);
  if (g->screen == OTPV_SCREEN_SELECT) remote_screen_select_ahead(&g->remote.screen);
  sound(g);
  dress(g, dt_sec);
  go(g);
}

// ---------------------------------------------------------------- the room

void game_open_remote(OtpvGame* g) { switch_scene(g, OTPV_SCREEN_REMOTE); }

// The result's and the play's.
static void let_go(OtpvGame* g) {
  static const char* const THEIRS[] = {"result/", "rating/", "game/", "multi/", "remote/", "song_select/", "global/rainbow_transition/"};
  for (size_t i = 0; i < sizeof THEIRS / sizeof *THEIRS; ++i) skin_evict(THEIRS[i]);
  pictures_free();
  stage_shutdown();
  curtain_free();
  g->paused = g->rating.open = g->rating_due = 0;
}

static void leave_select(OtpvGame* g) {
  close_select_panels(g);
  g->select_phase = 1;
  pictures_free();
  skin_evict("song_select/");
  skin_evict("select");  // select/ and select_nijiiro/
  skin_evict("game/lane/score_number.png");  // the scores' on its boards
}

void remote_scene_enter(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  const int visit = g->screen == OTPV_SCREEN_ENTRY;
  if (visit) {
    skin_evict("entry/");
    skin_evict("about/");
    skin_evict("pad/");
    skin_evict("ghost/ghost_board");
    skin_evict("multi/entry_board");
    r->on = 1;
    r->opened = r->picked[0] = r->look_of[0] = 0;
    r->look_has = 0;
    r->side = r->partner = -1;
  } else {
    if (g->screen == OTPV_SCREEN_SELECT) leave_select(g);
    else let_go(g);
    remote_screen_ready();  // among what went were some of its own
  }
  r->pick = r->details = r->leaving = r->next = r->dons_at[0] = r->dons_at[1] = r->there = 0;
  curtain_hintless(0);
  g->screen = OTPV_SCREEN_REMOTE;
  g->pointer.down = 0;
  g->practice_mode = 0;
  tell_screen(g);
  remote_screen_open(&r->screen, visit);
}

// Back to Entry, from the room or from the result.
void remote_scene_leave(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  if (g->screen == OTPV_SCREEN_RESULT) let_go(g);
  remote_screen_close(&r->screen);
  remote_forget();  // one that is still being left is forgotten by the next visit
  curtain_hintless(0);
  online_partner("", 0);
  r->on = r->pick = r->details = r->look_has = 0;
  if (g->second) return;  // play_with(NULL) follows
  plate_side(0);
  plate_wear_other(NULL);
  don3d_second(NULL);
}

static void act(OtpvGame* g, RemoteWish wish) {
  g->seats[0].last_course = g->remote.screen.last_course;
  sound(g);
  if (wish == REMOTE_WISH_SIGN_IN) login_open(&g->login);
  if (wish == REMOTE_WISH_LEAVE) switch_scene(g, OTPV_SCREEN_ENTRY);
}

void remote_scene_update(OtpvGame* g, float dt_sec, uint32_t pressed) {
  const int listens = !g->cover && !g->login.open && !remote_play_on();
  tell_screen(g);
  pressed = plates_hold(&g->remote.screen.ui, listens ? pressed : 0, listens ? g->menu_held : 0, dt_sec);
  act(g, remote_screen_update(&g->remote.screen, dt_sec, pressed));
  remote_screen_ahead(&g->remote.screen);
  dress(g, dt_sec);
  go(g);
}

void remote_scene_tap(OtpvGame* g, int x, int y) {
  if (!remote_play_on()) act(g, remote_screen_tap(&g->remote.screen, x, y));
}

void remote_scene_signed_in(OtpvGame* g, int joined) {
  remote_screen_signed_in(&g->remote.screen, joined);
  sound(g);
}

void remote_scene_draw(const OtpvGame* g) {
  const RemoteScreen* const r = &g->remote.screen;
  const RemoteMember* const partner = remote_partner(r->now);
  remote_screen_draw_back(r);
  for (int seat = 0; seat < 2 && !g->login.open; ++seat)
    switch (remote_screen_sitter(r, seat)) {
      case REMOTE_NOBODY: break;
      case REMOTE_OTHER:
        if (r->view == REMOTE_VIEW_WAITING) break;  // the empty seat, until the next frame has them with all that greets them
        if (r->unseen) {
          remote_screen_draw_seat(r, seat);
          break;
        }
        // fall through
      case REMOTE_OWN:
        if (g->remote.there & (seat == remote_side(g) ? REMOTE_OWN : REMOTE_OTHER)) draw_player(g, seat, partner ? partner->name : "", REMOTE_SEAT_X(seat), REMOTE_PLATE_Y, 1, 1);
    }
  remote_screen_draw(r);
}

void remote_scene_lines(const OtpvGame* g) {
  if (g->remote.on && now_of(g)) remote_screen_lines(&g->remote.screen, place_of(g));
}

// ---------------------------------------------------------------- song select, for the room

void remote_select_enter(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  int song = -1;
  if (g->screen == OTPV_SCREEN_RESULT) let_go(g);
  else remote_screen_close(&r->screen);
  r->details = r->leaving = r->next = 0;
  g->practice_mode = 0;
  if (!r->opened) {  // OpenSongSelect
    r->opened = 1;
    take_online_library(g);
    g->searching = 0;
    wheel_reset(&g->wheel, g->songs, g->folders, g->folder_count);
    show_library(g);
    g->sel_song = 0;
  } else {
    renew_lists(g);
    for (int i = g->local_songs; i < g->song_count && song < 0 && r->picked[0]; ++i)
      if (g->songs[i].server == r->picked_server && !strcmp(g->songs[i].online_id, r->picked)) song = i;
  }
  enter_select(g, song);
  g->seats[0].auto_play = 0;
}

int remote_select_blocks(const OtpvGame* g) { return g->remote.pick && (now_of(g)->picking || !remote_is_open(now_of(g))); }

// Whether × is a way out here, and not out of something that is open.
static int leaves(const OtpvGame* g) { return !g->search.open && (remote_select_blocks(g) || (!g->wheel.open_count && !g->searching)); }

uint32_t remote_select_update(OtpvGame* g, uint32_t pressed) {
  if (!g->remote.pick) return pressed;
  if (g->cover) return 0;
  pressed &= ~(uint32_t)OTPV_BTN_SELECT;  // AUTO
  if ((pressed & OTPV_BTN_CROSS) && leaves(g)) {
    remote_screen_ask_leave(&g->remote.screen);
    return 0;
  }
  return remote_select_blocks(g) && !g->search.open ? 0 : pressed;
}

// PickForRemote
int remote_select_pick(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  const WheelBoard* b = wheel_focus(&g->wheel);
  if (!r->pick) return 0;
  if (b->kind != WHEEL_SONG) return 1;
  const OtpvSongEntry* const song = &g->songs[b->song];
  if (!rooms_source_of(song->server)[0] || !song->online_id[0]) {  // Takes
    remote_screen_say(&r->screen, tr("只能选双方都能下载的在线歌曲。"));
    return 1;
  }
  r->picked_server = song->server;
  snprintf(r->picked, sizeof r->picked, "%s", song->online_id);
  remote_pick_song(song);
  return 1;
}

int remote_select_confirm(OtpvGame* g) {
  const WheelBoard* b = wheel_focus(&g->wheel);
  if (!g->remote.pick) return 0;
  if (b->kind == WHEEL_BACK && b->folder < 0 && !g->searching) return remote_screen_ask_leave(&g->remote.screen), 1;
  return b->kind == WHEEL_SONG ? remote_select_pick(g) : 0;
}

int remote_select_hints(const OtpvGame* g, Hint out[HINTS_MAX]) {
  int n = 0;
  if (g->search.open) return 0;
  if (!remote_select_blocks(g)) {
    const int count = hints_wheel(g, out);
    for (int i = 0; i < count; ++i)
      if (out[i].icon != HINT_SELECT && out[i].icon != HINT_CROSS) out[n++] = out[i];
    if (!n) return 0;  // the wheel is on its way
  }
  out[n++] = (Hint){HINT_CROSS, HINT_NONE, leaves(g) ? tr("离开房间") : g->searching && !g->wheel.open_count ? tr("退出搜索") : tr("返回"), 0};
  return n;
}

// ---------------------------------------------------------------- the curtain

void remote_curtain_shut(OtpvGame* g) {
  for (int i = 0; g->remote.on && remote_screen_picture(i); ++i) {  // but what remote_load.c has
    const char* const rel = remote_screen_picture(i);
    if (strcmp(rel, "multi/panel.png") && strcmp(rel, "multi/plate.png")) skin_evict(rel);
  }
}

void remote_curtain_draw(const OtpvGame* g) {
  if (!g->remote.on || !remote_play_on()) return;
  const RemoteState* const s = now_of(g);
  const float t = g->loading_timer, info = curtain_info(t, 0);
  // There is one of each Don: until the curtain has shut they stand in the room.
  const float dons = t < CURTAIN_SEC ? 0 : fminf(1, (t - CURTAIN_SEC) / 0.266f);
  remote_load_draw(s, info);
  for (int seat = 0; seat < 2 && info > 0; ++seat) draw_player(g, seat, s->play.seats[1 - remote_side(g)].name, REMOTE_LOAD_X(seat), REMOTE_LOAD_PLATE_Y, dons, info);
}

// ---------------------------------------------------------------- the result

enum { NEXT_NOTHING, NEXT_AGAIN, NEXT_FIND, NEXT_EXIT };

int remote_result_up(const OtpvGame* g) { return has_rows(g) && g->remote.details < 2; }

static void go_on(OtpvGame* g) {
  RemoteScene* const r = &g->remote;
  const int next = r->next;
  r->next = NEXT_NOTHING;
  if (next == NEXT_AGAIN) {
    remote_again(1);
  } else if (next != NEXT_NOTHING) {
    r->leaving = 1;
    remote_screen_forget(&r->screen);
    r->screen.find_again = next == NEXT_FIND;
    switch_scene(g, next == NEXT_FIND ? OTPV_SCREEN_REMOTE : OTPV_SCREEN_ENTRY);
  }
}

// GoRemote: goes on once the player has said how the chart was, when that is still to be asked.
static void go_next(OtpvGame* g, int next) {
  g->remote.next = next;
  if (!ask_rating(g)) go_on(g);
}

int remote_result_rated(OtpvGame* g) { return remote_result_up(g) ? go_on(g), 1 : 0; }

static void leave_room(OtpvGame* g) {
  if (remote_screen_ask_leave(&g->remote.screen)) go_next(g, NEXT_EXIT);
}

static void act_on(OtpvGame* g, PlateAct what) {
  RemoteScene* const r = &g->remote;
  const char* const key = plates_focused(&r->result);
  const RemoteMember* const me = remote_me(now_of(g));
  if (what == PLATE_NOTHING) return;
  sfx(g, what == PLATE_PRESSED ? OTPV_ACT_SFX_OK : OTPV_ACT_SFX_MOVE);
  if (what == PLATE_BACK) {
    if (remote_result_closed(remote_outcome(), now_of(g))) go_next(g, NEXT_EXIT);
    else leave_room(g);
  } else if (what == PLATE_PRESSED) {
    if (!strcmp(key, "details")) {
      r->details = 1;
      r->details_sec = 0;
      skin_expect("result");
      const OtpvSeat* const seat = &g->seats[0];
      char rank[48];
      snprintf(rank, sizeof rank, "game/rank_result_anim/s%d.png", 72 + 2 * seat->res_rank);
      if (seat->res_rank > 0) skin_expect_too(rank);
      skin_expect_too("result/score/high_score.png");
      skin_expect_too("result/score/high_score_num.png");
    } else if (!strcmp(key, "again")) {
      if (me && me->again) remote_again(0);
      else go_next(g, NEXT_AGAIN);
    } else if (!strcmp(key, "leave")) {
      leave_room(g);
    } else {
      go_next(g, strcmp(key, "find") ? NEXT_EXIT : NEXT_FIND);
    }
  }
}

static int listens(const OtpvGame* g) { return !g->cover && !g->remote.leaving && !g->remote.details && !g->rating.open; }

void remote_result_update(OtpvGame* g, float dt_sec, uint32_t pressed) {
  RemoteScene* const r = &g->remote;
  r->details_sec += dt_sec;
  remote_result_place(&r->result, remote_outcome(), now_of(g), r->screen.draining);
  // Characters may find no room, pictures come or are given up.
  if (r->details == 1 && !skin_settle() && (own_result_ahead(g) || r->details_sec > 1)) {
    r->details = 2;
    skin_expect(NULL);  // or remote_result_back could not let them go
  }
  if (listens(g)) act_on(g, plates_input(&r->result, pressed));
}

void remote_result_tap(OtpvGame* g, int x, int y) {
  if (listens(g)) act_on(g, plates_tap(&g->remote.result, x, y));
}

// LeaveToRemote: the way out of the own result leads back to the two.
int remote_result_back(OtpvGame* g) {
  if (!has_rows(g) || g->remote.details < 2) return 0;
  sfx(g, OTPV_ACT_STOP_COUNT_LOOP);
  g->remote.details = 0;
  // Song select's are read while the two results still stand: with these too there would be 6 MB left. Asked for again,
  // they come as they did at first. result/score has one of the two results'.
  static const char* const OWN[] = {"result/background", "result/bottom", "result/gauge", "result/crown", "song_select/"};
  for (size_t i = 0; i < sizeof OWN / sizeof *OWN; ++i) skin_evict(OWN[i]);
  return 1;
}

void remote_result_show(const OtpvGame* g) {
  const RemoteOutcome* const o = remote_outcome();
  const Plates* const ui = &g->remote.result;
  remote_result_draw(ui, o, now_of(g), g->remote.screen.draining);
  for (int seat = 0; seat < 2; ++seat) {
    const float x = REMOTE_ROW_PLATE_X, top = REMOTE_ROW_Y(seat) - 74;
    draw_player(g, seat, o->seats[1 - o->seat].name, x, top, 1, 1);
  }
}

#endif  // OTPV_ROOMS
