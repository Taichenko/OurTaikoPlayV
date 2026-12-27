// Remote two-player play's room (remote_screen.c) over the real session and its thread, with a room and a partner the test
// plays, after RemoteRoomFlowTests: every way in and out, the meeting, whose song it is, the setup, each phase with the line
// cut and with the partner gone, what is said, with keys and with fingers; and that no text leaves its place in any language.
//   remote_screen_test <folder> <skin> <fonts> <stage>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

#include "../src/game.h"
#include "../src/pictures.h"
#include "../src/ui_font.h"
extern "C" {
#include "../src/remote_screen.c"
#include "../src/text.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each
}
#include "plates_walk.h"
#include "remote_desk.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)
static std::string s_dir;

// ---------------------------------------------------------------- the player

static RemoteScreen r;
static unsigned heard;     // the sounds since the last look
static RemoteWish wished;  // the last that was not nothing
static bool touch;         // plates are tapped, else walked to and pressed

static void frame(uint32_t pressed = 0, float dt = 1.f / 60) {
  const RemoteWish w = remote_screen_update(&r, dt, pressed);
  if (w) wished = w;
  heard |= remote_screen_sounds(&r);
}
static void tap(float x, float y) {
  const RemoteWish w = remote_screen_tap(&r, (int)x, (int)y);
  if (w) wished = w;
  heard |= remote_screen_sounds(&r);
}
static bool until(const std::function<bool()>& done, double sec = 5) {
  for (const double by = grpc_now() + sec; grpc_now() < by; usleep(500)) {
    frame(0, 0.0005f);
    if (done()) return true;
  }
  return false;
}
static bool shows(RemoteView view, double sec = 5) { return until([=] { return r.view == view; }, sec); }
static bool has(const char* key) { return plates_find(&r.ui, key) >= 0; }
static bool works(const char* key) { return has(key) && r.ui.plates[plates_find(&r.ui, key)].enabled; }
static bool on(const char* key) { return !strcmp(plates_focused(&r.ui), key); }
static std::string keys() {
  std::string out;
  for (int i = 0; i < r.ui.count; ++i) out += std::string(i ? " " : "") + (r.ui.plates[i].enabled ? "" : "-") + r.ui.plates[i].key;
  return out;
}
static std::string words(const char* code) {
  char text[256];
  remote_error_text(code, text, sizeof text);
  return text;
}
static std::string noticed(const char* code, int whose = -1) {
  char text[256];
  RemoteEvent e = {};
  e.kind = REMOTE_NOTICE, e.seat = whose;
  snprintf(e.code, sizeof e.code, "%s", code);
  remote_notice_text(&e, r.now->seat, text, sizeof text);
  return text;
}
static std::string toast() { return room_toast_text(&r.toast); }
static std::string notice_here() { return remote_notice_line(&r, REMOTE_AT_ROOM); }
// Presses a plate the way a player does; false when it cannot be got to.
static bool press(const char* key) {
  if (!works(key)) return false;
  if (touch) {
    const Plate& p = r.ui.plates[plates_find(&r.ui, key)];
    tap(p.x, p.y);
    return true;
  }
  for (int i = 0; i <= PLATES_MAX && !on(key); ++i) frame(plates_walk(&r.ui, key));
  if (!on(key)) return false;
  frame(OTPV_BTN_CIRCLE);
  return true;
}
static void type(const char* number) {
  for (const char* c = number; *c; ++c) {
    const char key[] = {'k', 'e', 'y', ':', *c, 0};
    CHECK(press(key));
  }
}
static bool said(int kind, Bytes* what = nullptr) {  // to the room, since the last look
  Bytes m;
  if (!until([&] { return !(m = duo.last(kind)).empty(); })) return false;
  if (what) *what = m;
  duo.told();
  return true;
}
static bool says_nothing() {
  duo.told();
  for (int i = 0; i < 60; ++i) frame(0, 0.0005f), usleep(500);
  return duo.told().empty();
}

static void open_menu(int seat = 0) {
  remote_stop();
  remote_use(&FAKE);
  s_account = 1;
  duo.fresh(seat);
  r.defaults = {10, 0, 0, 0};
  r.last_course = -1;
  remote_screen_open(&r, 1);
  remote_screen_sounds(&r);
  heard = 0, wished = REMOTE_WISH_NOTHING;
}
// Into a room with the partner: 1P's own, or 2P into the friend's by its number.
static void meet(int seat) {
  open_menu(seat);
  if (seat == 0) {
    CHECK(press("create") && shows(REMOTE_VIEW_WAITING));
    duo.partner_enters();
  } else {
    duo.partner_there();
    press("join"), type(NUMBER), press("key:ok");
  }
  CHECK(shows(REMOTE_VIEW_CHOOSING));
}
static void met(int seat) {
  meet(seat);
  frame(OTPV_BTN_CIRCLE);
  CHECK(r.met);
  heard = 0;
}
// The song's setup, picked by whoever's turn it is.
static void set_up(int seat) {
  met(seat);
  if (seat == 0) {
    OtpvSongEntry song = {};
    song.server = 1;
    snprintf(song.online_id, sizeof song.online_id, "%s", CHART.c_str());
    CHECK(remote_pick_song(&song));
  } else {
    duo.partner_picks();
  }
  CHECK(shows(REMOTE_VIEW_SETUP));
}

