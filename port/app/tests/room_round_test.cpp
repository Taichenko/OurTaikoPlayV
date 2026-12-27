// A round of a room as the game plays it (room_play.c, room_result.c and their places in game.c): the real session and
// its thread, with a room of five the test plays the server and the four others of. From the launch to the ranking and
// the round after it, with keys and with fingers; loads that fail, starts that come late, connections that break, rooms
// that end, players who go; what of it is drawn, in every language; what it costs, and that all of that comes back.
//   room_round_test <folder> <skin> <fonts> <stage>
#include <atomic>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

// The site's part of it is the test's: the song's files, the pictures, the score that goes up.
#define online_prepare site_prepare
#define online_prepare_state site_prepare_state
#define online_cancel_prepare site_cancel_prepare
#define online_submit site_submit
#define online_has_bests site_has_bests
#define online_picture site_picture
#include "../src/online.cpp"
#undef online_prepare
#undef online_prepare_state
#undef online_cancel_prepare
#undef online_submit
#undef online_has_bests
#undef online_picture

#include "../src/game.h"
#include "../src/pictures.h"
#include "../src/skin.h"
#include "../src/ui_font.h"
#include "../src/grpc_line.h"
#include "../src/stage.h"
#include "room_desk.h"
extern "C" {
#include "../src/draw.h"
#include "../src/game_parts.h"
#include "../src/text.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each
extern void gfx_soft_stats(const char* name);
extern long gfx_soft_bytes(void);
}

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)
static std::string s_dir;

static struct {
  OnlinePrepare files;
  std::string asked;  // online_id of the song
  int times, cancelled;
  int course, score_good;
  std::atomic<int> submitted;  // counted last, on the thread that sends: whoever sees it sees the rest
  int bests;
} web;
static std::map<std::string, std::string> portraits;
extern "C" {
void online_prepare(const OtpvSongEntry* song) { web.asked = song->online_id, ++web.times; }
void online_cancel_prepare(void) { ++web.cancelled, web.files.state = -1; }
void online_prepare_state(OnlinePrepare* out) { *out = web.files; }
int online_submit(const OtpvSongEntry* song, const OnlinePlay* play) {
  web.asked = song->online_id, web.course = play->course, web.score_good = play->good, ++web.submitted;
  return 1;
}
int online_has_bests(void) { return web.bests; }
int online_picture(const char* url, char* path, int size) {
  const auto at = portraits.find(url);
  if (at == portraits.end()) return -1;
  snprintf(path, (size_t)size, "%s", at->second.c_str());
  return 1;
}
}

// ---------------------------------------------------------------- the server

static std::vector<Bytes> s_told;  // whatever the room was told and was not asked about yet
static int told(int kind, Bytes* last = nullptr) {
  const std::vector<Bytes> more = told();
  s_told.insert(s_told.end(), more.begin(), more.end());
  int n = 0;
  for (size_t i = 0; i < s_told.size();) {
    if (kind_of(s_told[i]) != kind) { ++i; continue; }
    if (last) *last = s_told[i];
    s_told.erase(s_told.begin() + (long)i);
    ++n;
  }
  return n;
}
// The numbers of a PlayerStatus within a message, by field.
static MultiPlay play_of(const Bytes& m) {
  MultiPlay p = {};
  const std::string body = part_of(m, 1);
  int* const fields[] = {&p.score, &p.combo, &p.max_combo, &p.good, &p.ok, &p.bad, &p.drumroll, &p.gauge, &p.music_time_ms};
  if (kind_of(m) == MULTI_SAY_STATUS) {
    for (uint32_t i = 1; i <= 9; ++i) { const std::string v = part_of(m, i); *fields[i - 1] = v == "-" ? 0 : atoi(v.c_str()); }
    return p;
  }
  PbIn in = pb_in(body.data(), body.size());
  for (PbField f; pb_next(&in, &f);)
    if (f.field >= 1 && f.field <= 9) *fields[f.field - 1] = (int)f.number;
  return p;
}

// ---------------------------------------------------------------- the game

static OtpvGame game;
static std::vector<int> acts;
static OtpvSongEntry saved;
static int saved_slot, saved_times;
static int on_action(void*, OtpvActionType act, const char*, double, OtpvSongEntry* song, int slot, int, int, int) {
  acts.push_back(act);
  if (act == OTPV_ACT_SAVE_SCORE) saved = *song, saved_slot = slot, ++saved_times;
  return 0;
}
static int did(int act) {
  int n = 0;
  for (int a : acts) n += a == act;
  return n;
}
static int s_draws;  // one frame in so many is drawn, 0: none
static void draw() {
  skin_frame();
  text_frame();
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  game_render(&game);
}
static void turn(uint32_t pressed = 0, float dt = 1.f / 60) {
  static int turns;
  game_update(&game, dt, 0, 0, pressed);
  if (s_draws && ++turns % s_draws == 0) draw();
}
#if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer)
enum { WAIT_US = 4000 };  // what is waited for has threads of its own, and those are slow
#else
enum { WAIT_US = 200 };
#endif
static bool until(const std::function<bool()>& done, int frames = 4000, float dt = 1.f / 60) {
  for (int i = 0; i < frames; ++i, usleep(WAIT_US)) {
    turn(0, dt);
    if (done()) return true;
  }
  return false;
}
static void tap(int x, int y) {
  if (game_touch_drum(&game, x, y)) return;
  game_pointer(&game, OTPV_POINTER_DOWN, x, y), game_pointer(&game, OTPV_POINTER_UP, x, y);
}
static bool on(int screen) { return game.screen == screen && !game.cover; }
static const char* toast() { return room_toast_text(&game.room.toast); }
static std::string words(const char* code) {
  char text[256];
  room_error_text(code, text, sizeof text);
  return text;
}
static bool press(const char* key) {  // a plate of the rooms' screen
  const int i = plates_find(&game.room.ui, key);
  if (i < 0) return false;
  tap((int)game.room.ui.plates[i].x, (int)game.room.ui.plates[i].y);
  turn();
  return true;
}

// ---------------------------------------------------------------- the room of five

