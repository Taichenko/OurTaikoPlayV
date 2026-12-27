// Song select in a room (room_select.c) in the whole game, over the real session and its thread, with a room the test
// plays the server of, after MultiRoomFlowTests: what of the library is offered, a pick, おまかせ, taking it back, the
// draw's roll, the course and what the room is told of it, with keys and with fingers; a room that goes on while the
// player is in a folder, a search, the options; what is lost and what is refused; and that single play has none of it.
//   room_select_test <folder> <skin> <fonts> <stage>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <functional>
#include <map>
#include <set>

#include "../src/game.h"
#include "../src/presence.h"
#include "../src/online.h"
#include "../src/pictures.h"
#include "../src/room_parts.h"
#include "../src/site_rooms.h"
#include "../src/skin.h"
#include "../src/ui_font.h"
extern "C" {
#include "../src/draw.h"
#include "../src/friends.h"
#include "../src/game_parts.h"
#include "../src/text.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
}
#include "room_desk.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)
static std::string s_dir;
static OtpvGame* const g = (OtpvGame*)calloc(1, sizeof(OtpvGame));

// ---------------------------------------------------------------- the game

static std::map<int, int> acts;
static int on_action(void*, OtpvActionType act, const char*, double, OtpvSongEntry*, int, int, int, int) {
  ++acts[act];
  return 0;
}
static void turn(uint32_t pressed = 0, uint32_t held = 0) {
  g->held = pressed | held;
  game_update(g, 1.f / 60, 0, 0, pressed);
}
static void turns(int n) {
  while (n-- > 0) turn();
}
static bool until(const std::function<bool()>& done, int frames = 4000) {
  for (int i = 0; i < frames; ++i, usleep(200)) {
    if (done()) return true;
    turn();
  }
  return false;
}
static bool touch;
static void finger(float x, float y) {
  game_pointer(g, OTPV_POINTER_DOWN, (int)x, (int)y);
  game_pointer(g, OTPV_POINTER_UP, (int)x, (int)y);
}
static const RoomSelect& s() { return g->room_select; }
static const WheelBoard* focus() { return wheel_focus(&g->wheel); }
static OtpvSeat& seat() { return g->seats[0]; }
static bool on_select() { return g->screen == OTPV_SCREEN_SELECT && !g->cover; }
static bool on_room() { return g->screen == OTPV_SCREEN_ROOM && !g->cover; }
static std::string toast() { return room_toast_text(&g->room.toast); }
static void don() {  // on the focused board
  if (touch) finger((float)focus()->x, (float)focus()->y);
  else turn(OTPV_BTN_CIRCLE);
}
static bool press(const char* key) {  // one of the room's own plates; with keys, the button that does it
  const int i = plates_find(&s().ui, key);
  if (i < 0) return false;
  if (touch) finger(s().ui.plates[i].x, s().ui.plates[i].y);
  else turn(!strcmp(key, "stamps") ? OTPV_BTN_TRI : !strcmp(key, "unpick") ? OTPV_BTN_LEFT : OTPV_BTN_CIRCLE);
  return true;
}

// Four folders: the device's own, with one song; fanmade's with two of them inside, of three songs and two.
static std::string id(int i) { return std::string(31, '0') + (char)('0' + i); }
static void stock(int online = 5) {
  static int lists[16];
  songlib_free_search(g->songs, g->local_songs);
  free(g->songs);
  free(g->local_lists);
  g->local_lists = nullptr;
  g->songs = (OtpvSongEntry*)calloc(16, sizeof(OtpvSongEntry));
  g->local_songs = 1, g->local_folders = 1;
  g->song_count = 1 + online, g->folder_count = online ? 4 : 1;
  memset(g->folders, 0, sizeof g->folders);
  for (int i = 0; i < g->song_count; ++i) {
    OtpvSongEntry& e = g->songs[i];
    lists[i] = i;
    snprintf(e.title, sizeof e.title, i ? "Song %d" : "Local", i);
    snprintf(e.subtitle, sizeof e.subtitle, "Sub %d", i);
    e.genre_frame = 1 + i % 7;
    e.num_courses = 2;
    e.courses[0].course_id = 0, e.courses[0].level = 3;
    e.courses[1].course_id = 3, e.courses[1].level = 8;
    if (!i) continue;
    e.server = rooms_server_of("fanmade");
    snprintf(e.online_id, sizeof e.online_id, "%s", id(i).c_str());
    e.folder = i < 4 ? 2 : 3;
  }
  static const struct { const char* title; int parent, first, count; } FOLDERS[] = {{"Local", -1, 0, 1}, {"Fanmade", -1, 0, 0}, {"Pop", 1, 1, 3}, {"Anime", 1, 4, 2}};
  for (int f = 0; f < g->folder_count; ++f) {
    OtpvFolder& to = g->folders[f];
    snprintf(to.title, sizeof to.title, "%s", FOLDERS[f].title);
    to.parent = FOLDERS[f].parent, to.genre = f + 1;
    to.songs = lists + FOLDERS[f].first, to.song_count = FOLDERS[f].count;
  }
}