// By key: where each of the four leads from it, "" where it stays.
struct Ways { const char *from, *left, *right, *up, *down; };
static void leads(const std::vector<Ways>& all) {
  static const uint32_t KEYS[4] = {OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_UP, OTPV_BTN_DOWN};
  for (const Ways& w : all) {
    const char* const to[4] = {w.left, w.right, w.up, w.down};
    for (int k = 0; k < 4; ++k) {
      r.ui.keeps_column = 0;
      CHECK(plates_focus(&r.ui, w.from));
      frame(KEYS[k]);
      const char* const want = to[k][0] ? to[k] : w.from;
      if (!on(want)) printf("from %s by key %d: %s, not %s\n", w.from, k, plates_focused(&r.ui), want);
      CHECK(on(want));
    }
  }
}
// The keys go to what stands there and stop at the edge; up and down keep the column. A finger finds each key alone.
static void by_place() {
  open_menu();
  leads({{"quick", "", "create", "", "back"}, {"create", "quick", "join", "", "back"}, {"join", "create", "", "", "back"}, {"back", "", "", "quick", ""}});
  CHECK(plates_focus(&r.ui, "join"));
  r.ui.keeps_column = 0;
  frame(OTPV_BTN_DOWN), frame(OTPV_BTN_UP);
  CHECK(on("join"));  // back up to where it came from
  CHECK(press("join") && r.view == REMOTE_VIEW_CODE && on("key:ok"));
  leads({{"key:1", "", "key:2", "", "key:4"}, {"key:3", "key:2", "", "", "key:6"}, {"key:4", "", "key:5", "key:1", "key:7"}, {"key:5", "key:4", "key:6", "key:2", "key:8"},
         {"key:9", "key:8", "", "key:6", "key:ok"}, {"key:0", "key:delete", "key:ok", "key:8", "back"}, {"key:ok", "key:0", "", "key:9", "back"}, {"back", "", "", "key:delete", ""}});
  for (int digit = 0; digit < 10; ++digit) {
    const char key[] = {'k', 'e', 'y', ':', (char)('0' + digit), 0};
    const Plate p = r.ui.plates[plates_find(&r.ui, key)];
    for (int corner = 0; corner < 5; ++corner) {
      memset(&r.pad, 0, sizeof r.pad);
      tap(p.x + (corner == 4 ? 0 : corner & 1 ? 1 : -1) * (p.w / 2 - 2), p.y + (corner == 4 ? 0 : corner & 2 ? 1 : -1) * (p.h / 2 - 2));
      CHECK(r.pad.digits[0] == '0' + digit && !r.pad.digits[1]);
    }
    memset(&r.pad, 0, sizeof r.pad);
    tap(p.x + p.w / 2 + 8, p.y), tap(p.x, p.y + p.h / 2 + 7);  // between two of them
    CHECK(!r.pad.digits[0]);
  }
  frame(OTPV_BTN_CROSS);
  // held: a step at once, the next after 0.2 s, then every 0.12
  Plates ui = {};
  int steps = 0;
  for (int i = 0; i < 60; ++i) steps += plates_hold(&ui, i ? 0 : OTPV_BTN_RIGHT, OTPV_BTN_RIGHT, 1.f / 60) != 0;
  CHECK(steps == 8);
  CHECK(!plates_hold(&ui, 0, 0, 1) && !plates_hold(&ui, 0, OTPV_BTN_RIGHT, 1));
  // the setup: the courses, the options, ready, and the two ways out
  set_up(0);
  leads({{"course:1", "", "course:3", "", "speed+"}, {"course:3", "course:1", "", "", "inverse"}, {"speed-", "", "speed+", "course:1", "ready"}, {"speed+", "speed-", "inverse", "course:1", "ready"},
         {"inverse", "speed+", "display", "course:3", "ready"}, {"display", "inverse", "random", "course:3", "ready"}, {"random", "display", "", "course:3", "ready"},
         {"ready", "", "", "inverse", "change"}, {"change", "", "leave", "ready", ""}, {"leave", "change", "", "ready", ""}});
  CHECK(plates_focus(&r.ui, "random"));
  r.ui.keeps_column = 0;
  frame(OTPV_BTN_DOWN), frame(OTPV_BTN_UP);
  CHECK(on("random"));
}

// ---------------------------------------------------------------- the menu, the number, the waiting

