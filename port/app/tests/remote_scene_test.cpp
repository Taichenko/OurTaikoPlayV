// Remote two-player play as a whole on the player's own side (remote_scene.c, remote_result.c, remote_load.c, their places
// in game.c, and remote_play.c), after RemoteRoomFlowTests: the real session and its thread with a room, its server and a
// partner the test plays. From Entry over the meeting, song select, the setup, the loading and the song to the two results
// and the next song, with keys and with fingers and from either seat; every phase with the line cut and with the partner
// gone; what is drawn over song select and in the result, in every language; and that all it took comes back.
//   remote_scene_test <folder> <skin> <fonts> <stage>
// OTPV_ONLY=<part>, otherwise all, four at a time; OTPV_SHOTS=<folder>: pictures of what is shown on the way.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <string>
#include <vector>

// The site's part of it is the test's: the song's files, the pictures, the score that goes up.
#define online_prepare site_prepare
#define online_prepare_state site_prepare_state
#define online_cancel_prepare site_cancel_prepare
#define online_submit site_submit
#define online_my_vote site_my_vote
#define online_vote site_vote
#define online_partner site_partner
#define online_partner_look site_partner_look
#include "../src/online.cpp"
#undef online_prepare
#undef online_prepare_state
#undef online_cancel_prepare
#undef online_submit
#undef online_my_vote
#undef online_vote
#undef online_partner
#undef online_partner_look

#include "../src/game.h"
#include "../src/pictures.h"
#include "../src/presence.h"
#include "../src/remote_load.h"
#include "../src/remote_play.h"
#include "../src/skin.h"
#include "../src/stage.h"
#include "../src/ui_font.h"
extern "C" {
#include "../src/don3d.h"
#include "../src/draw.h"
#include "../src/friends.h"
#include "../src/game_parts.h"
#include "../src/second_seat.h"
#include "../src/text.h"
#include "../src/work.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each
extern long gfx_soft_bytes(void);
}
#include "plates_walk.h"
#include "remote_desk.h"

static int checks, failures;
static void where();
#define CHECK(c)                                                                 \
  do {                                                                           \
    ++checks;                                                                    \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c), where(); }    \
  } while (0)
static std::string s_dir, s_shots, s_part;

static struct {
  OnlinePrepare files;
  int cancelled, submitted, vote, voted;
} web;
extern "C" {
void online_prepare(const OtpvSongEntry*) {}
void online_cancel_prepare(void) { ++web.cancelled, web.files.state = -1; }
void online_prepare_state(OnlinePrepare* out) { *out = web.files; }
int online_submit(const OtpvSongEntry*, const OnlinePlay*) { return ++web.submitted; }
int online_my_vote(void) { return web.vote; }
void online_vote(const OtpvSongEntry*, int stars) { web.voted = stars; }
}

// The partner's look: nothing is known of it, or it comes so long after it was asked for.
static struct {
  double after = -1, from = 0;
  bool asked = false;
} s_look;
extern "C" {
void online_partner(const char* id, int) {
  if (!s_look.asked && id[0]) s_look.from = grpc_now();
  s_look.asked = id[0] != 0;
}
int online_partner_look(OnlinePlate* plate, DonDress* don, int* version) {
  if (s_look.after < 0 || !s_look.asked) return *version = 0;
  if (grpc_now() < s_look.from + s_look.after) return 4;  // still to be answered
  if (*version != 1) {
    *plate = {};
    plate->side = 1, plate->row_count = 1;
    plate->rows[0].role = ONLINE_PLATE_NAME;
    plate->rows[0].x = 204, plate->rows[0].y = 48, plate->rows[0].width = 190, plate->rows[0].size = 30, plate->rows[0].stroke = 3, plate->rows[0].color = 0xFFFFFFFF;
    *don = {};
    don->look = {1, 0, 0, 0, 0, 0, 0, {{200, 40, 220}, {240, 220, 40}, {249, 240, 225}}};
    *version = 1;
  }
  return 3;
}
}

// ---------------------------------------------------------------- the game

static OtpvGame game;
static std::vector<int> acts;
static int on_action(void*, OtpvActionType act, const char*, double, OtpvSongEntry*, int, int, int, int) {
  acts.push_back(act);
  return 0;
}
static int did(int act) {
  int n = 0;
  for (int a : acts) n += a == act;
  return n;
}
static void draw() {
  skin_frame(), text_frame();
  game_prepare(&game);
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  game_render(&game);
}
static void shot(const std::string& name) {
  if (s_shots.empty()) return;
  for (int i = 0; i < 30; ++i) draw();
  gfx_soft_save_png((s_shots + "/" + s_part + "." + name + ".png").c_str());
}