// ---------------------------------------------------------------- the room

static Bytes member_more(bool picked, const char* chart, const char* course, bool ready, bool playing = false) {
  Bytes more = field(6, (int64_t)picked) + field(12, (int64_t)playing) + (course ? field(9, course) : "");
  if (chart && *chart) more += field(7, "fanmade") + field(8, chart);
  return more + field(10, (int64_t)ready);
}

// The room of `n` in `phase`; `more` of each comes from `states`, Don's first.
static FakeRoom at(int phase, int round, std::vector<Bytes> states = {}, int n = 3, int64_t left_ms = 60000) {
  FakeRoom room = of(n);
  room.phase = phase, room.round = round, room.left_ms = left_ms;
  for (size_t i = 0; i < states.size() && i < room.members.size(); ++i) room.members[i].more = states[i];
  return room;
}
// Its song: described, or by its number alone; `by`: who picked it, "" for nobody.
static Bytes drawn(const std::string& chart, const std::string& by, bool described = true) {
  return field(10, field(1, "fanmade") + field(2, chart) + field(3, "Room Song") + field(5, field(1, "Normal") + field(2, 4)) + field(5, field(1, "Oni") + field(2, 8)) +
                       (described ? field(6, chart_json(chart)) : "")) +
         (by.empty() ? "" : field(11, by));
}
static bool shows(const FakeRoom& room) {
  const unsigned before = g->room.now->rooms;
  push(room.bytes());
  return until([&] { return g->room.now->rooms != before; });
}
// What the room was told since the last look, pings left out: "5:fanmade/0001/Oni 15".
static std::string said(int wait_for = 1) {
  std::vector<std::string> all;
  const double by = grpc_now() + 3;
  do {
    turn();
    usleep(400);
    for (const Bytes& m : told()) {
      const int kind = kind_of(m);
      if (kind == MULTI_SAY_PING || kind == MULTI_SAY_RETURNED) continue;
      std::string one = std::to_string(kind);
      const auto part = [&](uint32_t n) { const std::string p = part_of(m, n); return p == "-" ? "" : p; };
      if (kind == MULTI_SAY_PICK_SONG) one += ":" + part(1) + "/" + part(2) + "/" + part(3);
      else if (kind != MULTI_SAY_UNPICK_SONG && kind != MULTI_SAY_LEAVE) one += ":" + part(1);
      all.push_back(one);
    }
  } while ((int)all.size() < wait_for && grpc_now() < by);
  std::string out;
  for (const std::string& one : all) out += (out.empty() ? "" : " ") + one;
  return out;
}
static std::string nothing() {
  for (int i = 0; i < 25; ++i) turn(), usleep(600);
  return said(0);
}

// From Entry into a room whose round begins, and on to song select.
static void start(const FakeRoom& room = at(MULTI_SONG_SELECT, 1), int online = 5) {
  const OtpvCallbacks cb = {on_action, nullptr};
  if (g->songs) game_fini(g);
  multi_stop();
  multi_use(&FAKE);
  desk.mute = desk.hold = false;
  greet({welcome(), of(3).bytes()});
  s_account = 1;
  game_init(g, (s_dir + "/none").c_str(), nullptr, nullptr, cb);
  stock(online);
  g->screen = OTPV_SCREEN_ENTRY, g->cover = 0;
  game_open_room(g);
  CHECK(until(on_room));
  turn(OTPV_BTN_CIRCLE);
  CHECK(until([] { return g->room.now->has_room; }));
  push(room.bytes());
  CHECK(until(on_select));
  told();
  turns(30);
  acts.clear();
}
static void to(int kind, int song = -1) {  // with the buttons, to the next such board
  for (int i = 0; i <= g->wheel.count && (focus()->kind != kind || (song >= 0 && focus()->song != song)); ++i) turn(OTPV_BTN_RIGHT), turns(12);
  CHECK(focus()->kind == kind && (song < 0 || focus()->song == song));
  turns(30);
}
static void open_pop() {  // the folder of the first three
  to(WHEEL_FOLDER);
  don(), turns(30);
  to(WHEEL_FOLDER);
  don(), turns(30);
  CHECK(g->wheel.open_count == 2 && !strcmp(g->folders[wheel_current_folder(&g->wheel)].title, "Pop"));
}