static void menu() {
  open_menu();
  CHECK(r.view == REMOTE_VIEW_MENU && keys() == "quick create join back" && on("quick") && !r.message[0] && !heard);
  CHECK(remote_screen_sitter(&r, 0) == REMOTE_NOBODY && remote_screen_sitter(&r, 1) == REMOTE_NOBODY);
  if (!touch) {
    frame(OTPV_BTN_LEFT);
    CHECK(on("quick") && !heard);  // the edge
    frame(OTPV_BTN_DOWN);
    CHECK(on("back") && heard == REMOTE_SOUND_KA);
  }
  // looking for anyone: no number, and stopped at once
  open_menu();
  duo.hold = true;
  CHECK(press("quick") && r.view == REMOTE_VIEW_CONNECTING && keys() == "cancel" && on("cancel") && (heard & REMOTE_SOUND_DON));
  CHECK(remote_screen_sitter(&r, 0) == REMOTE_OWN && remote_screen_sitter(&r, 1) == REMOTE_NOBODY);
  CHECK(press("cancel") && (heard & REMOTE_SOUND_KA) && shows(REMOTE_VIEW_MENU) && !r.message[0]);
  duo.hold = false;
  duo.told();
  CHECK(press("quick") && shows(REMOTE_VIEW_WAITING) && !r.now->room.code[0] && keys() == "cancel");
  CHECK(Fields(duo.last(REMOTE_SAY_JOIN)).part(1).has(REMOTE_JOIN_QUICK));
  frame(OTPV_BTN_CROSS);
  CHECK(shows(REMOTE_VIEW_MENU) && !r.message[0] && on("quick") && duo.open == 0);
  // the own room has a number to give away
  duo.told();
  CHECK(press("create") && shows(REMOTE_VIEW_WAITING) && !strcmp(r.now->room.code, NUMBER));
  CHECK(Fields(duo.last(REMOTE_SAY_JOIN)).part(1).has(REMOTE_JOIN_PRIVATE));
  CHECK(press("cancel") && shows(REMOTE_VIEW_MENU));
  // out: nothing is taken any more
  heard = 0;
  if (touch) press("back");
  else frame(OTPV_BTN_CROSS);
  CHECK(wished == REMOTE_WISH_LEAVE && r.has_left && (heard & REMOTE_SOUND_KA));
  heard = 0, wished = REMOTE_WISH_NOTHING;
  for (int i = 0; i < 5; ++i) frame(OTPV_BTN_CIRCLE), frame(OTPV_BTN_CROSS), tap(380, 500);
  CHECK(!heard && !wished && remote_look()->status == REMOTE_OUT);
}

static void numbers() {
  open_menu(1);
  CHECK(press("join") && r.view == REMOTE_VIEW_CODE && on("key:ok") && has("back") && !has("paste"));
  CHECK(press("key:ok") && r.message == words("BAD_ROOM_CODE") && r.now->status == REMOTE_OUT);
  type("1234");
  CHECK(press("key:ok") && r.message == words("BAD_ROOM_CODE"));
  type("56");
  CHECK(!strcmp(r.pad.digits, "12345"));
  // the number stays to be corrected
  for (const char* code : {"ROOM_NOT_FOUND", "ROOM_FULL", "RULES_MISMATCH", "SAME_ACCOUNT", "SOMETHING_NEW"}) {
    duo.refusal = code;
    duo.told();
    CHECK(press("key:ok") && !r.message[0] && until([=] { return r.message == words(code); }) && r.view == REMOTE_VIEW_CODE && !strcmp(r.pad.digits, "12345") && works("key:ok"));
    CHECK(Fields(duo.last(REMOTE_SAY_JOIN)).part(1).text(REMOTE_JOIN_CODE) == "12345");
  }
  // × while a number is tried stops that, and the number is still there; then it is the menu, with none the next time
  duo.refusal = "", duo.hold = true;
  press("key:ok");
  CHECK(!works("key:1") && !works("back") && r.view == REMOTE_VIEW_CODE);
  frame(OTPV_BTN_CROSS);
  duo.hold = false;
  CHECK(until([] { return can_join(&r); }) && r.view == REMOTE_VIEW_CODE && !strcmp(r.pad.digits, "12345") && !r.message[0]);
  frame(OTPV_BTN_CROSS);
  CHECK(r.view == REMOTE_VIEW_MENU && !wished && press("join") && !r.pad.digits[0] && press("back") && r.view == REMOTE_VIEW_MENU);
  // a site without the service, a game it no longer takes, no network
  for (const char* code : {"NOT_AVAILABLE", "UPDATE_REQUIRED", "SERVER_UNREACHABLE"}) {
    open_menu();
    const int opened = duo.opened;
    duo.find_says = code;
    CHECK(press("quick") && until([=] { return r.message == words(code); }) && r.view == REMOTE_VIEW_MENU && duo.opened == opened && keys() == "quick create join back");
    duo.find_says = "";
    CHECK(press("quick") && !r.message[0] && shows(REMOTE_VIEW_WAITING));
  }
}

static void signing_in() {
  open_menu();
  s_account = 0;
  CHECK(press("create") && wished == REMOTE_WISH_SIGN_IN && r.now->status == REMOTE_OUT);
  wished = REMOTE_WISH_NOTHING, heard = 0;
  for (int i = 0; i < 3; ++i) frame(OTPV_BTN_CIRCLE), frame(OTPV_BTN_CROSS), tap(380, 500);
  CHECK(!wished && !heard);  // the panel is over it
  remote_screen_signed_in(&r, 0);
  CHECK(r.message == words("SIGN_IN_REQUIRED") && r.now->status == REMOTE_OUT);
  frame();
  press("create");
  s_account = 1;
  duo.told();
  remote_screen_signed_in(&r, 1);
  CHECK(shows(REMOTE_VIEW_WAITING) && Fields(duo.last(REMOTE_SAY_JOIN)).part(1).has(REMOTE_JOIN_PRIVATE));
  // a sign-in the server does not take is asked for once more, and then said
  open_menu();
  duo.session_says = "AUTH_REQUIRED";
  press("quick");
  CHECK(until([] { return wished == REMOTE_WISH_SIGN_IN; }) && !r.message[0]);
  wished = REMOTE_WISH_NOTHING;
  remote_screen_signed_in(&r, 1);
  CHECK(until([] { return r.message == words("AUTH_REQUIRED"); }) && !wished);
  CHECK(press("quick") && until([] { return wished == REMOTE_WISH_SIGN_IN; }));
  remote_screen_signed_in(&r, 0);
  CHECK(r.message == words("AUTH_REQUIRED"));
}