// In real time, for the song goes by the session's clock. A frame in fifty is drawn, or fewer where drawing is so slow
// (ThreadSanitizer) that the drum would miss its notes.
static double s_before, s_told_sec;  // all that the game was told to have gone by, less than the clock where a frame takes long
static void turn(uint32_t pressed = 0) {
  static int turns;
  static double draw_from;
  const double now = grpc_now();
  const float dt = (float)fmin(now - s_before, 0.05);
  s_before = now;
  s_told_sec += dt;
  game.told_sec = now;
  game.held = pressed;
  const double clock = remote_play_clock_ms(&game);
  game_update(&game, dt, std::isnan(clock) ? 0 : clock, !std::isnan(clock), pressed);
  if (++turns % 50 == 0 && now >= draw_from) {
    draw();
    draw_from = grpc_now() + 8 * (grpc_now() - now);
  }
  usleep(2000);
}
static void where() {  // for a check that fails
  const RemoteState* s = remote_look();
  printf("     screen %d, cover %d to %d; loading %.1f s, error %.1f; session %d, phase %d, round %d, has %d; view %d; play %d; \"%s\"\n", game.screen, game.cover, game.cover_to, game.loading_timer, game.loading_error,
         s->status, s->room.phase, s->room.round, s->play.round, game.remote.screen.view, remote_play_on(), game.remote.screen.failure);
  std::lock_guard<std::mutex> lock(duo.mutex);
  printf("     told");
  for (const Bytes& m : duo.got) printf(" %d", kind_of(m));
  printf("; intro %d %.2f, prepared %d/%d\n", game.intro_curtain, game.intro_curtain_t, duo.me() ? duo.me()->prepared : -1, duo.other() ? duo.other()->prepared : -1);
}
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
enum { SLOWER = 4 };
#define OTPV_SLOWER
#endif
#endif
#ifndef OTPV_SLOWER
enum { SLOWER = 1 };
#endif
static bool until(const std::function<bool()>& done, double sec = 15, const std::function<uint32_t()>& presses = nullptr) {
  for (const double by = grpc_now() + sec * SLOWER; grpc_now() < by;) {
    turn(presses ? presses() : 0);
    if (done()) return true;
  }
  return false;
}
static void wait(double sec) {  // by the game's time too: a press is not taken before that has gone by
  const double told = s_told_sec + sec;
  until([] { return false; }, sec / SLOWER);
  while (s_told_sec < told) turn();
}

static bool touch;
static void finger(float x, float y) {
  game_pointer(&game, OTPV_POINTER_DOWN, (int)x, (int)y);
  game_pointer(&game, OTPV_POINTER_UP, (int)x, (int)y);
}
static const RemoteScreen& r() { return game.remote.screen; }
static const RemoteState& now() { return *game.remote.screen.now; }
// The line is held down until the break has been seen: here it would be back within one slow frame.
static void cut() { duo.answers(false), duo.cut(); }
static bool away() { return until([] { return now().status == REMOTE_RECONNECTING; }, 5) && (duo.answers(true), true); }
static bool on(int screen) { return game.screen == screen && !game.cover; }
static bool in_view(RemoteView view) { return on(OTPV_SCREEN_REMOTE) && r().view == view; }
static bool plays() { return game.screen == OTPV_SCREEN_PLAY && game.song_running; }
static bool rows() { return on(OTPV_SCREEN_RESULT) && remote_result_up(&game); }
static std::string toast() { return room_toast_text(&r().toast); }
static std::string words(const char* code) {
  char text[256];
  remote_error_text(code, text, sizeof text);
  return text;
}
static const WheelBoard* focus() { return wheel_focus(&game.wheel); }

static const Plates& buttons() { return game.screen == OTPV_SCREEN_RESULT ? game.remote.result : r().ui; }
static bool works(const char* key) {
  const int i = plates_find(&buttons(), key);
  return i >= 0 && buttons().plates[i].enabled;
}
static bool press(const char* key) {  // the way a player does
  if (!works(key)) return false;
  if (touch) {
    const Plate& p = buttons().plates[plates_find(&buttons(), key)];
    finger(p.x, p.y);
    turn();
    return true;
  }
  for (int i = 0; i <= PLATES_MAX && strcmp(plates_focused(&buttons()), key); ++i) turn(plates_walk(&buttons(), key));
  if (strcmp(plates_focused(&buttons()), key)) return false;
  turn(OTPV_BTN_CIRCLE);
  return true;
}
// The room is gone after the two had met: what became of it, and out by the menu.
static void gone(const char* code) {
  CHECK(until([] { return in_view(REMOTE_VIEW_ENDED); }, 20) && !strcmp(now().code, code) && !remote_play_on() && !game.remote.pick);
  shot("gone");
  turn(OTPV_BTN_CROSS);
  CHECK(until([] { return in_view(REMOTE_VIEW_MENU); }, 5));
  turn(OTPV_BTN_CROSS);
}
static bool said(int kind, Bytes* what = nullptr) {
  Bytes m;
  if (!until([&] { return !(m = duo.last(kind)).empty(); }, 5)) return false;
  if (what) *what = m;
  duo.told();
  return true;
}

static const char CHART_TEXT[] = "TITLE:Room Song\nSUBTITLE:--Together\nBPM:240\nOFFSET:0\nCOURSE:Normal\nLEVEL:4\n#START\n1111,\n1111,\n1111,\n#END\n"
                                 "COURSE:Oni\nLEVEL:8\n#START\n1111,\n1111,\n1111,\n#END\n";
static void write(const char* name, const char* text) {
  FILE* f = fopen((s_dir + "/" + name).c_str(), "wb");
  if (!f) { printf("cannot write %s\n", name); exit(2); }
  fputs(text, f), fclose(f);
}
static void files_ready() {
  web.files = {};
  web.files.state = 1;
  snprintf(web.files.tja_path, sizeof web.files.tja_path, "%s/room.chart", s_dir.c_str());
  snprintf(web.files.audio_hash, sizeof web.files.audio_hash, "%s", std::string(64, 'a').c_str());
}