// ---------------------------------------------------------------- choosing

static void offered() {
  start();
  CHECK(s().on && g->wheel.count == 3);  // Fanmade, the search, the way back: not the device's folder
  for (int i = 0; i < g->wheel.count; ++i) CHECK(g->wheel.boards[i].kind != WHEEL_FOLDER || g->wheel.boards[i].folder == 1);
  CHECK(!s().waiting && !g->practice_mode && !seat().auto_play);
  turn(OTPV_BTN_SELECT);
  CHECK(!seat().auto_play);
  PresenceActivity activity;
  friends_activity(g, &activity);
  CHECK(!strcmp(activity.kind, "multi_room"));
  // nor does a search find what is on the device
  to(WHEEL_SEARCH);
  don();
  CHECK(g->search.open);
  for (int i = 0; i < 8 && g->search.open; ++i) {
    if (g->search.row == SEARCH_ROW_APPLY) turn(OTPV_BTN_CIRCLE);
    else turn(OTPV_BTN_DOWN);
  }
  CHECK(!g->search.open && g->searching && g->found_count == 5);
  // × leaves its folder, then the search, then asks about the room
  turn(OTPV_BTN_CROSS);
  CHECK(g->searching && !g->wheel.open_count && toast().empty());
  turns(20), turn(OTPV_BTN_CROSS);
  CHECK(!g->searching && g->wheel.first_folder == 1 && toast().empty());
  turns(20), turn(OTPV_BTN_CROSS);
  CHECK(on_select() && !toast().empty() && nothing().empty());
}

static void nothing_here() {  // no list has come: there is still a way out
  start(at(MULTI_SONG_SELECT, 1), 0);
  CHECK(g->wheel.count == 2 && s().on);
  to(WHEEL_BACK);
  don(), turns(5), don();
  CHECK(until(on_room) && g->room.view == ROOM_VIEW_MENU);
}

static void pick() {
  start();
  open_pop();
  to(WHEEL_SONG, 2);
  don();
  CHECK(said() == "5:fanmade/" + id(2) + "/Oni");
  CHECK(s().waiting && g->select_phase == 1);  // its courses do not open
  // Fast presses change nothing more.
  for (int i = 0; i < 20; ++i) turn(OTPV_BTN_CIRCLE);
  const int stays = g->wheel.focused;
  for (int i = 0; i < 5; ++i) turn(OTPV_BTN_DOWN), turn(OTPV_BTN_UP);
  CHECK(nothing().empty() && g->wheel.focused == stays);
  CHECK(shows(at(MULTI_SONG_SELECT, 1, {member_more(true, "", nullptr, false)})) && s().waiting);
  // Taken back: the wheel is where it was, and the room, which has not heard, is not believed.
  CHECK(press("unpick") && !s().waiting && said() == "15");
  CHECK(shows(at(MULTI_SONG_SELECT, 1, {member_more(true, "", nullptr, false)})) && !s().waiting);
  CHECK(shows(at(MULTI_SONG_SELECT, 1)) && !s().waiting && s().unpicking == 0 && g->wheel.focused == stays);
  // nor does the button that did it, which is down for some frames, move the wheel
  don();
  CHECK(said().size() > 5 && s().waiting);
  turn(OTPV_BTN_LEFT);
  for (int i = 0; i < 40; ++i) turn(0, OTPV_BTN_LEFT);
  CHECK(!s().waiting && g->wheel.focused == stays && said() == "15");
  turns(2), turn(OTPV_BTN_LEFT);
  CHECK(g->wheel.focused == stays - 1);
  to(WHEEL_SONG, 3);
  don();
  CHECK(said() == "5:fanmade/" + id(3) + "/Oni");
  CHECK(shows(at(MULTI_SONG_SELECT, 1, {member_more(true, "", nullptr, false)})) && s().waiting);
  // One that is kept is believed after a while.
  CHECK(press("unpick") && said() == "15");
  turns(60 * 4);
  CHECK(!s().waiting);
  turns(90);
  CHECK(s().waiting);
  // おまかせ, and on the course that was chosen last.
  CHECK(press("unpick") && said() == "15" && shows(at(MULTI_SONG_SELECT, 1)));
  seat().last_course = 4;
  to(WHEEL_RANDOM);
  don();
  CHECK(said() == "5://Edit" && s().waiting && !g->select_drawing);
  // A song that no server has goes nowhere.
  CHECK(press("unpick") && said() == "15" && shows(at(MULTI_SONG_SELECT, 1)));
  to(WHEEL_SONG, 1);
  g->songs[1].server = 0;
  don();
  CHECK(!s().waiting && toast() == tr("房间里只能选在线服务器上的歌曲。") && nothing().empty());
}