// ---------------------------------------------------------------- the two

static void meeting(int seat) {
  meet(seat);
  CHECK((heard & REMOTE_SOUND_JOINED) && !r.met && keys().empty() && r.now->seat == seat);
  CHECK(remote_screen_sitter(&r, seat) == REMOTE_OWN && remote_screen_sitter(&r, 1 - seat) == REMOTE_OTHER);
  CHECK(remote_way_on(REMOTE_AT_ROOM, r.now, 0, r.met) == REMOTE_STAY);
  // three seconds, or a don
  for (int i = 0; i < 29; ++i) frame(0, 0.1f);
  CHECK(!r.met);
  frame(0, 0.2f);
  CHECK(r.met);
  met(seat);
  CHECK(remote_way_on(REMOTE_AT_ROOM, r.now, 0, r.met) == (seat ? REMOTE_STAY : REMOTE_GO_SELECT) && keys() == (seat ? "leave" : ""));
  // leaving is asked twice within three seconds
  if (seat) {
    CHECK(press("leave") && toast() == tr("再按一次离开房间。") && says_nothing());
    for (int i = 0; i < 31; ++i) frame(0, 0.1f);
    CHECK(press("leave") && says_nothing());
    frame(OTPV_BTN_CROSS);
    CHECK(toast().empty() && said(REMOTE_SAY_LEAVE) && shows(REMOTE_VIEW_CODE) && !r.message[0]);
  }
}

static void setup(int seat) {
  set_up(seat);
  const std::string change = seat ? "" : " change", no_change = seat ? "" : " -change";
  // the first course is Oni's without a last one, and the room is told at once
  Bytes m;
  CHECK(said(REMOTE_SAY_SET_SETUP, &m) && Fields(m).part(5).part(2).text(1) == "Oni" && Fields(m).part(5).part(2).whole(3) == 12 && !Fields(m).part(5).whole(3));
  CHECK(r.course == 3 && r.has_song && r.now->block_count == 2 && on("ready"));
  CHECK(keys() == "course:1 course:3 speed- speed+ inverse display random ready" + change + " leave");
  CHECK(!strstr(keys().c_str(), "auto"));
  // courses and options go out one by one
  CHECK(press("course:1") && r.last_course == 1 && said(REMOTE_SAY_SET_SETUP, &m) && Fields(m).part(5).part(2).whole(3) == 11 && Fields(m).part(5).part(2).whole(5) == 4);
  press("course:3"), press("speed+"), press("display"), press("inverse"), press("random"), press("random");
  CHECK(until([&] {
    const Fields s = Fields(duo.last(REMOTE_SAY_SET_SETUP)).part(5).part(2);
    return s.whole(3) == 12 && s.whole(6) == 11 && s.whole(7) == 1 && s.whole(8) == 1 && s.whole(9) == 2;
  }));
  press("random"), press("speed-"), press("speed-");
  CHECK(r.options.random == 0 && r.options.speed == 9);
  duo.partner_sets(setup_of("Normal", 11, 4, 1), 1);
  CHECK(until([] { return remote_partner(r.now)->ready; }) && r.view == REMOTE_VIEW_SETUP);
  duo.partner_sets(setup_of("Normal", 11, 4, 1), 0);
  // ready, and not after all
  CHECK(press("ready") && until([] { return is_ready(r.now); }));
  frame();
  CHECK(keys() == "-course:1 -course:3 -speed- -speed+ -inverse -display -random ready" + no_change + " leave" && on("ready"));
  CHECK(!press("course:1") && press("ready") && until([] { return !is_ready(r.now); }));
  frame();
  CHECK(works("course:1") && r.options.speed == 9 && r.options.display);
  if (seat == 0) {
    // another song: only who picked it puts it back
    CHECK(press("change") && said(REMOTE_SAY_UNPICK_SONG) && shows(REMOTE_VIEW_CHOOSING) && remote_way_on(REMOTE_AT_ROOM, r.now, 0, r.met) == REMOTE_GO_SELECT);
  }
  // the next song begins with the player's own options and the course last chosen
  r.defaults.speed = 15, r.last_course = 1;
  duo.partner_picks();
  CHECK(until([] { return r.view == REMOTE_VIEW_SETUP && r.course == 1; }) && r.options.speed == 15 && !r.options.display);
  // what the room has of this player is kept, as after a connection that was made again
  duo.change([](DuoRoom&) { duo.me()->has_setup = 1, duo.me()->setup = setup_of("Oni", 12, 8, 1).bytes(), ++duo.room.round; });
  CHECK(until([] { return r.course == 3; }) && r.options.speed == 20 && r.options.inverse && r.options.random == 1);
}

static void a_song_nobody_has() {
  for (int seat = 0; seat < 2; ++seat) {
    met(seat);
    duo.before([](DuoRoom&) { duo.json = ""; });
    duo.change([](DuoRoom&) { duo.choose("elsewhere", CHART); });
    CHECK(shows(REMOTE_VIEW_SETUP) && !r.has_song && r.course == -1 && keys() == (seat ? "leave" : "change leave") && on(seat ? "leave" : "change") && says_nothing());
  }
}