// Four folders: the device's own, with one song; fanmade's with one of them inside, of three songs. The first is the room's.
static std::string id(int i) { return i == 1 ? CHART : std::string(31, '0') + (char)('0' + i); }
static void stock() {
  static int lists[8];
  songlib_free_search(game.songs, game.local_songs);
  free(game.songs);
  free(game.local_lists);
  game.local_lists = nullptr;
  game.songs = (OtpvSongEntry*)calloc(8, sizeof(OtpvSongEntry));
  game.local_songs = 1, game.local_folders = 1;
  game.song_count = 4, game.folder_count = 3;
  memset(game.folders, 0, sizeof game.folders);
  for (int i = 0; i < 4; ++i) {
    OtpvSongEntry& e = game.songs[i];
    lists[i] = i;
    snprintf(e.title, sizeof e.title, i ? "Song %d" : "Local", i);
    e.genre_frame = 1 + i;
    e.num_courses = 2;
    e.courses[0].course_id = 1, e.courses[0].level = 4;
    e.courses[1].course_id = 3, e.courses[1].level = 8;
    if (!i) continue;
    e.server = rooms_server_of("fanmade");
    snprintf(e.online_id, sizeof e.online_id, "%s", id(i).c_str());
    e.folder = 2;
  }
  static const struct { const char* title; int parent, first, count; } FOLDERS[] = {{"Local", -1, 0, 1}, {"Fanmade", -1, 0, 0}, {"Pop", 1, 1, 3}};
  for (int f = 0; f < 3; ++f) {
    OtpvFolder& to = game.folders[f];
    snprintf(to.title, sizeof to.title, "%s", FOLDERS[f].title);
    to.parent = FOLDERS[f].parent, to.genre = f + 1;
    to.songs = lists + FOLDERS[f].first, to.song_count = FOLDERS[f].count;
  }
}

// ---------------------------------------------------------------- the ways through it

// From Entry to the mode's menu, with a game of its own.
static void open_menu(int seat = 0) {
  if (game.songs) game_fini(&game);
  remote_stop();
  remote_use(&FAKE);
  s_account = 1;
  duo.fresh(seat);
  for (const char* of : {"remote/", "multi/", "song_select/", "result/", "game/", "global/"}) skin_evict(of);  // of a game that was ended anywhere
  files_ready();
  web.cancelled = web.submitted = web.voted = 0, web.vote = 5;
  acts.clear();
  const OtpvCallbacks cb = {on_action, nullptr};
  game_init(&game, (s_dir + "/none").c_str(), nullptr, nullptr, cb);
  stock();
  game.screen = OTPV_SCREEN_ENTRY, game.cover = 0;
  s_before = grpc_now();
  game_open_remote(&game);
  CHECK(until([] { return in_view(REMOTE_VIEW_MENU); }));
}
static void type(const char* number) {
  for (const char* c = number; *c; ++c) {
    const char key[] = {'k', 'e', 'y', ':', *c, 0};
    CHECK(press(key));
  }
  CHECK(press("key:ok"));
}
// The two have met, and it is 1P's turn to choose.
static void meet(int seat) {
  open_menu(seat);
  if (seat == 0) {
    CHECK(press("create") && until([] { return in_view(REMOTE_VIEW_WAITING); }));
    duo.partner_enters();
  } else {
    duo.partner_there();
    CHECK(press("join"));
    type(NUMBER);
  }
  CHECK(until([] { return in_view(REMOTE_VIEW_CHOOSING); }));
}
static bool on_select() { return on(OTPV_SCREEN_SELECT) && game.remote.pick; }
static void to(int kind, int song = -1) {
  for (int i = 0; i <= game.wheel.count && (focus()->kind != kind || (song >= 0 && focus()->song != song)); ++i) turn(OTPV_BTN_RIGHT), wait(0.2);
  CHECK(focus()->kind == kind && (song < 0 || focus()->song == song));
  wait(0.5);
}
static void don() {
  if (touch) finger((float)focus()->x, (float)focus()->y), turn();
  else turn(OTPV_BTN_CIRCLE);
}
static void open_pop() {
  to(WHEEL_FOLDER), don(), wait(0.5);
  to(WHEEL_FOLDER), don(), wait(0.5);
  CHECK(game.wheel.open_count == 2);
}
// The player's pick, or the partner's; then the setup is up.
static void pick(int seat, bool first = true) {
  if (seat == (int)duo.room.chooser - 1) {
    CHECK(until(on_select));
    wait(0.5);
    if (first) open_pop();
    if (focus()->kind != WHEEL_SONG || focus()->song != 1) to(WHEEL_SONG, 1);
    don();
    Bytes m;
    CHECK(said(REMOTE_SAY_PICK_SONG, &m));
  } else {
    CHECK(until([] { return in_view(REMOTE_VIEW_CHOOSING); }));
    wait(0.3);
    CHECK(game.screen == OTPV_SCREEN_REMOTE);
    duo.partner_picks();
  }
  CHECK(until([] { return in_view(REMOTE_VIEW_SETUP); }));
}
static void ready_both() {
  CHECK(press("ready"));
  Bytes m;
  CHECK(said(REMOTE_SAY_SET_SETUP, &m));
  duo.partner_sets(setup_of("Normal", 11, 4), 1);
}
static void starts() {
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }));
  CHECK(until(plays));
}
static void through_song() {
  CHECK(until([] { return game.ending_active || game.screen != OTPV_SCREEN_PLAY; }, 20, [] {
    const OtpvSeat* s = &game.seats[0];
    for (int n = 0; n < s->chart.note_count; ++n)
      if (!s->chart.notes[n].state && s->chart.notes[n].time_ms - game.song_ms < 15 && s->chart.notes[n].time_ms - game.song_ms > -100) return (uint32_t)game.settings.keys[KEY_LEFT_DON];
    return 0u;
  }));
  CHECK(until(rows));
}
static void to_song(int seat) { meet(seat), pick(seat), ready_both(), starts(); }
static void to_result(int seat) { to_song(seat), through_song(); }
static void home() {
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY); }));
  CHECK(!game.remote.on && !game.remote.pick && !game.second && remote_look()->status != REMOTE_CONNECTED);
  for (const char* of : {"remote/", "song_select/", "result/", "game/", "global/rainbow_transition/"}) {
    CHECK(!skin_cached(of));
    if (skin_cached(of)) printf("     %s\n", of);
  }
  CHECK(skin_cached("multi/") == skin_cached("multi/entry_board"));  // Entry's own
}