static void refused() {
  start();
  open_pop();
  to(WHEEL_SONG, 1);
  don();
  CHECK(said() == "5:fanmade/" + id(1) + "/Oni" && s().waiting);
  push(notice("CHART_NOT_FOUND"));
  CHECK(until([] { return !s().waiting; }) && !toast().empty() && focus()->song == 1);
  // A word about something else lets it go for a moment only: the room does have it.
  don();
  CHECK(said().size() > 5 && shows(at(MULTI_SONG_SELECT, 1, {member_more(true, "", nullptr, false)})));
  push(notice("BAD_REQUEST"));
  turns(200);
  CHECK(s().waiting);
}

// ---------------------------------------------------------------- the draw and the course

static const std::string KATSU(32, 'b'), SABURO(32, 'c');

static void draw() {
  start();
  open_pop();
  to(WHEEL_SONG, 2);
  don(), said();
  acts.clear();
  const Bytes song = drawn(id(5), KATSU);
  FakeRoom room = at(MULTI_SONG_DRAW, 1, {member_more(true, id(2).c_str(), nullptr, false), member_more(true, id(5).c_str(), nullptr, false), member_more(true, "", nullptr, false)});
  room.more = song;
  push(room.bytes());
  CHECK(until([] { return s().drawing; }));
  CHECK(g->wheel.count == 3 && focus()->ordinal == 0 && g->wheel.boards[0].song == 2 && g->wheel.boards[2].kind == WHEEL_RANDOM);
  CHECK(g->wheel.boards[1].song == g->song_count && !strcmp(g->songs[g->song_count].online_id, id(5).c_str()));
  CHECK(!strcmp(room_select_pick(g, &g->wheel.boards[1])->name, "Katsu") && !room_select_pick(g, &g->wheel.boards[2])->unknown);
  CHECK(s().roll_steps == 13);  // (10 + 2) / 3 * 3 + 1
  // nothing is taken meanwhile, and the course waits until it has come to rest
  room.phase = MULTI_COURSE;
  CHECK(shows(room) && s().drawing);
  const auto since = [] { return g->sel_ms - s().roll_from; };
  int half = 0;
  while (s().roll_done < s().roll_steps && since() < 5000) {
    turn(s().roll_done % 2 ? OTPV_BTN_CIRCLE : OTPV_BTN_RIGHT);
    CHECK(!s().courses && s().drawing);
    if (!half && since() >= 1300) half = s().roll_done;
  }
  CHECK(since() >= 2600 && since() < 2650 && half == 11);  // fast at first
  CHECK(acts[OTPV_ACT_SFX_MOVE] == 13 && acts[OTPV_ACT_SFX_OK] == 1);
  CHECK(focus()->ordinal == 1);
  turns(2);
  CHECK(s().courses && !s().drawing && !s().waiting && g->select_phase == 2 && g->wheel.count == 1 && g->sel_song == g->song_count);
  CHECK(nothing().empty());
}

static void draw_of_chance() {
  start();
  // Nobody picked: the roll rests on one of them, which turns into the song. One is of a chart this game has not.
  FakeRoom room = at(MULTI_SONG_DRAW, 4, {member_more(true, "", nullptr, false), member_more(true, std::string(32, 'f').c_str(), nullptr, false), member_more(true, "", nullptr, false)});
  room.more = drawn(id(4), "");
  push(room.bytes());
  CHECK(until([] { return s().drawing; }) && s().waiting && s().roll_steps == 13);  // 4 % 3
  CHECK(room_select_pick(g, &g->wheel.boards[1])->unknown && !strcmp(room_select_random_title(g, &g->wheel.boards[1]), tr("？？？")));
  CHECK(until([] { return s().roll_done == s().roll_steps; }));
  CHECK(focus()->kind == WHEEL_SONG && focus()->ordinal == 1 && !strcmp(g->songs[focus()->song].online_id, id(4).c_str()));
  // alone there is nothing to roll
  start();
  room = at(MULTI_SONG_DRAW, 1, {}, 1);
  room.more = drawn(id(4), ME);
  push(room.bytes());
  CHECK(until([] { return s().drawing; }) && s().roll_steps == 0 && g->wheel.count == 1 && focus()->kind == WHEEL_SONG);
}