static void rounds(int seat) {
  set_up(seat);
  duo.told();
  duo.partner_sets(setup_of("Normal", 11, 4), 1);
  press("ready");
  CHECK(until([] { return r.pending != 0; }) && r.view == REMOTE_VIEW_STARTING && (heard & REMOTE_SOUND_STARTED) && keys() == "leave");
  // it could not be loaded here: back to the setup, which says whose fault it was until another begins
  CHECK(r.pending == r.now->play.round);
  r.launched = r.pending, r.pending = 0;
  CHECK(remote_load_failed("LOAD_FAILED") && shows(REMOTE_VIEW_SETUP) && until([&] { return r.failure == noticed("LOAD_FAILED", seat); }));
  frame();
  CHECK(!is_ready(r.now) && on("ready") && toast().empty());
  duo.partner_sets(setup_of("Normal", 11, 4), 1);
  press("ready");
  CHECK(until([] { return r.pending != 0; }) && !r.failure[0]);
  r.launched = r.pending, r.pending = 0;
  duo.falls("LOAD_TIMEOUT", 1 - seat);
  CHECK(shows(REMOTE_VIEW_SETUP) && until([&] { return r.failure == noticed("LOAD_TIMEOUT", 1 - seat); }));
  // and another song has nothing to do with it
  duo.partner_picks(std::string(32, 'd'));
  CHECK(until([] { return !r.failure[0]; }));
  // it is played on without this player, and then over
  duo.change([](DuoRoom& room) { room.phase = REMOTE_PLAYING, duo.me()->left_play = 1; });
  CHECK(shows(REMOTE_VIEW_PARTNER_PLAYING) && keys() == "leave");
  duo.change([](DuoRoom& room) { room.phase = REMOTE_RESULT; });
  CHECK(shows(REMOTE_VIEW_OVER) && keys() == "again leave" && on("again"));
  duo.told();
  CHECK(press("again") && until([] { return remote_me(r.now)->again; }) && press("again") && until([] { return !remote_me(r.now)->again; }) && duo.times(REMOTE_SAY_AGAIN) == 2);
  // a server about to be replaced begins nothing new
  duo.tell("DRAINING");
  CHECK(until([] { return r.draining != 0; }) && toast() == noticed("DRAINING"));
  frame();
  CHECK(!works("again") && on("leave"));
}

static void turned_down() {
  met(0);
  for (const char* code : {"SONG_UNAVAILABLE", "NOT_CHOOSER"}) {
    duo.tell(code, 0);
    CHECK(until([=] { return toast() == noticed(code); }) && !r.failure[0]);
  }
  // what was said of one step is over with it
  duo.partner_picks();
  CHECK(shows(REMOTE_VIEW_SETUP) && toast().empty());
}

// Each phase of a room, from the first song's choosing on.
static const struct { int phase; RemoteView view; } PHASES[] = {
    {REMOTE_SELECT, REMOTE_VIEW_CHOOSING}, {REMOTE_SETUP, REMOTE_VIEW_SETUP}, {REMOTE_LOADING, REMOTE_VIEW_STARTING}, {REMOTE_STARTING, REMOTE_VIEW_STARTING},
    {REMOTE_PLAYING, REMOTE_VIEW_PARTNER_PLAYING}, {REMOTE_RESULT, REMOTE_VIEW_OVER}};
static void at_phase(int phase, int seat) {
  met(seat);
  duo.change([=](DuoRoom& room) {
    if (phase > REMOTE_SELECT) duo.choose("fanmade", CHART);
    room.phase = phase;
    if (phase >= REMOTE_STARTING) room.match = std::string(32, 'e');
    if (phase == REMOTE_PLAYING) duo.me()->left_play = 1;
  });
}

static void ends() {
  for (const auto& p : PHASES)
    for (const char* code : {"PARTNER_LEFT", "IDLE", "REPLACED"}) {
      at_phase(p.phase, 1);
      CHECK(shows(p.view));
      duo.change([](DuoRoom& room) { room.completed = 1; });
      CHECK(until([] { return r.now->room.completed == 1; }));
      duo.close(code);
      CHECK(shows(REMOTE_VIEW_ENDED) && keys() == "find menu exit" && on("find") && !strcmp(r.now->code, code) && !wished && toast().empty());
      CHECK(remote_screen_sitter(&r, 1) == REMOTE_OWN && remote_screen_sitter(&r, 0) == REMOTE_NOBODY && notice_here().empty());
    }
  // each way on
  duo.fresh(0), duo.told();
  CHECK(press("find") && shows(REMOTE_VIEW_WAITING) && Fields(duo.last(REMOTE_SAY_JOIN)).part(1).has(REMOTE_JOIN_QUICK) && !r.met && !r.has_song);
  met(1);
  duo.close("PARTNER_LEFT");
  CHECK(shows(REMOTE_VIEW_ENDED) && press("menu") && r.view == REMOTE_VIEW_MENU && !r.message[0] && !wished);
  met(1);
  duo.close("PARTNER_LEFT");
  CHECK(shows(REMOTE_VIEW_ENDED));
  frame(OTPV_BTN_CROSS);
  CHECK(r.view == REMOTE_VIEW_MENU && !wished);
  met(1);
  duo.close("PARTNER_LEFT");
  CHECK(shows(REMOTE_VIEW_ENDED) && press("exit") && wished == REMOTE_WISH_LEAVE && r.has_left && remote_look()->status == REMOTE_OUT && !remote_look()->code[0]);
  // from the result it is asked for on the way here
  open_menu();
  duo.told();
  r.find_again = 1;
  remote_screen_open(&r, 0);
  CHECK(!r.find_again && shows(REMOTE_VIEW_WAITING) && !r.now->room.code[0]);
}