static const int NORMAL = 1, ONI = 3;
struct Player {
  std::string id, name, avatar;
  int course = ONI;
  bool connected = true, playing = true, loaded = false, finished = false, away = false, gone = false, picked = false, ready = false;
};
struct Round {
  int phase = MULTI_LOBBY, number = 0;
  int64_t left_ms = 0;
  std::vector<Player> players;
  Bytes extra;  // the song, the result
  Bytes bytes() const {
    static const char* const COURSES[] = {"Easy", "Normal", "Hard", "Oni", "Edit"};
    FakeRoom room;
    room.phase = phase, room.round = number, room.left_ms = left_ms, room.more = extra;
    room.members.clear();
    for (size_t i = 0; i < players.size(); ++i) {
      const Player& p = players[i];
      if (p.gone) continue;
      Bytes more = field(3, p.avatar);
      if (!p.connected) more += Bytes("\x28\x00", 2);  // which pb.h leaves out
      if (number) more += field(9, COURSES[p.course]);
      more += field(11, (int)p.loaded) + field(12, (int)(p.playing && phase >= MULTI_LOADING)) + field(13, (int)p.finished) + field(14, (int)p.away) + field(6, (int)p.picked) + field(10, (int)p.ready);
      room.members.push_back({p.id, p.name, (int)i, more});
    }
    return room.bytes();
  }
};
static Round five() {
  static const char* const NAMES[] = {"Don", "Katsu", "三郎", "Shiro", "Goro"};
  Round r;
  for (int i = 0; i < 5; ++i) {
    Player p;
    p.id = i ? std::string(32, (char)('a' + i)) : ME;
    p.name = NAMES[i];
    r.players.push_back(p);
  }
  return r;
}
static bool shows(const Round& r) {
  const unsigned before = game.room.now->rooms;
  push(r.bytes());
  return until([&] { return game.room.now->rooms != before; });
}
static Bytes status(const std::string& who, int score, int combo = 0, int gauge = 0, bool connected = true, bool finished = false) {
  return field(1, field(1, who) + field(2, field(1, score) + field(2, combo) + field(8, gauge)) + field(3, (int)connected) + field(4, (int)finished));
}
static bool statuses(const Bytes& all) {
  const unsigned before = game.room.now->status_times;
  push(field(4, all));
  return until([&] { return game.room.now->status_times != before; });
}
static Bytes ranked(int round, const Round& r, bool all_in = true) {
  Bytes rows;
  for (size_t i = 0; i < r.players.size(); ++i) {
    const Player& p = r.players[i];
    const Bytes play = field(1, 1234567 - (int)i * 100000) + field(3, 1234) + field(4, 1234) + field(5, 321) + field(6, 45) + field(7, 678) + field(8, 9000);
    rows += field(3, field(1, p.id) + field(2, p.name) + field(3, i % 2 ? "Normal" : "Oni") + field(4, i % 2 ? 4 : 8) + field(5, play) + field(6, (int)i + 1) + field(7, i == 0 ? MULTI_SUPER_STAR : i == 1 ? MULTI_MVP : MULTI_NO_AWARD) +
                         field(8, (int)(i < 3)) + field(9, (int)(i == 4 && all_in)) + field(10, (int)(i < 2)) + field(11, (int)(i == 0)) + field(12, (int)i) + field(13, p.avatar));
  }
  return field(12, field(1, round) + field(2, 5172835) + rows + field(6, "Room Song"));
}

static const char CHART_TEXT[] = "TITLE:Room Song\nSUBTITLE:--Together\nBPM:240\nOFFSET:0\nCOURSE:Normal\nLEVEL:4\n#START\n1111,\n1111,\n1111,\n1111,\n1111,\n1111,\n#END\n"
                                 "COURSE:Oni\nLEVEL:8\n#START\n1111,\n1111,\n1111,\n1111,\n1111,\n1111,\n#END\n";
static void write(const char* name, const char* text) {
  FILE* f = fopen((s_dir + "/" + name).c_str(), "wb");
  if (!f) { printf("cannot write %s\n", name); exit(2); }
  fputs(text, f);
  fclose(f);
}
static void files_ready(const char* chart = "room.chart") {
  web.files = {};
  web.files.state = 1;
  snprintf(web.files.tja_path, sizeof web.files.tja_path, "%s/%s", s_dir.c_str(), chart);
}

// In the room, on its screen, with nothing going on.
static void enter(const Round& room) {
  multi_stop();
  desk.dead = false;
  greet({welcome(), room.bytes()});
  if (game.screen != OTPV_SCREEN_ENTRY) {  // the game anew
    game_fini(&game);
    const OtpvCallbacks cb = {on_action, nullptr};
    game_init(&game, (s_dir + "/songs").c_str(), nullptr, nullptr, cb);
    game.screen = OTPV_SCREEN_ENTRY, game.cover = 0;
  }
  turn();
  game_open_room(&game);
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }));
  CHECK(press("create") && until([] { return game.room.now->status == MULTI_IN_ROOM; }));
  files_ready();
  web.asked = "", web.times = web.cancelled = web.submitted = web.bests = 0;
  acts.clear();
  saved_times = 0;
  for (int k = 1; k <= MULTI_SAY_UNPICK_SONG; ++k) told(k);
}
static Round loading(Round r, int number = 1) {  // the server has everybody load
  r.phase = MULTI_LOADING, r.number = number, r.left_ms = 60000;
  r.extra = song("fanmade", CHART, chart_json(CHART));
  for (Player& p : r.players) p.loaded = p.finished = false;
  CHECK(shows(r));
  return r;
}
static bool waits() { return game.screen == OTPV_SCREEN_PLAY && game.round.waiting; }
static bool plays() { return game.screen == OTPV_SCREEN_PLAY && game.song_running; }
static Round until_waiting() {  // the four others are there already
  Round r = loading(five());
  for (size_t i = 1; i < 5; ++i) r.players[i].loaded = true;
  CHECK(until(waits) && shows(r));
  return r;
}
static Round playing(Round r) {
  push(start_play(r.number));
  r.phase = MULTI_PLAYING, r.left_ms = 0;
  for (Player& p : r.players) p.loaded = true;
  push(r.bytes());
  CHECK(until(plays));
  return r;
}
static uint32_t drum(int key) { return (uint32_t)game.settings.keys[key]; }
// Strikes every note as it comes, all but the first `misses`, until the ending.
static void play_through(int misses = 0) {
  const OtpvSeat* s = &game.seats[0];
  for (int i = 0; i < 6000 && !game.ending_active; ++i) {
    uint32_t pressed = 0;
    for (int n = 0; n < s->chart.note_count; ++n)
      if (n >= misses && !s->chart.notes[n].state && fabs(s->chart.notes[n].time_ms - game.song_ms) < 9) pressed = drum(KEY_LEFT_DON);
    turn(pressed);
    if (i % 4 == 0) usleep(200);
  }
  CHECK(game.ending_active);
}

// ---------------------------------------------------------------- a whole round, and the one after it