static void course(bool listed) {
  start();
  const std::string chart = listed ? id(4) : std::string(32, 'e');
  if (listed) g->songs[4].courses[1].best_score = 987650, g->songs[4].courses[1].best_crown = 2;
  FakeRoom room = at(MULTI_COURSE, 1, {member_more(true, "", "Normal", false)});
  room.more = drawn(chart, KATSU);
  push(room.bytes());
  CHECK(until([] { return s().courses; }) && g->select_phase == 2 && seat().diff_focus == 1);
  const OtpvSongEntry& e = g->songs[g->sel_song];
  CHECK(!strcmp(e.title, "房间歌") && e.num_courses == 2 && !strcmp(e.online_id, chart.c_str()));
  for (int i = 0; i < e.num_courses; ++i) CHECK(e.courses[i].best_score == (listed && e.courses[i].course_id == 3 ? 987650 : 0));
  CHECK(until([] { return g->sel_ms - g->wheel.chosen_at > 1000; }));
  // The options, then the course.
  if (touch) finger(572, 462);
  else turn(OTPV_BTN_LEFT), turn(OTPV_BTN_CIRCLE);
  CHECK(seat().option_open && seat().option_row == 1);  // AUTO is not to be had in a room
  const int speed = seat().opt_speed;
  turn(OTPV_BTN_RIGHT);
  CHECK(seat().opt_speed != speed);
  turn(OTPV_BTN_CROSS), turns(30);
  CHECK(!seat().option_open && toast().empty());
  if (touch) finger(745 + 3 * 215, 583), turns(3), finger(745 + 3 * 215, 583);
  else turn(OTPV_BTN_RIGHT), turn(OTPV_BTN_RIGHT), turn(OTPV_BTN_CIRCLE);
  CHECK(g->select_phase == 3 && acts[OTPV_ACT_SFX_VOICE_START] == 1);
  turns(10);
  CHECK(!s().waiting && nothing().empty());  // while the voice speaks
  g->voice_playing = 0;
  CHECK(said(2) == "6:Oni 7:1");
  CHECK(s().waiting && g->screen == OTPV_SCREEN_SELECT && seat().last_course == 3 && !seat().auto_play);
  const int kept = seat().opt_speed;
  for (int i = 0; i < 10; ++i) turn(OTPV_BTN_CIRCLE), turn(OTPV_BTN_LEFT);
  CHECK(nothing().empty() && seat().diff_focus == 3);
  room.members[0].more = member_more(true, "", "Oni", true);
  CHECK(shows(room) && s().waiting && seat().opt_speed == kept);
  // × is out of the room, once it is sure.
  turn(OTPV_BTN_CROSS);
  CHECK(!toast().empty() && nothing().empty());
  // The room loads: the play begins from here (room_round_test), and nobody has the files of this one.
  room.phase = MULTI_LOADING;
  room.members[0].more = member_more(true, "", "Oni", true, true);
  push(room.bytes());
  CHECK(until(on_room) && !s().on);
  CHECK(said() == "8:");  // not loaded
}

static void unreadable() {  // a drawn song that this game cannot have
  start();
  FakeRoom room = at(MULTI_COURSE, 1);
  room.more = drawn(std::string(32, 'e'), KATSU, false);
  push(room.bytes());
  CHECK(until([] { return s().waiting; }) && !toast().empty() && !s().courses && on_select());
  turn(OTPV_BTN_CROSS), turns(5), turn(OTPV_BTN_CROSS);
  CHECK(until(on_room));
  // by its number alone, one from the lists
  start();
  room.more = drawn(id(3), KATSU, false);
  push(room.bytes());
  CHECK(until([] { return s().courses; }) && g->sel_song == 3);
}

// ---------------------------------------------------------------- pulled away