static void lost() {
  for (const auto& p : PHASES) {
    // the partner's line
    at_phase(p.phase, 1);
    CHECK(shows(p.view) && notice_here().empty());
    duo.partner_connected(0);
    CHECK(until([] { return notice_here() == tr("对方连接中断，正在等待对方回来…"); }) && r.view == p.view);
    duo.partner_connected(1);
    CHECK(until([] { return notice_here().empty(); }));
    // the own: the view stays, and it is said that it is back
    const std::string before = keys();
    duo.answers(false);
    duo.cut();
    CHECK(until([] { return r.now->status == REMOTE_RECONNECTING; }) && r.view == p.view && notice_here() == tr("连接中断，正在重连…") && keys() == before);
    duo.answers(true);
    CHECK(until([] { return r.now->status == REMOTE_CONNECTED; }, 20) && toast() == tr("已重新连上。") && r.view == p.view && notice_here().empty());
  }
  // what is chosen meanwhile is sent once it is back
  set_up(1);
  duo.answers(false), duo.cut();
  CHECK(until([] { return r.now->status == REMOTE_RECONNECTING; }) && press("course:1") && press("inverse"));
  duo.answers(true);
  CHECK(until([] {
    const Fields s = Fields(duo.last(REMOTE_SAY_SET_SETUP)).part(5).part(2);
    return s.whole(3) == 11 && s.whole(7) == 1;
  }, 20));
  // the place was not kept
  met(1);
  duo.refusal = "RESUME_REFUSED";
  duo.cut();
  CHECK(shows(REMOTE_VIEW_ENDED, 20) && !strcmp(r.now->code, "RESUME_REFUSED"));
}

static void idle() {
  met(1);
  char text[128];
  duo.change([](DuoRoom& room) { room.left_ms = 61500; });
  CHECK(until([] { return remote_left_ms(r.now, grpc_now()) > 0; }) && remote_idle_seconds(r.now, grpc_now()) == -1);
  duo.change([](DuoRoom& room) { room.left_ms = 42000; });
  CHECK(until([] { return remote_idle_seconds(r.now, grpc_now()) > 0; }) && remote_idle_seconds(r.now, grpc_now()) == 42);
  remote_idle_text(r.now, grpc_now(), text, sizeof text);
  CHECK(strstr(text, "42"));
  CHECK(remote_idle_seconds(r.now, grpc_now() + 100) == 0);
  duo.change([](DuoRoom& room) { duo.choose("fanmade", CHART), room.phase = REMOTE_LOADING; });
  CHECK(until([] { return r.now->room.phase == REMOTE_LOADING; }) && remote_idle_seconds(r.now, grpc_now()) == -1);
}

static void elsewhere() {
  // over song select: whose turn, the pick on its way, a toast in place of the notice
  met(0);
  r.up = 0;
  const auto follow = [](const std::function<bool()>& done) {
    for (const double by = grpc_now() + 5; grpc_now() < by; usleep(500)) {
      remote_screen_follow(&r, 0.0005f);
      if (done()) return true;
    }
    return false;
  };
  char text[256];
  remote_banner_text(&r, text, sizeof text);
  CHECK(!strcmp(text, tr("轮到你选歌")));
  duo.partner_connected(0);
  CHECK(follow([] { return remote_notice_line(&r, REMOTE_AT_SELECT)[0] != 0; }));
  CHECK(!remote_notice_line(&r, REMOTE_AT_ELSEWHERE)[0]);
  CHECK(!remote_screen_ask_leave(&r) && !remote_notice_line(&r, REMOTE_AT_SELECT)[0] && toast() == tr("再按一次离开房间。"));
  CHECK(remote_screen_ask_leave(&r) && toast().empty());
  CHECK(follow([] { return !strcmp(remote_look()->code, "LEFT"); }) && remote_way_on(REMOTE_AT_SELECT, r.now, 1, r.met) == REMOTE_GO_ROOM);
  remote_screen_open(&r, 0);
  CHECK(r.view == REMOTE_VIEW_MENU && !r.message[0]);
  // the room is over while the play goes on: said there, but not that the partner went, which the lanes say
  for (const char* code : {"IDLE", "PARTNER_LEFT"}) {
    met(0);
    r.up = 0, r.in_play = 1;
    duo.close(code);
    CHECK(follow([] { return r.now->status == REMOTE_OUT; }) && toast() == (strcmp(code, "IDLE") ? "" : words(code)));
    remote_screen_open(&r, 0);
    CHECK(r.view == REMOTE_VIEW_ENDED);
    r.in_play = 0;
  }
}