static void whole() {
  Round r = five();
  enter(r);
  game.entry_auto_mode = 1, game.settings.judge_custom = 1;
  web.files.state = 0;
  // what a play from a folder, and practice, asked for is not the round's
  game.stage_ask.count = 2, game.stage_ask.seed = 7, game.keeps_picture = 1;
  snprintf(game.stage_ask.presets[1], sizeof game.stage_ask.presets[1], "MIKU");
  r = loading(r);
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }) && in_round(&game) && !game.room.up);
  CHECK(!game.stage_ask.seed && !game.keeps_picture && !game.stage_asked && !game.stage_chosen);
  CHECK(web.asked == CHART && web.times == 1 && !strcmp(song_played(&game)->title, "房间歌") && game.stage_ask.count == 1);
  // while it is fetched nothing is said, however long that is; the others get ready
  for (int i = 0; i < 300; ++i) turn();
  CHECK(game.screen == OTPV_SCREEN_LOADING && !told(MULTI_SAY_LOADED));
  web.files.state = 1;
  CHECK(until([] { return game.screen == OTPV_SCREEN_PLAY; }) && game.intro_curtain && !told(MULTI_SAY_LOADED));
  Bytes m;
  CHECK(game.stage_ask.mode == STAGE_SINGLE && game.stage_ask.count == 1 && !game.stage_ask.presets[0][0]);  // the chart names none
  CHECK(until(waits) && !game.intro_curtain && until([&] { return told(MULTI_SAY_LOADED, &m) == 1; }) && part_of(m, 1) == "1" && part_of(m, 2) == "-");
  CHECK(game.seats[0].chart.course_id == ONI && !game.seats[0].auto_play && !game.seats[0].played.judge_custom);
  // and there it stays: no clock, no music, nothing more said
  const double at = game.song_ms;
  for (int i = 0; i < 300; ++i) turn(i % 7 ? 0 : drum(KEY_LEFT_DON));
  CHECK(waits() && game.song_ms == at && !did(OTPV_ACT_RESUME_SONG) && !told(MULTI_SAY_LOADED) && !told(MULTI_SAY_STATUS) && !game.seats[0].good && !game.seats[0].bad);
  CHECK(game.round.card_count == 5 && game.round.cards[0].mine && !game.round.cards[1].loaded);
  r.players[0].loaded = r.players[1].loaded = true;
  CHECK(shows(r) && game.round.cards[1].loaded && !game.round.cards[2].loaded && waits());
  r = playing(r);
  CHECK(did(OTPV_ACT_RESUME_SONG) == 1 && !game.round.waiting);
  // what the room hears: no more than five times a second, and only news
  usleep(20000);
  told(MULTI_SAY_STATUS);
  int sent = 0, frames = 0;
  for (; frames < 600 && game.seats[0].good < 16; ++frames) {
    uint32_t pressed = 0;
    for (int n = 0; n < game.seats[0].chart.note_count; ++n)
      if (!game.seats[0].chart.notes[n].state && fabs(game.seats[0].chart.notes[n].time_ms - game.song_ms) < 9) pressed = drum(KEY_LEFT_DON);
    turn(pressed);
    usleep(500);
    sent += told(MULTI_SAY_STATUS, &m);
  }
  const MultiPlay heard = play_of(m);
  printf("     %d reports in %d frames of play, the last: score %d combo %d gauge %d at %d ms\n", sent, frames, heard.score, heard.combo, heard.gauge, heard.music_time_ms);
  CHECK(sent >= 10 && sent <= frames / 12 + 1 && heard.score > 0 && heard.good > 10 && heard.gauge > 0 && heard.music_time_ms > 0);
  play_through();
  CHECK(until([&] { return told(MULTI_SAY_FINISH, &m) == 1; }));
  const MultiPlay end = play_of(m);
  CHECK(end.score == game.seats[0].score && end.good == 24 && end.max_combo == 24 && part_of(m, 2) == (game.seats[0].res_clear ? "1" : "-"));
  told(MULTI_SAY_STATUS);
  CHECK(until([] { return on(OTPV_SCREEN_RESULT); }) && !told(MULTI_SAY_FINISH) && !told(MULTI_SAY_STATUS));
  // an ordinary play besides: it goes up, and the device keeps it for one whose bests are not known
  CHECK(until([] { return web.submitted == 1; }) && web.asked == CHART && web.course == ONI && web.score_good == 24);
  CHECK(saved_times == 1 && !strcmp(saved.online_id, CHART.c_str()) && saved.courses[saved_slot].course_id == ONI);
  CHECK(!told(MULTI_SAY_RETURNED) && in_round(&game));
  // the ranking is in before the player is
  r.phase = MULTI_RESULT, r.extra = ranked(1, r), r.left_ms = 20000;
  for (Player& p : r.players) p.finished = p.away = true;
  CHECK(shows(r) && game.screen == OTPV_SCREEN_RESULT);
  for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && !in_round(&game) && game.room.view == ROOM_VIEW_RESULT);
  CHECK(until([] { return told(MULTI_SAY_RETURNED) >= 1; }));
  CHECK(!skin_cached("result/background") && !skin_cached("game/gauge") && !skin_cached("rating/"));
  // off with it, and to see again from the lobby only
  CHECK(!strcmp(plates_focused(&game.room.ui), "ok") && press("ok") && game.room.view == ROOM_VIEW_ROOM && plates_find(&game.room.ui, "lastResult") < 0);
  r.phase = MULTI_LOBBY;
  for (Player& p : r.players) p.away = p.loaded = p.finished = false;
  CHECK(shows(r) && game.room.view == ROOM_VIEW_ROOM && press("lastResult") && game.room.view == ROOM_VIEW_RESULT);
  turn(OTPV_BTN_CROSS);
  CHECK(game.room.view == ROOM_VIEW_ROOM && !*toast());
  // once more
  acts.clear();
  web.files.state = 1;
  Round next = loading(r, 2);
  CHECK(until(waits) && game.round.round == 2 && web.times == 2);
  next = playing(next);
  play_through(24);
  CHECK(until([&] { return told(MULTI_SAY_FINISH, &m) == 1; }) && part_of(m, 2) == "-" && play_of(m).bad == 24 && play_of(m).score == 0);
  game.settings.judge_custom = 0, game.entry_auto_mode = 0;
}

// ---------------------------------------------------------------- from the lobby through song select and back