static void pulled() {
  for (int from = 0; from < 4; ++from)
    for (int phase : {MULTI_SONG_DRAW, MULTI_COURSE, MULTI_LOBBY}) {
      start();
      if (from == 0) open_pop();
      if (from >= 1) {
        to(WHEEL_SEARCH);
        CHECK(plates_find(&s().ui, "stamps") >= 0);
        don(), turn();
        CHECK(g->search.open && plates_find(&s().ui, "stamps") < 0);  // the search reaches under the members
      }
      if (from == 2) {  // with the keyboard up
        turn(OTPV_BTN_UP), turn(OTPV_BTN_CIRCLE);
        CHECK(g->search.typing);
      }
      if (from == 3) {  // in what it found
        for (int i = 0; i < 8 && g->search.open; ++i) turn(g->search.row == SEARCH_ROW_APPLY ? OTPV_BTN_CIRCLE : OTPV_BTN_DOWN);
        CHECK(g->searching);
      }
      FakeRoom room = at(phase, phase == MULTI_LOBBY ? 0 : 1);
      if (phase != MULTI_LOBBY) room.more = drawn(id(1), KATSU);
      push(room.bytes());
      CHECK(until([&] { return phase == MULTI_LOBBY ? on_room() : phase == MULTI_COURSE ? s().courses : s().drawing; }));
      CHECK(!g->search.open && !!acts[OTPV_ACT_TYPE_OVER] == (from == 2));
      if (from == 2) game_typed(g, nullptr);  // the keyboard is gone
      if (phase != MULTI_LOBBY) {
        CHECK(!g->searching && until([] { return s().drawing ? s().roll_done == s().roll_steps : true; }));
        CHECK(shows(at(MULTI_LOBBY, 0)) && until(on_room));
      }
      // The next round's wheel is the library again, where it was left.
      CHECK(shows(at(MULTI_SONG_SELECT, 2)) && until(on_select) && !s().waiting && !s().courses && !s().drawing);
      CHECK(g->select_phase == 1 && focus()->kind != WHEEL_RANDOM);
      if (from == 0) CHECK(g->wheel.open_count == 2);
      if (!g->searching) CHECK(g->wheel.first_folder == 1);
      turn(OTPV_BTN_RIGHT);
    }
  // out of the options, and a course that was about to be told
  for (int deep = 0; deep < 2; ++deep) {
    start();
    FakeRoom room = at(MULTI_COURSE, 1, {member_more(true, "", "Oni", false)});
    room.more = drawn(id(1), KATSU);
    push(room.bytes());
    CHECK(until([] { return s().courses; }) && until([] { return g->sel_ms - g->wheel.chosen_at > 1000; }));
    if (!deep) seat().diff_focus = -1;
    turn(OTPV_BTN_CIRCLE);
    CHECK(deep ? g->select_phase == 3 : seat().option_open);
    push(at(MULTI_SONG_SELECT, 2).bytes());  // the rest of that round was not heard of
    CHECK(until([] { return g->select_phase == 1; }) && !seat().option_open && !s().courses && g->wheel.count == 3);
    g->voice_playing = 0;
    CHECK(nothing().empty() && !s().waiting);
  }
}

static void leaving() {
  start();
  open_pop();
  turn(OTPV_BTN_CROSS), turns(20);
  CHECK(g->wheel.open_count == 1 && toast().empty());
  turn(OTPV_BTN_CROSS), turns(20), turn(OTPV_BTN_CROSS);
  CHECK(toast() == TRC("room", "再按一次退出房间。"));
  turns(200);  // too late for a second one
  turn(OTPV_BTN_CROSS);
  CHECK(on_select() && nothing().empty());
  turn(OTPV_BTN_CROSS);
  CHECK(until(on_room) && g->room.view == ROOM_VIEW_MENU && !s().on);
  // while it waits for the others, too; and somebody who is thrown out reads why
  start(at(MULTI_SONG_SELECT, 1, {member_more(true, "", nullptr, false)}));
  CHECK(s().waiting);
  turn(OTPV_BTN_CROSS), turns(5);
  CHECK(!toast().empty() && on_select());
  push(closed("KICKED"));
  CHECK(until(on_room) && g->room.view == ROOM_VIEW_MENU && g->room.message[0]);
  // another one leaves in the draw: whose board it is stays told
  start();
  FakeRoom room = at(MULTI_SONG_DRAW, 1, {member_more(true, id(2).c_str(), nullptr, false), member_more(true, id(5).c_str(), nullptr, false), member_more(true, "", nullptr, false)});
  room.more = drawn(id(5), KATSU);
  push(room.bytes());
  CHECK(until([] { return s().drawing; }));
  room.members.erase(room.members.begin() + 1);
  CHECK(shows(room) && s().drawing && g->wheel.count == 3 && !strcmp(s().picks[1].name, "Katsu"));
  CHECK(until([] { return s().roll_done == s().roll_steps; }) && focus()->ordinal == 1);
}