// ---------------------------------------------------------------- the parts

// TwoPlayersPlayAndTakeTurnsToPick
static void whole(int seat) {
  meet(seat);
  shot("met");
  PresenceActivity activity;
  friends_activity(&game, &activity);
  CHECK(!strcmp(activity.kind, "remote_room"));
  for (int song = 0; song < 2; ++song) {
    const int chooser = duo.room.chooser - 1;
    CHECK(chooser == (song & 1));
    if (chooser == seat) {
      CHECK(until(on_select));
      wait(0.5);
      CHECK(game.wheel.first_folder == 1 && !game.practice_mode && !game.seats[0].auto_play);
      friends_activity(&game, &activity);
      CHECK(!strcmp(activity.kind, "remote_room"));
      turn(OTPV_BTN_SELECT);
      CHECK(!game.seats[0].auto_play);
      shot("select");
    }
    pick(seat);
    shot("setup");
    acts.clear();
    ready_both();
    CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }));
    CHECK(until([] { return game.loading_timer > 1.6f || game.screen == OTPV_SCREEN_PLAY; }));
    if (game.screen == OTPV_SCREEN_LOADING) shot("loading");
    CHECK(until(plays));
    CHECK(did(OTPV_ACT_START_SONG_AT) == 1 && !game.seats[0].auto_play && game.second && game.second->own_below == seat);
    CHECK(!skin_cached("remote/") && !skin_cached("song_select/"));
    friends_activity(&game, &activity);
    CHECK(!strcmp(activity.mode, "remote"));
    through_song();
    const RemoteOutcome* const o = remote_outcome();
    CHECK(o && o->seat == seat && !o->has_partner && o->own.good + o->own.ok > 6 && o->own.good == game.seats[0].good && o->own.score == game.seats[0].score);
    shot("result");
    CHECK(!works("again"));  // the partner still plays
    duo.partner_finishes(stats_bytes(654321));
    CHECK(until([] { return remote_outcome() && remote_outcome()->has_partner; }, 5) && remote_outcome()->partner.score == 654321);
    CHECK(until([] { return works("again"); }, 5));
    wait(0.3);
    shot("both");
    // the own result, and back
    CHECK(press("details") && until([] { return game.remote.details == 2; }, 10) && !remote_result_up(&game));
    wait(0.5);
    for (int i = 0; i < 40 && !remote_result_up(&game); ++i) turn(OTPV_BTN_CIRCLE), wait(0.2);
    CHECK(rows() && remote_outcome() && !skin_cached("result/background") && !skin_cached("song_select/"));
    // once more, not after all, and once more
    CHECK(press("again") && said(REMOTE_SAY_AGAIN) && until([] { return remote_me(&now()) && remote_me(&now())->again; }));
    CHECK(press("again") && said(REMOTE_SAY_AGAIN) && until([] { return remote_me(&now()) && !remote_me(&now())->again; }));
    CHECK(press("again") && until([] { return remote_me(&now()) && remote_me(&now())->again; }));
    wait(0.3);
    CHECK(rows());
    duo.partner_again();
  }
  // song select or the room is there again; out of it from there, asked once
  CHECK(until([] { return on_select() || in_view(REMOTE_VIEW_CHOOSING); }));
  wait(0.5);
  if (game.screen == OTPV_SCREEN_SELECT) {
    CHECK(focus()->kind == WHEEL_SONG && focus()->song == 1);  // where it was
    turn(OTPV_BTN_CROSS), wait(0.3), turn(OTPV_BTN_CROSS), wait(0.3);  // out of the two folders
  }
  turn(OTPV_BTN_CROSS), wait(0.3);
  CHECK(now().status == REMOTE_CONNECTED && !toast().empty());
  turn(OTPV_BTN_CROSS);
  CHECK(until([] { return in_view(REMOTE_VIEW_MENU); }) && !game.remote.pick);
  turn(OTPV_BTN_CROSS);
  home();
  // and nothing of it is left for the next visit
  game_open_remote(&game);
  CHECK(until([] { return in_view(REMOTE_VIEW_MENU); }) && !remote_look()->has_match);
  turn(OTPV_BTN_CROSS);
  home();
}