// A folder of the site's with two songs; the room's, which the test's chart belongs to, only when it is `listed`.
static void library(bool listed) {
  static int lists[2];
  songlib_free_search(game.songs, game.local_songs);
  free(game.songs), free(game.local_lists);
  game.local_lists = nullptr;
  game.songs = (OtpvSongEntry*)calloc(3, sizeof(OtpvSongEntry));
  game.local_songs = game.local_folders = 0;
  game.song_count = 2, game.folder_count = 1;
  memset(game.folders, 0, sizeof game.folders);
  snprintf(game.folders[0].title, sizeof game.folders[0].title, "Fanmade");
  game.folders[0].parent = -1, game.folders[0].genre = 1, game.folders[0].songs = lists, game.folders[0].song_count = 2;
  for (int i = 0; i < 2; ++i) {
    OtpvSongEntry& e = game.songs[i];
    lists[i] = i;
    snprintf(e.title, sizeof e.title, "Song %d", i);
    snprintf(e.online_id, sizeof e.online_id, "%s", (i && listed ? CHART : std::string(32, (char)('8' + i))).c_str());
    e.server = 1, e.genre_frame = 1, e.num_courses = 2;
    e.courses[0].course_id = NORMAL, e.courses[0].level = 4;
    e.courses[1].course_id = ONI, e.courses[1].level = 8, e.courses[1].best_score = 1000;
  }
  game.sel_song = 0;
}
static const WheelBoard* focus() { return wheel_focus(&game.wheel); }
static void to(int kind, int song = -1) {
  for (int i = 0; i <= game.wheel.count && (focus()->kind != kind || (song >= 0 && focus()->song != song)); ++i) {
    turn(OTPV_BTN_RIGHT);
    for (int k = 0; k < 12; ++k) turn();
  }
  for (int k = 0; k < 30; ++k) turn();
  CHECK(focus()->kind == kind && (song < 0 || focus()->song == song));
}
static void to_ranking() {
  for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && game.room.view == ROOM_VIEW_RESULT);
}
static void through_select(bool listed) {
  const RoomSelect& select = game.room_select;
  Round r = five();
  enter(r);
  library(listed);
  for (int number = 1; number <= 2; ++number) {
    acts.clear();
    saved_times = web.submitted = web.times = 0;
    r.phase = MULTI_SONG_SELECT, r.number = number, r.left_ms = 60000, r.extra = "";
    for (Player& p : r.players) p.picked = p.ready = p.away = p.finished = p.loaded = false, p.course = ONI;
    CHECK(shows(r) && until([] { return on(OTPV_SCREEN_SELECT); }) && select.on && !in_round(&game));
    // the second time the wheel is where it was, on the song that was played when the game has it
    if (number == 1) to(WHEEL_FOLDER), turn(OTPV_BTN_CIRCLE);
    for (int i = 0; i < 40; ++i) turn();
    CHECK(game.wheel.open_count == 1 && (number == 1 || !listed || (focus()->kind == WHEEL_SONG && focus()->song == 1)));
    to(WHEEL_SONG, listed ? 1 : 0);
    turn(OTPV_BTN_CIRCLE);
    CHECK(select.waiting && until([] { return told(MULTI_SAY_PICK_SONG) == 1; }));
    for (Player& p : r.players) p.picked = true;
    r.phase = MULTI_SONG_DRAW, r.left_ms = 6000, r.extra = song("fanmade", CHART, chart_json(CHART));
    CHECK(shows(r) && until([&] { return select.drawing != 0; }));
    r.phase = MULTI_COURSE, r.left_ms = 60000;
    CHECK(shows(r) && until([&] { return select.courses && game.select_phase == 2 && game.sel_ms - game.wheel.chosen_at > 1000; }));
    CHECK(game.sel_song == game.song_count && !strcmp(game.songs[game.sel_song].title, "房间歌") && game.songs[game.sel_song].courses[1].best_score == (!listed ? 0 : number == 1 ? 1000 : game.songs[1].courses[1].best_score));
    // AUTO cannot be had here. That and practice on all the same, and another speed: of these the round has the speed
    OtpvSeat* const seat = &game.seats[0];
    seat->diff_focus = -1;
    turn(OTPV_BTN_CIRCLE);
    CHECK(seat->option_open && seat->option_row == 1);
    turn(OTPV_BTN_UP), turn(OTPV_BTN_RIGHT);
    CHECK(seat->option_row == 0 && !seat->auto_play);
    tap(350, 640);
    CHECK(seat->option_row == 0 && !seat->auto_play);
    seat->auto_play = 1;
    turn(OTPV_BTN_DOWN), turn(OTPV_BTN_RIGHT);
    const int speed = seat->opt_speed;
    CHECK(speed != 10);
    turn(OTPV_BTN_CROSS);
    for (int i = 0; i < 30; ++i) turn();
    game.practice_mode = 1;
    seat->diff_focus = ONI;
    turn(OTPV_BTN_CIRCLE);
    game.voice_playing = 0;
    CHECK(until([] { return told(MULTI_SAY_SET_READY) == 1; }) && select.waiting && seat->auto_play);
    // the room has another course for the player than the cursor: that one counts
    r.players[0].course = number == 1 ? ONI : NORMAL, r.players[0].ready = true;
    CHECK(shows(r));
    r.phase = MULTI_LOADING;
    push(r.bytes());
    bool roamed = false;
    CHECK(until([&] { return roamed |= game.screen == OTPV_SCREEN_ROOM || game.cover_to == OTPV_SCREEN_ROOM && game.cover, game.screen == OTPV_SCREEN_LOADING; }) && !roamed);
    CHECK(!game.round.over_room && web.asked == CHART && !told(MULTI_SAY_LOADED));
    CHECK(until(waits) && !select.on && until([] { return told(MULTI_SAY_LOADED) == 1; }));
    CHECK(!seat->auto_play && !game.practice_mode && seat->opt_speed == speed && seat->chart.course_id == r.players[0].course);
    CHECK(!skin_cached("song_select/box/bar_song") && game.room.now->room.phase == MULTI_LOADING);
    r = playing(r);
    CHECK(!seat->auto_play && !seat->good);
    play_through();
    CHECK(seat->good == 24 && until([] { return told(MULTI_SAY_FINISH) == 1; }) && until([] { return on(OTPV_SCREEN_RESULT); }));
    CHECK(until([] { return web.submitted == 1; }) && web.course == r.players[0].course && web.score_good == 24);
    CHECK(saved_times == 1 && !strcmp(saved.online_id, CHART.c_str()) && saved.courses[saved_slot].course_id == r.players[0].course);
    if (listed && number == 1) CHECK(seat->res_high_diff == seat->score - 1000);
    r.phase = MULTI_RESULT, r.extra = ranked(number, r), r.left_ms = 20000;
    for (Player& p : r.players) p.finished = p.away = true;
    CHECK(shows(r));
    to_ranking();
    r.players[0].away = false;
    r.phase = MULTI_LOBBY;
    CHECK(shows(r) && press("ok") && game.room.view == ROOM_VIEW_ROOM);
  }
  // A course nobody can give, from song select: said there, and the player goes back to the room.
  for (Player& p : r.players) p.picked = p.ready = p.away = p.finished = p.loaded = false;
  r.phase = MULTI_SONG_SELECT, r.number = 3, r.extra = "";
  CHECK(shows(r) && until([] { return on(OTPV_SCREEN_SELECT); }));
  r.phase = MULTI_LOADING, r.players[0].course = 4, r.extra = song("fanmade", CHART, chart_json(CHART));
  Bytes m;
  CHECK(shows(r) && until([&] { return told(MULTI_SAY_LOADED, &m) == 1; }) && part_of(m, 2) == "COURSE_MISSING" && toast() == words("COURSE_MISSING"));
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && !in_round(&game) && !select.on);
  // Files that do not come, from there as well.
  r.phase = MULTI_SONG_SELECT, r.number = 4, r.extra = "";
  CHECK(shows(r) && until([] { return on(OTPV_SCREEN_SELECT); }));
  web.files.state = -1;
  to(WHEEL_SEARCH), turn(OTPV_BTN_CIRCLE);
  CHECK(game.search.open);
  r.phase = MULTI_LOADING, r.players[0].course = ONI, r.extra = song("fanmade", CHART, chart_json(CHART));
  CHECK(shows(r) && until([&] { return told(MULTI_SAY_LOADED, &m) == 1; }) && part_of(m, 2) == "DOWNLOAD_FAILED");
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && !select.on && !game.search.open && !skin_cached("song_select/"));
  // Out of the room, and song select is the ordinary one.
  r.phase = MULTI_LOBBY;
  CHECK(shows(r));
  turn(OTPV_BTN_CROSS), turn(OTPV_BTN_CROSS);
  CHECK(until([] { return game.room.view == ROOM_VIEW_MENU; }));
  turn(OTPV_BTN_CROSS);
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY); }) && game.sel_song < game.song_count);
  for (const char* of : {"song_select/", "result/", "game/", "global/rainbow_transition/"}) CHECK(!skin_cached(of));
  CHECK(skin_cached("multi/") == skin_cached("multi/entry_board"));
  switch_scene(&game, OTPV_SCREEN_SELECT);
  CHECK(until([] { return on(OTPV_SCREEN_SELECT); }) && !select.on && !in_round(&game) && game.wheel.count > 0 && game.sel_song < game.song_count);
}