static void lost() {
  // A pick that did not arrive is free again once the room is back and does not have it.
  start();
  open_pop();
  to(WHEEL_SONG, 1);
  don(), said();
  CHECK(s().waiting);
  greet({welcome(), at(MULTI_SONG_SELECT, 1).bytes()});
  cut("CONNECTION_LOST");
  CHECK(until([] { return g->room.now->status == MULTI_RECONNECTING; }));
  turn();
  CHECK(on_select() && !toast().empty());
  CHECK(until([] { return g->room.now->status == MULTI_IN_ROOM && g->room.now->connected; }, 40000) && until([] { return !s().waiting; }, 200));
  CHECK(focus()->song == 1 && on_select());
  // one that did is kept, and the room may have gone on to the course
  don(), said();
  FakeRoom room = at(MULTI_COURSE, 1, {member_more(true, id(1).c_str(), "Oni", false)});
  room.more = drawn(id(1), ME);
  greet({welcome(), room.bytes()});
  cut("CONNECTION_LOST");
  CHECK(until([] { return s().courses; }, 40000) && !s().waiting && seat().diff_focus == 3);
  // and ready is not asked again
  room.members[0].more = member_more(true, id(1).c_str(), "Oni", true);
  greet({welcome(), room.bytes()});
  cut("CONNECTION_LOST");
  CHECK(until([] { return s().waiting; }, 40000));
  // Without a line nothing is said, and so nothing waited for.
  start();
  open_pop();
  to(WHEEL_SONG, 1);
  desk.hold = true;
  desk.find_says = "";
  greet({welcome(), at(MULTI_LOBBY, 1).bytes()});
  cut("CONNECTION_LOST");
  CHECK(until([] { return g->room.now->status == MULTI_RECONNECTING; }));
  don();
  if (g->room.now->status == MULTI_RECONNECTING) CHECK(!s().waiting);
  desk.hold = false;
  CHECK(until(on_room, 40000) && g->room.view == ROOM_VIEW_ROOM);
}

static void stamps_and_clock() {
  start(at(MULTI_SONG_SELECT, 1, {}, 3, 20000));
  CHECK(press("stamps") && s().stamps_open);
  const int stays = g->wheel.focused;
  turn(OTPV_BTN_RIGHT);
  CHECK(g->wheel.focused == stays && !strcmp(plates_focused(&s().ui), "stamp:1"));
  CHECK(press("stamp:1") && said() == "11:1" && !s().stamps_open);
  push(stamp(KATSU, 3));
  CHECK(until([] { return g->room.stamps[0].left > 0; }) && toast().empty());  // beside the row
  CHECK(press("stamps") && s().stamps_open);
  turn(OTPV_BTN_CROSS);
  CHECK(!s().stamps_open && toast().empty());
  // The list goes with the members, whose stamps are then told in words.
  turn(OTPV_BTN_TRI);
  FakeRoom room = at(MULTI_SONG_DRAW, 1);
  room.more = drawn(id(5), KATSU);
  push(room.bytes());
  CHECK(until([] { return s().drawing; }) && !s().stamps_open);
  turn(OTPV_BTN_TRI);
  CHECK(!s().stamps_open);
  push(stamp(KATSU, 3));
  CHECK(until([] { return !toast().empty(); }) && toast() == std::string("Katsu：") + room_stamp_text(3));
  // The last five seconds tick, for whoever still owes something.
  start(at(MULTI_SONG_SELECT, 1, {}, 3, 60000));
  CHECK(shows(at(MULTI_SONG_SELECT, 1, {}, 3, 5400)));
  acts.clear();
  std::set<int> seen;
  for (const double by = grpc_now() + 1.5; grpc_now() < by; usleep(4000)) turn(), seen.insert(s().ticked);
  CHECK(seen == (std::set<int>{0, 5, 4}) && acts[OTPV_ACT_SFX_MOVE] == 2);
  CHECK(shows(at(MULTI_SONG_SELECT, 1, {member_more(true, "", nullptr, false)}, 3, 3000)));
  turns(3);
  CHECK(!s().ticked);
}

// ---------------------------------------------------------------- single play, and the pictures

static void alone() {
  start();
  turn(OTPV_BTN_CROSS), turns(5), turn(OTPV_BTN_CROSS);
  CHECK(until(on_room));
  turn(OTPV_BTN_CROSS);
  CHECK(until([] { return g->screen == OTPV_SCREEN_ENTRY && !g->cover; }));
  switch_scene(g, OTPV_SCREEN_SELECT);
  CHECK(until(on_select) && !s().on && g->wheel.first_folder == 0 && g->wheel.boards[0].folder == 0);
  turns(30);
  turn(OTPV_BTN_CIRCLE), turns(30);
  to(WHEEL_SONG, 0);
  turn(OTPV_BTN_CIRCLE);
  CHECK(g->select_phase == 2);
  turns(80);
  turn(OTPV_BTN_SELECT);
  CHECK(seat().auto_play);
  turn(OTPV_BTN_TRI), turn(OTPV_BTN_CROSS);
  CHECK(g->select_phase == 1 && g->wheel.count > 3);
}