static void mashing() {  // every plate there is, as fast as frames come
  static const uint32_t BUTTONS[] = {OTPV_BTN_CIRCLE, OTPV_BTN_RIGHT, OTPV_BTN_CIRCLE, OTPV_BTN_DOWN, OTPV_BTN_CROSS, OTPV_BTN_LEFT, OTPV_BTN_UP};
  unsigned seed = 7;
  int seen[REMOTE_VIEW_ENDED + 1] = {0}, choosing = 0;
  open_menu();
  for (int i = 0; i < 12000 || (i < 500000 && seen[REMOTE_VIEW_SETUP] < 100); ++i) {
    seed = seed * 1103515245u + 12345u;
    if (touch) tap((float)(seed >> 8 & 2047) * 0.94f, (float)(seed >> 19 & 1023) * 1.05f), frame();
    else frame(BUTTONS[(seed >> 16) % 7]);
    if (r.signing_in) remote_screen_signed_in(&r, 1);
    if (r.has_left) remote_screen_open(&r, 1);
    if (i % 20 == 10 && r.view == REMOTE_VIEW_WAITING && r.now->room.member_count == 1) duo.partner_enters();
    choosing = r.view == REMOTE_VIEW_CHOOSING ? choosing + 1 : 0;
    if (choosing == 2) duo.partner_picks();
    if (i % 700 == 699 && r.now->room.member_count == 2 && r.now->status == REMOTE_CONNECTED) duo.close("PARTNER_LEFT");
    if (r.now->status == REMOTE_OUT) duo.before([](DuoRoom& room) { if (!duo.open) room.members.clear(), room.code.clear(), room.phase = REMOTE_WAITING_ROOM; });
    ++seen[r.view];
    if (i % 4 == 0) usleep(300);
    if (duo.open > 1) { CHECK(!"two streams"); break; }
  }
  CHECK(seen[REMOTE_VIEW_MENU] && seen[REMOTE_VIEW_WAITING] && seen[REMOTE_VIEW_CHOOSING] && seen[REMOTE_VIEW_SETUP]);
  printf("     %d frames in the menu, %d waiting, %d choosing, %d in the setup, %d streams\n", seen[REMOTE_VIEW_MENU], seen[REMOTE_VIEW_WAITING], seen[REMOTE_VIEW_CHOOSING], seen[REMOTE_VIEW_SETUP], (int)duo.opened);
  remote_stop();
  CHECK(duo.open == 0);
}

// ---------------------------------------------------------------- how it looks

static float before[960 * 544][3];
static int outside;
static void clean() {
  text_frame();
  gfx_soft_clear(OTPV_RGB(40, 90, 120));
  memcpy(before, gfx_soft_pixels(), sizeof before);
}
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
static void draw_all() {
  remote_screen_draw_back(&r);
  remote_screen_draw(&r);
  remote_screen_lines(&r, REMOTE_AT_ROOM);
}
static void shot(const char* name) {
  for (int i = 0; i < 2; ++i) {  // texts settle where they are (text.c)
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    draw_all();
  }
  const std::string path = s_dir + "/" + name + "_" + lang_code() + ".png";
  CHECK(gfx_soft_save_png(path.c_str()));
}

static void where() {  // RemoteRoomScene.Build.cs
  const auto is = [](const char* key, float w, float h, float x, float y) {
    const int i = plates_find(&r.ui, key);
    if (i < 0) return false;
    const Plate& p = r.ui.plates[i];
    return p.w == w && p.h == h && p.x == x && p.y == y;
  };
  open_menu();
  CHECK(is("quick", 520, 340, 380, 500) && is("create", 520, 340, 960, 500) && is("join", 520, 340, 1540, 500) && is("back", 300, 92, 210, 950));
  press("quick");
  CHECK(is("cancel", 380, 92, 960, 850));
  set_up(0);
  CHECK(is("course:1", 150, 132, 879, 480) && is("course:3", 150, 132, 1041, 480) && is("speed-", 80, 88, 600, 634) && is("speed+", 80, 88, 830, 634) && is("inverse", 148, 116, 965, 634));
  CHECK(is("display", 148, 116, 1125, 634) && is("random", 148, 116, 1285, 634) && is("ready", 480, 104, 960, 806) && is("change", 380, 84, 760, 920) && is("leave", 380, 92, 1160, 920));
}