// ---------------------------------------------------------------- starts

static void starts() {
  // the others were quicker: the round has begun when this player is there, and it begins at once
  enter(five());
  Round r = loading(five());
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }));
  push(start_play(1));
  r.phase = MULTI_PLAYING;
  CHECK(shows(r) && game.screen == OTPV_SCREEN_LOADING);
  CHECK(until(plays) && game.song_ms < 100 && until([] { return told(MULTI_SAY_LOADED) == 1; }));

  // the start of another round is not this one's
  enter(five());
  r = until_waiting();
  push(start_play(7));
  for (int i = 0; i < 60; ++i) turn(), usleep(300);
  CHECK(waits());
  // the room's word that it plays will do
  r.phase = MULTI_PLAYING;
  CHECK(shows(r) && until(plays));

  // others could not load: the room calls it off
  enter(five());
  r = until_waiting();
  push(notice("LOAD_FAILED"));
  r.phase = MULTI_LOBBY;
  push(r.bytes());
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && !did(OTPV_ACT_RESUME_SONG) && !in_round(&game) && game.room.view == ROOM_VIEW_ROOM && toast() == words("LOAD_FAILED"));
  // and this one is not begun again, but the next is
  r = loading(r, 1);
  for (int i = 0; i < 30; ++i) turn();
  CHECK(on(OTPV_SCREEN_ROOM));
  r = loading(r, 2);
  CHECK(until(waits) && game.round.round == 2);
  // this player is left out of it
  r.players[0].playing = false;
  CHECK(shows(r) && until([] { return on(OTPV_SCREEN_ROOM); }));

  // one who does not play in it stays where they are
  enter(five());
  r = five();
  r.players[0].playing = false;
  loading(r);
  for (int i = 0; i < 60; ++i) turn();
  CHECK(on(OTPV_SCREEN_ROOM) && !in_round(&game) && !told(MULTI_SAY_LOADED));
}

static bool refused(const char* code) {
  Bytes m;
  return until([&] { return told(MULTI_SAY_LOADED, &m) == 1; }) && part_of(m, 1) == "-" && part_of(m, 2) == code;
}
static void failures_to_load() {
  // the files do not come
  enter(five());
  web.files.state = 0;
  Round r = loading(five());
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }));
  web.files.state = -1;
  CHECK(refused("DOWNLOAD_FAILED"));
  int frames = 0;
  CHECK(until([&] { return ++frames, game.screen == OTPV_SCREEN_ROOM; }) && frames > 170 && !did(OTPV_ACT_START_SONG));
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && !in_round(&game) && !told(MULTI_SAY_LOADED));
  // or are given up
  web.files.state = 0;
  r = loading(r, 2);
  CHECK(until([] { return game.screen == OTPV_SCREEN_LOADING; }));
  turn(OTPV_BTN_CROSS);
  CHECK(web.cancelled == 1 && refused("DOWNLOAD_FAILED") && until([] { return on(OTPV_SCREEN_ROOM); }));
  // or are no chart
  files_ready("none.chart");
  r = loading(r, 3);
  CHECK(refused("CHART_LOAD_FAILED") && until([] { return on(OTPV_SCREEN_ROOM); }) && !told(MULTI_SAY_LOADED));
  // a course the song has not, a source this game does not know, a chart nobody has: said at once
  files_ready();
  const int times = web.times;
  r.players[0].course = 4;
  r = loading(r, 4);
  CHECK(refused("COURSE_MISSING") && toast() == words("COURSE_MISSING") && on(OTPV_SCREEN_ROOM));
  r.players[0].course = ONI;
  r.number = 5, r.extra = song("elsewhere", CHART, "");
  CHECK(shows(r) && refused("SOURCE_UNKNOWN") && toast() == words("SOURCE_UNKNOWN"));
  r.number = 6, r.extra = song("fanmade", std::string(32, 'd'), "");
  CHECK(shows(r) && refused("CHART_NOT_FOUND") && on(OTPV_SCREEN_ROOM) && !in_round(&game) && web.times == times);
  CHECK(shows(r) && !told(MULTI_SAY_LOADED));
}

// ---------------------------------------------------------------- broken connections, and rooms that end