// SONG_UNAVAILABLE, NOT_CHOOSER, a song no server has; the partner who goes while the player looks for one.
static void choosing() {
  meet(0);
  CHECK(until(on_select));
  wait(0.5), open_pop(), to(WHEEL_SONG, 2);
  game.songs[2].server = 0;
  don();
  CHECK(toast() == tr("只能选双方都能下载的在线歌曲。") && duo.last(REMOTE_SAY_PICK_SONG).empty() && game.select_phase == 1);
  duo.unavailable = true;
  to(WHEEL_SONG, 3), don();
  CHECK(said(REMOTE_SAY_PICK_SONG));
  CHECK(until([] { return !now().picking && toast().size() && toast() != tr("只能选双方都能下载的在线歌曲。"); }, 5) && on_select() && focus()->song == 3);
  duo.unavailable = false;
  // the line breaks, and is there again
  cut();
  CHECK(away() && on_select());
  shot("away");
  CHECK(until([] { return now().status == REMOTE_CONNECTED; }, 10) && on_select());
  // with the search open the room may still end
  wait(0.3), to(WHEEL_SEARCH), don();
  CHECK(game.search.open);
  duo.close("PARTNER_LEFT");
  gone("PARTNER_LEFT");
  CHECK(!game.search.open);
  home();
}

// The partner's turn: this player waits, and is told of what goes wrong.
static void setting_up() {
  meet(0), pick(0);
  // not ready after all
  CHECK(press("ready") && said(REMOTE_SAY_SET_SETUP) && until([] { return remote_me(&now()) && remote_me(&now())->ready; }));
  CHECK(press("ready") && said(REMOTE_SAY_SET_SETUP) && until([] { return remote_me(&now()) && !remote_me(&now())->ready; }));
  // the song given back leads to song select
  CHECK(works("change") && press("change") && said(REMOTE_SAY_UNPICK_SONG) && until(on_select));
  pick(0, false);
  duo.partner_connected(0), wait(0.3), duo.partner_connected(1);
  cut();
  CHECK(away() && until([] { return now().status == REMOTE_CONNECTED; }, 10));
  CHECK(in_view(REMOTE_VIEW_SETUP));
  duo.close("PARTNER_LEFT");
  gone("PARTNER_LEFT");
  home();
}

// AFailedLoadAndALostLineLeaveTheRoomStanding, and the partner's.
static void loading() {
  meet(0), pick(0);
  web.files = {}, web.files.state = -1;
  ready_both();
  Bytes m;
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }));
  CHECK(until([] { return in_view(REMOTE_VIEW_SETUP); }, 20) && now().status == REMOTE_CONNECTED && r().failure[0] && !remote_play_on());
  CHECK(!skin_cached("game/notes") && !skin_cached("global/rainbow_transition/") && skin_cached("remote/remote_bg.png"));
  shot("failed");
  // the partner's files do not come: the curtain opens on the room again
  files_ready();
  web.files.state = 0;
  duo.partner_keeps_up = false;
  ready_both();
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING && game.loading_timer > 1.6f; }));
  CHECK(remote_load_at(&now(), 0) == REMOTE_LOAD_DOWNLOADING);
  shot("waits");
  cut();
  CHECK(away() && remote_load_at(&now(), 0) == REMOTE_LOAD_RECONNECTING);
  shot("cut");
  CHECK(until([] { return now().status == REMOTE_CONNECTED; }, 10) && game.screen == OTPV_SCREEN_LOADING);
  duo.falls("LOAD_FAILED", 1);
  CHECK(until([] { return in_view(REMOTE_VIEW_SETUP); }, 20) && r().failure[0]);
  // and the partner goes
  ready_both();
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING && game.loading_timer > 1.6f; }));
  duo.close("PARTNER_LEFT");
  gone("PARTNER_LEFT");
  home();
}

// The room ends in the middle of a song: that is played to its end, and its result stays.
static void playing() {
  const auto heard = [] { return game.song_ms > 100; };  // before that the partner's going calls it off
  to_song(0);
  CHECK(until(heard));
  duo.close("PARTNER_LEFT");
  through_song();
  CHECK(remote_outcome() && !remote_outcome()->has_partner && works("find") && works("exit") && !works("again"));
  shot("alone");
  CHECK(press("exit"));
  home();
  // the line, for good
  to_song(1);
  CHECK(until(heard));
  duo.answers(false), duo.cut();
  through_song();
  CHECK(until([] { return works("find"); }, 40));
  shot("lost");
  duo.answers(true);
  duo.fresh(0);
  static bool kept;  // the rows are of the old seat, whichever the next room has for the player
  kept = true;
  CHECK(press("find") && until([] {
          if (game.screen == OTPV_SCREEN_RESULT) kept = kept && remote_side(&game) == 1;
          return on(OTPV_SCREEN_REMOTE);
        }));
  CHECK(kept && until([] { return now().status == REMOTE_CONNECTED; }, 10) && remote_side(&game) == 0);
  // before the music begins, the start not agreed yet: nobody has a result
  meet(0), pick(0);
  duo.partner_holds_start = true;
  ready_both(), starts();
  CHECK(game.song_ms < 0 && !now().play.agreed);
  duo.close("PARTNER_LEFT");
  gone("PARTNER_LEFT");
  home();
}

// Left by the player, who may go on when the partner has finished.
static void left() {
  to_song(0);
  turn(OTPV_BTN_START), wait(0.2);
  CHECK(plays());  // asked about once
  turn(OTPV_BTN_START);
  CHECK(until([] { return on(OTPV_SCREEN_REMOTE); }) && now().status == REMOTE_CONNECTED && !remote_outcome() && !web.submitted);
  shot("partner_plays");
  duo.partner_finishes(stats_bytes(1));
  CHECK(until([] { return now().room.phase == REMOTE_RESULT; }, 5) && until([] { return works("again"); }, 5));
  CHECK(press("again") && said(REMOTE_SAY_AGAIN));
  duo.partner_again();
  CHECK(until(on_select));
}