static void looks() {
  for (int l = 0; l < LANGUAGES; ++l) {
    char text[256];
    lang_set((Lang)l);
    outside = 0;
    open_menu();
    shot("menu");
    // what is said of a code fits its line, on one row, and the heading of a room that ended
    for (const char* code : {"PARTNER_LEFT", "ROOM_NOT_FOUND", "BAD_ROOM_CODE", "ROOM_FULL", "SAME_ACCOUNT", "RULES_MISMATCH", "UPDATE_REQUIRED", "RESUME_REFUSED", "REPLACED", "IDLE", "DRAINING",
                             "SIGN_IN_REQUIRED", "AUTH_REQUIRED", "BANNED", "SERVER_FULL", "A_CODE_OF_A_LATER_SERVER_XXXXX"}) {
      remote_error_text(code, text, sizeof text);
      clean(), room_line_draw(LINE_MESSAGE, text), inside(code, 209, 751, 1711, 849);
      clean(), line(text, 968, 1080), inside(code, 419, 931, 1501, 1005);
      clean(), heading(text, tr("本局你的成绩已保留。")), inside(code, 549, 374, 1371, 566);
    }
    for (const char* code : {"NOT_CHOOSER", "SONG_UNAVAILABLE", "LOAD_FAILED", "AUDIO_MISMATCH", "CHART_MISMATCH", "LOAD_TIMEOUT", "START_VOIDED", "DRAINING"})
      for (int whose = -1; whose < 2; ++whose) {
        clean(), plate_label_in(noticed(code, whose).c_str(), 30, 960, 372, CENTRE_W, PLATE_GOLD, 1, 0), inside(code, 544, 340, 1376, 404)  /* with the outline */;
        clean(), room_line_draw(LINE_REMOTE_TOAST, noticed(code, whose).c_str()), inside(code, 299, 963, 1621, 1069);
      }
    for (const char* notice : {tr("连接中断，正在重连…"), tr("对方连接中断，正在等待对方回来…")}) clean(), room_line_draw(LINE_REMOTE_NOTICE, notice), inside(notice, 599, 13, 1581, 91);
    // song select's corner has the three over one another, above the jacket (SongSelectScene, from 272)
    for (const char* toast_text : {tr("再按一次离开房间。"), tr("只能选双方都能下载的在线歌曲。"), tr("服务器即将更新，不能再开始新的一首。")}) {
      snprintf(text, sizeof text, tr("再过 %d 秒没有操作，房间就会关闭。"), 60);
      clean();
      float top = room_line_draw_corner(LINE_BANNER, ROOM_CORNER_TOP, text);
      top = room_line_draw_corner(LINE_REMOTE_TOAST, top, toast_text);
      inside(toast_text, 1465, 13, 1907, 272);
    }

    open_menu();
    duo.refusal = "ROOM_NOT_FOUND";
    press("join"), type("10001"), press("key:ok");
    until([] { return r.message[0] != 0; });
    shot("code");
    open_menu();
    press("create"), shows(REMOTE_VIEW_WAITING);
    r.clock = 1.2f;
    shot("waiting_friend");
    open_menu();
    press("quick"), shows(REMOTE_VIEW_WAITING);
    shot("waiting_anyone");
    meet(0);
    shot("meeting");
    met(1);
    shot("partner_picks");
    set_up(0);
    duo.partner_sets(setup_of("Normal", 11, 4, 1), 1);
    until([] { return remote_partner(r.now)->ready; });
    shot("setup");
    // every value an option can have, on the longest row of options there is
    r.options = {40, 1, 1, 1};
    clean(), draw_seat_card(&r, 0), inside("a seat's card", 300 - 231, 868 - 96, 300 + 231, 868 + 96);
    for (int v = 0; v < 3; ++v)
      for (const char* key : {"inverse", "display", "random"}) {
        const int i = plates_find(&r.ui, key);
        const Plate p = r.ui.plates[i];
        clean();
        plate_label(!strcmp(key, "inverse") ? tr("阴阳") : !strcmp(key, "display") ? tr("消失") : tr("随机"), 26, p.x, p.y - 26, 130, 1, 0);
        plate_label(!strcmp(key, "random") ? random_text(v) : on_off(v & 1), 34, p.x, p.y + 18, 130, 1, 0);
        inside(key, p.x - 74, p.y - 58, p.x + 74, p.y + 58);
      }
    press("ready");
    until([] { return is_ready(r.now) || r.view == REMOTE_VIEW_STARTING; });
    shot("starting");
    remote_load_failed("LOAD_FAILED");
    until([] { return r.failure[0] != 0; });
    frame();
    shot("setup_failed");
    duo.partner_connected(0);
    until([] { return !notice_here().empty(); });
    shot("partner_away");
    met(1);
    duo.change([](DuoRoom&) { duo.choose("elsewhere", CHART); });
    shows(REMOTE_VIEW_SETUP);
    shot("setup_no_song");
    at_phase(REMOTE_PLAYING, 1), shows(REMOTE_VIEW_PARTNER_PLAYING);
    shot("partner_playing");
    at_phase(REMOTE_RESULT, 1), shows(REMOTE_VIEW_OVER);
    duo.change([](DuoRoom& room) { room.left_ms = 42000, duo.other()->again = 1; });
    until([] { return remote_partner(r.now)->again; });
    shot("over");
    duo.close("PARTNER_LEFT"), shows(REMOTE_VIEW_ENDED);
    shot("ended");
    // the plates' own words
    for (int i = 0; i < r.ui.count; ++i) {
      const Plate p = r.ui.plates[i];
      clean(), plate_label(p.text, p.size, p.x, p.y - 3, p.w - 36, 1, 0), inside(p.key, p.x - p.w / 2, p.y - p.h / 2, p.x + p.w / 2, p.y + p.h / 2);
    }
    CHECK(outside == 0);
  }
  lang_set(LANG_ZH);
}

static void pictures() {
  size_t bytes = 0;
  int n = 0;
  for (; remote_screen_picture(n); ++n) {
    const GfxTexture* t = skin_get(remote_screen_picture(n));
    CHECK(t);
    if (!t) continue;
    const int w = gfx_texture_width(t), h = gfx_texture_height(t);
    printf("     %-34s %4d x %-4d %7d bytes\n", remote_screen_picture(n), w, h, w * h * 4);
    bytes += (size_t)w * (size_t)h * 4;
  }
  printf("     %d pictures, %zu bytes\n", n, bytes);
  CHECK(remote_screen_ready() && skin_cached("") - skin_cached("hints/") == n);
  remote_screen_close(&r);
  CHECK(skin_cached("") == skin_cached("hints/"));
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
  for (int by = 0; by < 2; ++by) {
    touch = by;
    printf("%s\n", touch ? "with fingers" : "with keys");
    menu();
    numbers();
    signing_in();
    for (int seat = 0; seat < 2; ++seat) meeting(seat), setup(seat), rounds(seat);
    a_song_nobody_has();
    turned_down();
    idle();
    elsewhere();
    ends();
    mashing();
  }
  touch = false;
  by_place();
  lost();
  where();
  looks();
  pictures();
  remote_stop();
  skin_shutdown();
  printf("remote_screen_test: %d checks, %d failures\n", checks, failures);
  return failures != 0;
}