static void breaks() {
  // lost for five seconds in the middle: the play goes on, and the room hears of it again
  enter(five());
  Round r = playing(until_waiting());
  greet({welcome(), r.bytes()});
  desk.dead = true;
  cut("CONNECTION_LOST");
  CHECK(until([] { return game.room.now->status == MULTI_RECONNECTING; }) && !strcmp(toast(), tr("连接中断，正在重连…")));
  const double from = grpc_now(), song = game.song_ms;
  told(MULTI_SAY_STATUS);
  for (int i = 0; grpc_now() - from < 5; ++i) turn(0, 1.f / 600), usleep(3000);
  CHECK(plays() && game.song_ms > song + 1000 && game.room.now->status == MULTI_RECONNECTING && game.round.card_count == 5 && !told(MULTI_SAY_STATUS));
  desk.dead = false;
  int turns = 0;
  for (const double by = grpc_now() + 15; grpc_now() < by && game.room.now->status != MULTI_IN_ROOM; usleep(2000)) turn(0, 0.0001f), ++turns;
  printf("     back after %.1f s\n", grpc_now() - from);
  CHECK(game.room.now->status == MULTI_IN_ROOM && plays() && toast() == words("RECONNECTED"));
  play_through();
  Bytes m;
  CHECK(until([&] { return told(MULTI_SAY_FINISH, &m) == 1; }) && told(MULTI_SAY_LOADED) == 1);

  // lost while the others are waited for: being ready is said again, and the start comes with the room
  enter(five());
  r = until_waiting();
  CHECK(until([] { return told(MULTI_SAY_LOADED) == 1; }));
  greet({welcome(), r.bytes()});
  cut("CONNECTION_LOST");
  CHECK(until([] { return game.room.now->status == MULTI_RECONNECTING; }) && waits());
  CHECK(until([] { return told(MULTI_SAY_LOADED) == 1; }, 20000, 0.001f) && waits());
  r.phase = MULTI_PLAYING;
  CHECK(shows(r) && until(plays));
  // lost as the song ends: the score is said again, once
  greet({welcome(), r.bytes()});
  desk.dead = true;
  cut("CONNECTION_LOST");
  CHECK(until([] { return game.room.now->status == MULTI_RECONNECTING; }));
  play_through();
  CHECK(!told(MULTI_SAY_FINISH));
  desk.dead = false;
  CHECK(until([&] { return told(MULTI_SAY_FINISH, &m) == 1; }, 20000, 0.0001f) && play_of(m).score == game.seats[0].score && game.seats[0].score > 0);
  for (int i = 0; i < 30; ++i) turn(0, 0.0001f), usleep(1000);
  CHECK(!told(MULTI_SAY_FINISH));
}

static void ends() {
  for (const char* code : {"KICKED", "ROOM_CLOSED"}) {
    // while the others are waited for: back to the menu, which says why
    enter(five());
    until_waiting();
    push(closed(code));
    CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && game.room.view == ROOM_VIEW_MENU && game.room.message == words(code) && !did(OTPV_ACT_RESUME_SONG));
    // in the middle: a toast, and the song is played to its end and kept
    enter(five());
    playing(until_waiting());
    push(closed(code));
    CHECK(until([] { return game.room.now->status == MULTI_OUT; }) && toast() == words(code) && plays() && game.round.card_count == 5);
    play_through();
    CHECK(until([] { return on(OTPV_SCREEN_RESULT); }) && !told(MULTI_SAY_FINISH) && until([] { return web.submitted == 1; }));
    for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
    CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && game.room.view == ROOM_VIEW_MENU && game.room.message == words(code));
  }
  // over with its ranking told: that is shown first
  enter(five());
  Round r = playing(until_waiting());
  play_through();
  r.phase = MULTI_RESULT, r.extra = ranked(1, r);
  CHECK(shows(r));
  push(closed("ROOM_CLOSED"));
  CHECK(until([] { return on(OTPV_SCREEN_RESULT); }));
  for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && game.room.view == ROOM_VIEW_RESULT && plates_find(&game.room.ui, "stamps") < 0);
  CHECK(press("ok") && game.room.view == ROOM_VIEW_MENU && game.room.message == words("ROOM_CLOSED"));
}

// ---------------------------------------------------------------- the way out

static void leaving(bool fingers) {
  const auto ask = [&] {
    if (fingers) tap(54, 26), turn();
    else turn(OTPV_BTN_START);
  };
  game.settings.drum_pad = fingers;
  enter(five());
  game.settings.drum_pad = fingers;
  until_waiting();
  ask();
  CHECK(waits() && !strcmp(toast(), TRC("play", "再按一次退出房间。")) && !told(MULTI_SAY_LEAVE));
  for (int i = 0; i < 190; ++i) turn();
  ask();
  CHECK(waits() && !told(MULTI_SAY_LEAVE));  // too late to be the second time
  ask();
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && told(MULTI_SAY_LEAVE) == 1 && game.room.view == ROOM_VIEW_MENU && !game.room.message[0] && !did(OTPV_ACT_RESUME_SONG));

  enter(five());
  playing(until_waiting());
  // no pause and no other try
  if (game.settings.keys[KEY_RESTART]) turn(drum(KEY_RESTART));
  CHECK(!game.cover && plays());
  const int hits = game.seats[0].good + game.seats[0].ok + game.seats[0].bad;
  ask();
  CHECK(!game.paused && plays() && !strcmp(toast(), TRC("play", "再按一次退出房间。")) && game.seats[0].good + game.seats[0].ok + game.seats[0].bad == hits);
  const double at = game.song_ms;
  turn();
  CHECK(game.song_ms > at);
  if (fingers) {
    const int now = game_drum_now(&game);
    CHECK(now && !game_drum_sound(now, 54, 26) && !game_drum_sound(now, 2, 2) && game_drum_sound(now, 960, 900) == 1);
    // the lane goes with no finger here, whatever practice left behind
    const double before = game.song_ms;
    game.practice_mode = 1;
    game_touch_drum(&game, 1500, 370);
    for (int x = 1500; x > 700; x -= 40) {
      CHECK(!game_lane_slid(&game, 1500, 370, x, 370));
      turn();
    }
    game_pointer(&game, OTPV_POINTER_DOWN, 1500, 370);
    for (int x = 1500; x > 700; x -= 40) game_pointer(&game, OTPV_POINTER_MOVE, x, 370), turn();
    game_pointer(&game, OTPV_POINTER_UP, 700, 370);
    game.practice_mode = 0;
    CHECK(!game.practice.dragging && !game.paused && plays() && game.song_ms > before);
  }
  acts.clear();
  ask();
  CHECK(game.cover && did(OTPV_ACT_STOP_SONG) == 1 && until([] { return on(OTPV_SCREEN_ROOM); }) && told(MULTI_SAY_LEAVE) == 1 && !told(MULTI_SAY_FINISH) && !*toast());
  CHECK(game.room.view == ROOM_VIEW_MENU && !game.paused && !in_round(&game) && !web.submitted && desk.open == 0);

  // not once it is over
  enter(five());
  playing(until_waiting());
  play_through();
  ask(), ask(), ask();
  CHECK(!told(MULTI_SAY_LEAVE) && until([] { return on(OTPV_SCREEN_RESULT); }) && !told(MULTI_SAY_LEAVE));
  game.settings.drum_pad = 0;
}

static void single_play_pauses() {  // as ever, with what a round has put in its place left out
  enter(five());
  until_waiting();
  turn(OTPV_BTN_START), turn(OTPV_BTN_START);
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }));
  turn(OTPV_BTN_CROSS);
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY); }));
  game.sel_song = game.seats[0].sel_course = 0;
  start_song(&game);
  CHECK(until(plays));
  game.settings.drum_pad = 1;
  CHECK(game_drum_sound(game_drum_now(&game), 2, 2) == 2 && game_drum_sound(game_drum_now(&game), 60, 36) == 0);
  game.settings.drum_pad = 0;
  turn(OTPV_BTN_START);
  CHECK(game.paused && !in_round(&game));
}