// At the result: a break, the partner who goes, the question how the chart was before any way on.
static void ended() {
  to_result(0);
  cut();
  CHECK(away() && until([] { return now().status == REMOTE_CONNECTED; }, 10) && rows());
  duo.partner_finishes(stats_bytes(1000));
  CHECK(until([] { return works("again"); }, 5));
  game.rating_due = 1, web.vote = 0;
  CHECK(press("again") && game.rating.open && !remote_me(&now())->again);
  shot("rating");
  wait(0.6), turn(OTPV_BTN_CIRCLE);
  CHECK(!game.rating.open && until([] { return remote_me(&now()) && remote_me(&now())->again; }, 5) && rows());
  duo.close("PARTNER_LEFT");
  CHECK(until([] { return works("exit"); }, 5) && rows() && remote_outcome()->has_partner);
  shot("closed");
  CHECK(press("exit"));
  home();
  game_open_remote(&game);
  CHECK(until([] { return in_view(REMOTE_VIEW_MENU); }));
  // Leaving is asked about once
  to_result(1);
  CHECK(press("leave"));
  wait(0.3);
  CHECK(rows() && now().status == REMOTE_CONNECTED && !toast().empty());
  CHECK(press("leave"));
  home();
}

// AGuestSignsInAndGoesOn
static void guest() {
  open_menu(0);
  s_account = 0;
  CHECK(press("create") && until([] { return game.login.open != 0; }, 5) && game.login.stage == LOGIN_CHOOSE);
  for (int i = 0; i < 10; ++i) turn();
  CHECK(game.screen == OTPV_SCREEN_REMOTE && now().status != REMOTE_CONNECTED);
  s_account = 1;
  login_close(&game.login);
  remote_scene_signed_in(&game, 1);
  CHECK(until([] { return in_view(REMOTE_VIEW_WAITING); }));
}

// ---------------------------------------------------------------- what is drawn, in every language

static std::vector<uint32_t> picture() {
  draw();
  const uint32_t* p = gfx_soft_pixels();
  return std::vector<uint32_t>(p, p + OTPV_SCREEN_W * OTPV_SCREEN_H * 3);
}
static void looks() {
  static const char* const TONGUE[] = {"zh", "en", "ja"};
  static const int LANG[] = {LANG_ZH, LANG_EN, LANG_JA};
  to_result(0);
  RemoteOutcome o = *remote_outcome();
  for (int l = 0; l < 3; ++l) {
    lang_choose(LANG[l]);
    for (int kind = 0; kind < 6; ++kind) {
      RemoteOutcome shown = o;
      shown.seat = kind & 1;
      snprintf(shown.title, sizeof shown.title, "%s", "とても長い曲のなまえがここにはいりますよ、読めますか");
      shown.own.score = 1234560, shown.own.good = 1234, shown.own.ok = 1234, shown.own.bad = 1234, shown.own.rolls = 1234, shown.own.max_combo = 2468, shown.own.crown = kind % 4;
      shown.partner = shown.own, shown.partner.crown = 3 - kind % 4;
      shown.has_partner = kind < 2;
      shown.partner_state = kind == 3 ? REMOTE_PARTNER_LEFT : kind == 4 ? REMOTE_PARTNER_AWAY : o.partner_state;
      for (int i = 0; i < 2; ++i) snprintf(shown.seats[i].name, sizeof shown.seats[i].name, "%s", i ? "Katsu-no-namae-ga-nagai" : "どんちゃんのなまえ");
      remote_outcome_say(&shown);
      remote_result_place(&game.remote.result, remote_outcome(), &now(), 0);
      for (int i = 0; i < 20; ++i) draw();
      CHECK(picture() == picture());
      if (!s_shots.empty()) gfx_soft_save_png((s_shots + "/rows." + TONGUE[l] + "." + std::to_string(kind) + ".png").c_str());
    }
  }
  lang_choose(LANG_ZH);
  remote_outcome_say(&o);
}

// LinesAreClearOf: what stands over song select leaves its title, its boards and its hints alone.
static void lines() {
  static const int LANG[] = {LANG_ZH, LANG_EN, LANG_JA};
  static const char* const TONGUE[] = {"zh", "en", "ja"};
  meet(0);
  CHECK(until(on_select));
  wait(1);
  for (int l = 0; l < 3; ++l) {
    lang_choose(LANG[l]);
    remote_screen_say(&game.remote.screen, tr("只能选双方都能下载的在线歌曲。"));
    for (int i = 0; i < 20; ++i) draw();
    const std::vector<uint32_t> with = picture();
    game.remote.on = 0;  // the same without them
    const std::vector<uint32_t> bare = picture();
    game.remote.on = 1;
    int left = OTPV_SCREEN_W, top = OTPV_SCREEN_H, right = -1, bottom = -1;
    for (int y = 0; y < OTPV_SCREEN_H; ++y)
      for (int x = 0; x < OTPV_SCREEN_W; ++x)
        if (memcmp(&with[(size_t)(y * OTPV_SCREEN_W + x) * 3], &bare[(size_t)(y * OTPV_SCREEN_W + x) * 3], 12)) left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
    printf("     lines over song select, %s: %d,%d to %d,%d\n", TONGUE[l], left, top, right, bottom);
    CHECK(right >= 0 && left > 0 && right < OTPV_SCREEN_W - 1 && bottom < OTPV_SCREEN_H - 30);
    shot(std::string("lines.") + TONGUE[l]);
  }
  lang_choose(LANG_ZH);
}