static void look() {
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  skin_frame();
  text_frame();
  game_render(g);
}
static void shot(const char* name) {
  look();
  turn();
  look();
  CHECK(gfx_soft_save_png((s_dir + "/" + name + "_" + lang_code() + ".png").c_str()));
}
static void hints_fit() {
  Hint hints[HINTS_MAX];
  const int n = room_select_hints(g, hints);
  const float w = hints_width(hints, n);
  CHECK(n >= 0 && n <= HINTS_MAX && w < 2 * (1662 - 960));  // clear of the frame rate
  if (w >= 1404) printf("     %s: %d hints, %g wide\n", lang_code(), n, w);
}
static void looks() {
  const std::string wide = "一位名字特别特别特别特别特别特别特别特别特别长的玩家", latin(80, 'W');
  touch = false;
  const auto named = [&](FakeRoom room) {
    for (FakeMember& m : room.members)
      if (m.slot) m.name = m.slot % 2 ? latin : wide;
    return room;
  };
  for (int l = 0; l < LANGUAGES; ++l) {
    const Bytes picked = member_more(true, "", nullptr, false);
    start(named(at(MULTI_SONG_SELECT, 1, {"", picked}, 5, 599000)));
    lang_set((Lang)l);  // the settings had theirs
    turns(3);
    look(), hints_fit(), shot("wheel");
    open_pop();
    to(WHEEL_SONG, 2);
    push(stamp(KATSU, 3));
    until([] { return g->room.stamps[0].left > 0; });
    look(), hints_fit(), shot("song");
    to(WHEEL_RANDOM);
    look(), hints_fit(), shot("chance");
    to(WHEEL_SONG, 2);
    don(), said();
    CHECK(shows(named(at(MULTI_SONG_SELECT, 1, {picked, picked}, 5, 41000))));
    look(), hints_fit(), shot("picked");
    turn(OTPV_BTN_CROSS);
    shot("leave");
    turn(OTPV_BTN_TRI);
    look(), shot("stamps");
    turn(OTPV_BTN_CROSS);
    snprintf(g->songs[2].title, sizeof g->songs[2].title, "%s", std::string(60, 'M').c_str());
    FakeRoom room = named(at(MULTI_SONG_DRAW, 1, {member_more(true, id(2).c_str(), nullptr, false), member_more(true, id(5).c_str(), nullptr, false), member_more(true, "", nullptr, false),
                                                  member_more(true, std::string(32, 'f').c_str(), nullptr, false), member_more(true, id(2).c_str(), nullptr, false)}, 5, 8000));
    room.more = drawn(id(5), KATSU);
    push(room.bytes());
    CHECK(until([] { return s().roll_done == 4; }));
    look(), hints_fit(), shot("rolling");
    CHECK(until([] { return s().roll_done == s().roll_steps; }));
    turns(60);
    shot("drawn");
    room.phase = MULTI_COURSE;
    for (int i = 0; i < 5; ++i) room.members[(size_t)i].more = member_more(true, "", i % 2 ? "Oni" : "Normal", i == 2);
    room.left_ms = 4800;
    push(room.bytes());
    CHECK(until([] { return s().courses; }));
    turns(90);
    look(), hints_fit(), shot("courses");
    turn(OTPV_BTN_LEFT), turn(OTPV_BTN_CIRCLE), turns(30);
    CHECK(seat().option_open);
    look(), hints_fit(), shot("options"), turn(OTPV_BTN_CROSS), turns(30);
    room.members[0].more = member_more(true, "", "Oni", true);
    room.left_ms = 30000;
    CHECK(shows(room) && s().waiting);
    look(), hints_fit(), shot("ready");
  }
  lang_set(LANG_ZH);
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  s_dir = argv[1];
  lang_set(LANG_ZH);
  skin_set_root(argv[2]);
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) gfx_font_load(i, (std::string(argv[3]) + "/" + FACES[i]).c_str());
  ui_font_load_table((std::string(argv[3]) + "/faces.bin").c_str());
  pictures_at_once();
#define RUN(what) printf("%s\n", #what), what
  RUN(offered());
  RUN(nothing_here());
  for (int by = 0; by < 2; ++by) {
    touch = by;
    printf("%s\n", touch ? "with fingers" : "with keys");
    RUN(pick());
    RUN(course(false));
    RUN(course(true));
    RUN(stamps_and_clock());
  }
  touch = false;
  RUN(refused());
  RUN(draw());
  RUN(draw_of_chance());
  RUN(unreadable());
  RUN(pulled());
  RUN(leaving());
  RUN(lost());
  RUN(alone());
  RUN(looks());
  game_fini(g);
  multi_stop();
  free(g);
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