// ---------------------------------------------------------------- who is ahead

static void standings() {
  enter(five());
  Round r = five();
  r.players[1].course = NORMAL;
  r = loading(r);
  CHECK(until(waits));
  r = playing(r);
  const auto id = [&](int i) { return r.players[(size_t)i].id; };
  // two with the same score share a place, and the next has the one after both
  CHECK(statuses(status(id(1), 5000, 9, 7000) + status(id(2), 5000, 10, 7000) + status(id(3), 100, 0, 0) + status(id(4), 9000, 300, 10000)));
  CHECK(game.round.cards[1].clear_points == 7000 && game.round.cards[2].clear_points == 8000);
  CHECK(!strcmp(game.round.cards[0].id, ME.c_str()) && !strcmp(game.round.cards[4].name, "Goro"));  // they keep the room's order
  draw();
  gfx_soft_save_png((s_dir + "/standings.png").c_str());
  // one drops, one is through; one goes altogether, and the row closes up
  CHECK(statuses(status(id(1), 5000, 0, 7000, false) + status(id(4), 9000, 0, 10000, true, true)));
  turn(), draw();
  gfx_soft_save_png((s_dir + "/dropped.png").c_str());
  r.players[2].gone = true;
  CHECK(shows(r) && game.round.card_count == 4 && !strcmp(game.round.cards[2].name, "Shiro") && plays());
  turn(), draw();
  gfx_soft_save_png((s_dir + "/gone.png").c_str());
  // a room that is at another round already does not take the cards away
  r.number = 2;
  for (Player& p : r.players) p.playing = false;
  CHECK(shows(r) && game.round.card_count == 4 && plays());
}

// The library's own entry of the song keeps the best, whatever order its courses are in there.
static void bests() {
  enter(five());
  OtpvSongEntry* songs = (OtpvSongEntry*)malloc(sizeof(OtpvSongEntry) * (size_t)(game.song_count + 2));
  memcpy(songs, game.songs, sizeof(OtpvSongEntry) * (size_t)game.song_count);
  OtpvSongEntry* mine = &songs[game.song_count];
  *mine = songs[0];
  Round r = until_waiting();
  *mine = *song_played(&game);
  mine->courses[0] = song_played(&game)->courses[1], mine->courses[1] = song_played(&game)->courses[0];
  mine->courses[0].best_score = 1000;
  free(game.songs);
  game.songs = songs;
  ++game.song_count;
  playing(r);
  play_through();
  CHECK(until([] { return on(OTPV_SCREEN_RESULT); }));
  CHECK(game.seats[0].res_high_diff == game.seats[0].score - 1000 && saved_times == 1 && saved_slot == 0 && saved.courses[0].course_id == ONI && saved.courses[0].best_score == 1000);
}

// ---------------------------------------------------------------- how it looks, and what it costs

static float before[960 * 544][3];
static int outside;
static void inside(const char* what, float x0, float y0, float x1, float y1) {
  const float(*now)[3] = (const float(*)[3])gfx_soft_pixels();
  int out = 0;
  for (int i = 0; i < 960 * 544; ++i) {
    if (!memcmp(now[i], before[i], sizeof now[i])) continue;
    const float x = (float)(i % 960) + 0.5f, y = (float)(i / 960) + 0.5f;
    out += x < DSX(x0) || x > DSX(x1) || y < DSY(y0) || y > DSY(y1);
  }
  if (out) ++outside, printf("     %s (%s): %d pixels outside\n", what, lang_code(), out);
}
static void clean() {
  text_frame();
  gfx_soft_clear(OTPV_RGB(40, 90, 120));
  memcpy(before, gfx_soft_pixels(), sizeof before);
}
static void shot(const char* name) {
  for (int i = 0; i < 25; ++i) turn(0, 0), draw(), usleep(4000);  // the portraits come from their threads
  CHECK(gfx_soft_save_png((s_dir + "/" + name + "_" + lang_code() + ".png").c_str()));
}
static void looks() {
  const std::string wide = "一位名字特别特别特别特别特别特别特别特别特别长的玩家", letters(80, 'W');
  for (int l = 0; l < LANGUAGES; ++l) {
    Round r = five();
    for (size_t i = 0; i < 5; ++i) {
      r.players[i].name = i % 2 ? letters : wide;
      if (i != 3) r.players[i].avatar = "https://p.test/" + std::to_string(i), portraits[r.players[i].avatar] = s_dir + "/portrait.png";
    }
    enter(r);
    lang_choose(l);
    r = loading(r);
    CHECK(until(waits));
    r.players[1].loaded = r.players[3].loaded = true;
    CHECK(shows(r));
    turn();
    shot("waiting");
    r = playing(r);
    Bytes all;
    for (int i = 1; i < 5; ++i) all += status(r.players[(size_t)i].id, 1234567 - i, 1234, 10000 - i * 2400, i != 3, i == 4);
    CHECK(statuses(all));
    for (int i = 0; i < 60; ++i) turn();
    shot("playing");
    // five begin past the judge counter, and a long title past the five; fewer stay in the middle
    snprintf(game.round.song.title, sizeof game.round.song.title, "%s", std::string(60, 'M').c_str());
    CHECK(room_play_cards_end(&game.round, 0) == 1430 && room_play_cards_end(&game.round, 592) == 1492);
    RoomPlay fewer = game.round;
    fewer.card_count = 4;
    CHECK(room_play_cards_end(&fewer, 592) == room_play_cards_end(&fewer, 0));
    game.own.judge_counter = 1, game.seats[0].good = 1234, game.seats[0].rolls = 1234;
    draw();
    shot("counter");
    turn(OTPV_BTN_START);
    shot("leave");
    // each part by itself: it keeps to its place
    outside = 0;
    RoomPlay one = game.round;
    for (int i = 0; i < 5; ++i) {
      one = game.round;
      one.card_count = 1, one.cards[0] = game.round.cards[i], one.cards[0].mine = 0, one.waiting = 0;
      clean();
      room_play_draw(&one, &game.room, 0);
      // the plate that leaves is at its own
      const float(*now)[3] = (const float(*)[3])gfx_soft_pixels();
      for (int y = 0; y < 40; ++y) memcpy(before[y * 960], now[y * 960], sizeof(float) * 3 * 54);
      inside("a card", 980 - 86 - 1, 12 - 1, 980 + 86 + 1, 216 + 1);
    }
    one = game.round;
    one.card_count = 0, one.waiting = 1;
    clean();
    room_play_draw(&one, &game.room, 0);
    const float(*now)[3] = (const float(*)[3])gfx_soft_pixels();
    for (int y = 0; y < 40; ++y) memcpy(before[y * 960], now[y * 960], sizeof(float) * 3 * 54);
    inside("what is waited for", 960 - 491, 604, 960 + 491, 716);
    play_through();
    CHECK(until([] { return on(OTPV_SCREEN_RESULT); }));
    r.phase = MULTI_RESULT, r.extra = ranked(1, r), r.left_ms = 25000;
    CHECK(shows(r));
    for (int i = 0; i < 1200 && !game.seats[0].res_seq.message_done; ++i) turn();
    shot("result");
    for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
    CHECK(until([] { return on(OTPV_SCREEN_ROOM); }) && game.room.view == ROOM_VIEW_RESULT);
    push(stamp(r.players[1].id, 3));
    for (int i = 0; i < 60; ++i) turn(), usleep(300);
    shot("ranking");
    CHECK(press("stamps"));
    shot("ranking_stamps");
    turn(OTPV_BTN_CROSS);
    press("ok");
    r.phase = MULTI_LOBBY;
    CHECK(shows(r));
    shot("lobby_again");
    CHECK(outside == 0);
  }
  lang_choose(LANG_ZH);
}