// ---------------------------------------------------------------- who sits down is whole at once

struct Seen { int teal, red, purple, plate, bubble; };
static float light(float v) { return v <= 0.04045f * 255 ? v / 255 / 12.92f : powf((v / 255 + 0.055f) / 1.055f, 2.4f); }
static bool like(const float* p, float r, float g, float b) { return fabsf(p[0] - light(r)) < 0.03f && fabsf(p[1] - light(g)) < 0.03f && fabsf(p[2] - light(b)) < 0.03f; }
static Seen seen_at(int seat) {
  const float* const px = (const float*)gfx_soft_pixels();
  const float sx = (float)OTPV_SCREEN_W / 1920, sy = (float)OTPV_SCREEN_H / 1080;
  Seen s = {};
  for (int y = 0; y < (int)(800 * sy); ++y)
    for (int x = (int)((REMOTE_SEAT_X(seat) - 260) * sx); x < (int)((REMOTE_SEAT_X(seat) + 260) * sx); ++x) {
      const float* const p = px + (y * OTPV_SCREEN_W + x) * 3;
      const float dy = (float)y / sy;
      const int white = p[0] > 0.97f && p[1] > 0.97f && p[2] > 0.97f;
      if (dy > 145 && dy < 260) s.bubble += white;
      else if (dy > 690) s.plate += white;
      else if (dy > 330 && dy < 660) s.teal += like(p, 104, 191, 192), s.red += like(p, 249, 71, 40), s.purple += like(p, 200, 40, 220);
    }
  return s;
}

static struct Watch {
  int frames, own_gone, half, plain, late, first;  // the frame the partner was first seen in, -1
  double first_sec, first_told;
} w;
// Every frame of the remote room drawn, `sec` long: `own` the player's seat, `greets` whether the bubble belongs to it,
// `comes`: for longer until the partner is seen, on a machine with much else to do.
static void watch(double sec, int own, bool greets, bool guest = false, bool comes = false) {
  w = {}, w.first = -1;
  const double from = grpc_now(), told_from = s_told_sec;
  bool own_was = !guest;
  text_missing();
  while (w.first >= 0 || !comes ? grpc_now() < from + sec * SLOWER || (comes && w.frames < w.first + 20) : grpc_now() < from + 60) {
    turn();
    work_frame();
    draw();
    const std::string missed = text_missed();
    const int late = text_missing() + work_count(WORK_GLYPHS);  // the frame makes some itself here; on the console that takes too long
    if (!on(OTPV_SCREEN_REMOTE) || game_unseen(&game)) continue;
    w.late += late;
    if (late) printf("     late in frame %d: %d, not drawn whole:%s\n", w.frames, late, missed.c_str());
    if (r().view != REMOTE_VIEW_WAITING && r().view != REMOTE_VIEW_CHOOSING && r().view != REMOTE_VIEW_SETUP) continue;
    const Seen me = seen_at(own), other = seen_at(1 - own);
    const bool don = other.purple > 500, plain = other.red > 500 || other.teal > 500, plate = other.plate > 40, bubble = other.bubble > 500;
    if (getenv("OTPV_WATCH")) printf("     %4d %5.0f ms view %d: own %d/%d, other %d/%d/%d plate %d bubble %d, late %d\n", w.frames, (grpc_now() - from) * 1000, r().view, me.teal, me.red, other.teal, other.red, other.purple, other.plate, other.bubble, late);
    ++w.frames;
    own_was |= me.teal > 500 || me.red > 500;
    w.own_gone += own_was && me.teal < 500 && me.red < 500;
    w.plain += plain && !don;
    if (w.first < 0 && (don || plain || plate || bubble)) w.first = w.frames - 1, w.first_sec = grpc_now() - from, w.first_told = s_told_sec - told_from;
    if (w.first >= 0) w.half += !((don || plain) && plate && (bubble || !greets || r().view != REMOTE_VIEW_CHOOSING || r().met));
  }
  printf("     %d frames: own gone in %d, partner first in frame %d (%.0f ms), not whole in %d, plain in %d, %d characters not made ahead\n", w.frames, w.own_gone, w.first, w.first_sec * 1000, w.half, w.plain, w.late);
}

// The menu has been up long enough for its texts, and those of what comes after it, to be made ahead: with no cover
// before it here, a press in its first frame is quicker than any player's.
static void texts_ahead() {
  for (int went = 0; went < 40;) {  // remote_screen_ahead goes on to the next part once one is all there
    const int was = r().ahead;
    turn();
    work_frame();
    draw();
    went += r().ahead != was;
    usleep(1000);
  }
}