static void costs() {
  Round r = five();
  for (size_t i = 0; i < 5; ++i) r.players[i].avatar = "https://p.test/" + std::to_string(i), portraits[r.players[i].avatar] = s_dir + "/portrait.png";
  // the same song alone, for comparison
  enter(r);
  for (int i = 0; i < 40; ++i) turn();
  const long room = gfx_soft_bytes();
  r = loading(r);
  CHECK(until(waits));
  r = playing(r);
  Bytes all;
  for (int i = 1; i < 5; ++i) all += status(r.players[(size_t)i].id, 200000 + i, 100, 9000, true, i == 4);
  CHECK(statuses(all));
  for (int i = 0; i < 120; ++i) turn();
  draw();
  const long with = gfx_soft_bytes();
  gfx_soft_stats("a round of five");
  const int cards = game.round.card_count;
  const int number = game.round.round;
  game.round.round = 0;  // for a frame the same play without the room
  const OtpvSongEntry kept = game.songs[game.sel_song];
  game.songs[game.sel_song] = game.round.song;
  draw();
  gfx_soft_stats("the same alone");
  game.songs[game.sel_song] = kept;
  game.round.round = number;
  long own = 0;
  for (int i = 0; room_play_picture(i); ++i) {
    const GfxTexture* t = skin_get(room_play_picture(i));
    CHECK(t);
    if (t) own += (long)((gfx_texture_width(t) + 7) & ~7) * gfx_texture_height(t) * 4;
  }
  const long photos = 5L * PICTURE_CARD_W * PICTURE_CARD_H * 4;
  printf("     the rooms' screen %ld KB, the round %ld KB, of which the scoreboard %ld KB: %ld KB of pictures and %ld KB of players for %d cards\n", room / 1024, with / 1024,
         (own + photos) / 1024, own / 1024, photos / 1024, cards);
  CHECK(own + photos < 512 * 1024);
  play_through();
  CHECK(until([] { return on(OTPV_SCREEN_RESULT); }));
  for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
  CHECK(until([] { return on(OTPV_SCREEN_ROOM); }));
  const long again = gfx_soft_bytes();
  printf("     back in the room %ld KB\n", again / 1024);
  // round after round it stays there, by way of song select too
  long third = 0;
  for (int n = 2; n <= 5; ++n) {
    if (n > 3) {
      r.phase = MULTI_SONG_SELECT, r.number = n, r.extra = "";
      CHECK(shows(r) && until([] { return on(OTPV_SCREEN_SELECT); }));
      for (int i = 0; i < 60; ++i) turn();
    }
    r = loading(r, n);
    CHECK(until(waits));
    r = playing(r);
    play_through();
    CHECK(until([] { return on(OTPV_SCREEN_RESULT); }));
    for (int i = 0; i < 1200 && game.screen == OTPV_SCREEN_RESULT; ++i) turn(i % 30 ? 0 : OTPV_BTN_CIRCLE);
    CHECK(until([] { return on(OTPV_SCREEN_ROOM); }));
    if (n == 4) third = gfx_soft_bytes();
  }
  printf("     and after five rounds %ld KB\n", gfx_soft_bytes() / 1024);
  CHECK(labs(gfx_soft_bytes() - third) < 64 * 1024);
  turn(OTPV_BTN_CROSS), turn(OTPV_BTN_CROSS);
  CHECK(until([] { return game.room.view == ROOM_VIEW_MENU; }));
  turn(OTPV_BTN_CROSS);
  CHECK(until([] { return on(OTPV_SCREEN_ENTRY); }) && skin_cached("multi/") == skin_cached("multi/entry_board") && !skin_cached("result/") && !skin_cached("song_select/") && !skin_cached("game/"));
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  s_dir = argv[1];
  const std::string only = getenv("OTPV_ONLY") ? getenv("OTPV_ONLY") : "";
  lang_choose(LANG_ZH);
  skin_set_root(argv[2]);
  stage_set_root(argv[4]);
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) gfx_font_load(i, (std::string(argv[3]) + "/" + FACES[i]).c_str());
  ui_font_load_table((std::string(argv[3]) + "/faces.bin").c_str());
  gfx_soft_clear(OTPV_RGB(40, 120, 200));
  gfx_rect(300, 100, 360, 344, OTPV_RGB(250, 220, 60));
  gfx_soft_save_png((s_dir + "/portrait.png").c_str());
  mkdir((s_dir + "/songs").c_str(), 0755);
  write("room.chart", CHART_TEXT), write("none.chart", "TITLE:x\n"), write("songs/local.tja", CHART_TEXT);
  multi_use(&FAKE);
  const OtpvCallbacks cb = {on_action, nullptr};
  game_init(&game, (s_dir + "/songs").c_str(), nullptr, nullptr, cb);
  game.screen = OTPV_SCREEN_ENTRY, game.cover = 0;
  const struct { const char* name; std::function<void()> run; } PARTS[] = {
      {"whole", whole}, {"select", [] { through_select(true); }}, {"chance", [] { through_select(false); }}, {"starts", starts}, {"failures", failures_to_load}, {"breaks", breaks}, {"ends", ends}, {"keys", [] { leaving(false); }}, {"fingers", [] { leaving(true); }},
      {"single", single_play_pauses}, {"standings", standings}, {"bests", bests}, {"looks", looks}, {"costs", costs}};
  for (const auto& part : PARTS) {
    if (!only.empty() && only != part.name) continue;
    s_draws = !strcmp(part.name, "costs") ? 20 : 0;
    const double from = grpc_now();
    const int had = failures;
    part.run();
    printf("%-10s %.1f s%s\n", part.name, grpc_now() - from, failures > had ? ", FAILED" : "");
    fflush(stdout);
  }
  multi_stop();
  game_fini(&game);
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