static void arrival() {
  text_start_thread();
  // The player waits, and somebody comes.
  s_look.after = 0.3;
  open_menu(0);
  texts_ahead();
  CHECK(press("create") && until([] { return in_view(REMOTE_VIEW_WAITING); }));
  watch(2, 0, true);
  CHECK(w.first < 0 && !w.own_gone && !w.late);
  shot("waiting");
  duo.partner_enters();
  watch(2, 0, true);
  CHECK(w.first > 0 && w.first_sec > 0.3 && !w.own_gone && !w.half && !w.plain && !w.late);
  shot("arrived");
  // The line breaks and is there again: both have stayed.
  duo.partner_connected(0);
  watch(0.5, 0, true);
  CHECK(w.first == 0 && !w.own_gone && !w.half && !w.late);
  duo.partner_connected(1);
  watch(0.5, 0, true);
  CHECK(w.first == 0 && !w.own_gone && !w.half && !w.late);
  duo.close("PARTNER_LEFT");
  watch(1, 0, true);
  CHECK(!w.late);
  // A look that never comes: they are the plain one of their side.
  s_look.after = 1000;
  open_menu(0);
  texts_ahead();
  CHECK(press("create") && until([] { return in_view(REMOTE_VIEW_WAITING); }));
  watch(2, 0, true);
  duo.partner_enters();
  watch(3.5, 0, true, false, true);
  CHECK(w.first > 0 && w.first_told > 1 && w.first_told < 2.5 && !w.own_gone && !w.half && w.plain && !w.late);
  // The partner sits there already.
  s_look.after = 0.3;
  open_menu(1);
  texts_ahead();
  duo.partner_there();
  CHECK(press("join"));
  type(NUMBER);
  watch(3, 1, true, true);
  CHECK(w.first >= 0 && !w.own_gone && !w.half && !w.plain && !w.late);
  // The song they take.
  CHECK(until([] { return in_view(REMOTE_VIEW_CHOOSING) && r().met; }));
  watch(1, 1, false);
  CHECK(!w.own_gone && !w.half && !w.late);
  pick(1);
  watch(1, 1, false);
  CHECK(w.first == 0 && !w.own_gone && !w.half && !w.plain && !w.late);
}

// ---------------------------------------------------------------- what stays

static void costs() {
  long after[4] = {0};
  for (int n = 0; n < 4; ++n) {
    if (!n) {
      to_result(0);
    } else {
      duo.partner_finishes(stats_bytes(1));
      CHECK(until([] { return works("again"); }, 5) && press("again") && said(REMOTE_SAY_AGAIN));
      duo.partner_again();
      pick(0, false), ready_both(), starts(), through_song();
    }
    wait(0.3);
    for (int i = 0; i < 300; ++i) draw();
    after[n] = gfx_soft_bytes();
    printf("     at result %d: %ld KB\n", n + 1, after[n] / 1024);
  }
  // Over twelve rounds it went between 20.0 and 21.4 MB, as the texts that were kept had it, and nowhere.
  CHECK(after[3] < std::min(after[0], std::min(after[1], after[2])) + 3 * 1024 * 1024);
}

static const struct { const char* name; void (*run)(); } PARTS[] = {
    {"playing", playing}, {"costs", costs}, {"keys", [] { touch = false, whole(0); }}, {"fingers", [] { touch = true, whole(1); touch = false; }}, {"result", ended}, {"loading", loading},
    {"looks", looks}, {"left", left}, {"setup", setting_up}, {"choosing", choosing}, {"lines", lines}, {"guest", guest}, {"arrival", arrival}};
enum { PART_COUNT = sizeof PARTS / sizeof *PARTS, AT_ONCE = SLOWER > 1 ? 2 : 4 };

// Songs take their time, so the parts run beside each other, each in a process and a folder of its own.
static int all_parts(char** argv) {
  std::map<pid_t, int> runs;
  int next = 0, bad = 0;
  while (next < PART_COUNT || !runs.empty()) {
    if (next < PART_COUNT && runs.size() < AT_ONCE) {
      const std::string dir = std::string(argv[1]) + "/" + PARTS[next].name;
      mkdir(dir.c_str(), 0755);
      setenv("OTPV_ONLY", PARTS[next].name, 1);
      const pid_t pid = fork();
      if (pid < 0) return 2;
      if (!pid) {
        if (!freopen((dir + "/log").c_str(), "w", stdout)) _exit(2);
        execl(argv[0], argv[0], dir.c_str(), argv[2], argv[3], argv[4], (char*)nullptr);
        _exit(2);
      }
      runs[pid] = next++;
      continue;
    }
    int status = 0;
    const pid_t pid = wait(&status);
    if (!runs.count(pid)) continue;
    bad += status != 0;
    std::ifstream log(std::string(argv[1]) + "/" + PARTS[runs[pid]].name + "/log");
    std::cout << log.rdbuf();
    if (status) std::cout << PARTS[runs[pid]].name << " ends with " << status << "\n";
    std::cout.flush();
    runs.erase(pid);
  }
  printf("%d parts, %d failed\n", PART_COUNT, bad);
  return bad != 0;
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  if (!getenv("OTPV_ONLY")) return all_parts(argv);
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  s_dir = argv[1];
  const std::string only = getenv("OTPV_ONLY");
  s_shots = getenv("OTPV_SHOTS") ? getenv("OTPV_SHOTS") : "";
  lang_choose(LANG_ZH);
  skin_set_root(argv[2]);
  don3d_set_root(argv[2]);
  stage_set_root(argv[4]);
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) gfx_font_load(i, (std::string(argv[3]) + "/" + FACES[i]).c_str());
  ui_font_load_table((std::string(argv[3]) + "/faces.bin").c_str());
  write("room.chart", CHART_TEXT);
  for (const auto& part : PARTS) {
    if (only != part.name) continue;
    s_part = part.name;
    const double from = grpc_now();
    const int had = failures;
    part.run();
    printf("%-10s %.1f s%s\n", part.name, grpc_now() - from, failures > had ? ", FAILED" : "");
  }
  remote_stop();
  game_fini(&game);
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
