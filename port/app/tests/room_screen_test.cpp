// The rooms' screen (room_screen.c) over the real session and its thread, with a room the test plays the server of, after
// MultiRoomFlowTests: every way in and out of a room, who may press what in which state, where the focus goes, what is
// said, with keys and with fingers; that no text leaves its place; and the game around it: cover, pictures, sign-in.
//   room_screen_test <folder> <skin> <fonts> <stage>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../src/game.h"
#include "../src/online.h"
#include "../src/pictures.h"
#include "../src/ui_font.h"

static std::map<std::string, std::string> portraits;  // by address; "" while it is on its way
static std::map<std::string, int> portraits_asked;
static int fake_picture(const char* url, char* path, int size) {
  ++portraits_asked[url];
  const auto at = portraits.find(url);
  if (at == portraits.end()) return -1;
  snprintf(path, (size_t)size, "%s", at->second.c_str());
  return at->second.empty() ? 0 : 1;
}
#define online_picture fake_picture
extern "C" {
#include "../src/text.h"
#include "../src/room_screen.c"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each
}
#include "plates_walk.h"
#include "room_desk.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)
static std::string s_dir;

// ---------------------------------------------------------------- the player

static RoomScreen r;
static unsigned heard;   // the sounds since the last look
static RoomWish wished;  // the last that was not nothing
static bool touch;       // plates are tapped, else walked to and pressed

static void frame(uint32_t pressed = 0, float dt = 1.f / 60) {
  const RoomWish w = room_screen_update(&r, dt, pressed);
  if (w) wished = w;
  heard |= room_screen_sounds(&r);
}
static void tap(float x, float y) {
  const RoomWish w = room_screen_tap(&r, (int)x, (int)y);
  if (w) wished = w;
  heard |= room_screen_sounds(&r);
}
static bool until(const std::function<bool()>& done, double sec = 5) {
  for (const double by = grpc_now() + sec; grpc_now() < by; usleep(500)) {
    frame(0, 0.0005f);
    if (done()) return true;
  }
  return false;
}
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
  room_error_text(code, text, sizeof text);
  return text;
}
static std::string toast() { return room_toast_text(&r.toast); }
static void walk(const char* key) {
  for (int i = 0; i <= PLATES_MAX && !on(key); ++i) frame(plates_walk(&r.ui, key));
  CHECK(on(key));
}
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

static Bytes for_all(const FakeRoom& room) {  // the same, public
  const Bytes b = room.bytes();
  PbIn in = pb_in(b.data(), b.size());
  PbField f;
  pb_next(&in, &f);
  return field(2, Bytes((const char*)f.bytes.at, (size_t)(f.bytes.end - f.bytes.at)) + field(2, 1));
}
static void open_menu() {
  multi_stop();
  multi_use(&FAKE);
  s_account = 1;
  desk.hold = desk.mute = false;
  desk.find_says = desk.session_says = "";
  greet({welcome(), of(1).bytes()});
  told();
  room_screen_open(&r, 1);
  room_screen_sounds(&r);
  heard = 0, wished = ROOM_WISH_NOTHING;
}
static bool settled() { return !r.busy; }
static bool in_room() { return r.view == ROOM_VIEW_ROOM && r.now->status == MULTI_IN_ROOM; }
static void enter(const FakeRoom& room, const char* by = "create") {
  open_menu();
  greet({welcome(), room.bytes()});
  CHECK(press(by) && until(in_room));
  heard = 0;
  told();
}
static bool shows(const FakeRoom& room) {  // sent, and seen
  const unsigned before = r.now->rooms;
  push(room.bytes());
  return until([&] { return r.now->rooms != before; });
}
static bool said_to_room(int kind, std::string* part = nullptr) {
  const double by = grpc_now() + 5;
  while (grpc_now() < by) {
    for (const Bytes& m : told())
      if (kind_of(m) == kind) {
        if (part) *part = part_of(m, 1);
        return true;
      }
    frame(0, 0.0005f);
    usleep(500);
  }
  return false;
}
static bool says_nothing() {
  for (int i = 0; i < 40; ++i) frame(0, 0.0005f), usleep(500);
  for (const Bytes& m : told())
    if (kind_of(m) != MULTI_SAY_PING) return false;
  return true;
}

// ---------------------------------------------------------------- the menu and the number

static void menu() {
  open_menu();
  CHECK(r.view == ROOM_VIEW_MENU && keys() == "quick create join back" && on("quick") && !r.message[0] && !heard);
  if (!touch) {
    frame(OTPV_BTN_LEFT), frame(OTPV_BTN_L), frame(OTPV_BTN_R);
    CHECK(on("quick") && !heard);  // the edge, and one page alone
    frame(OTPV_BTN_DOWN);
    CHECK(on("back") && heard == ROOM_SOUND_KA);
    frame(OTPV_BTN_UP);
    CHECK(on("quick"));
  }
  heard = 0;

  // each way in says who it wants to be with
  const struct { const char* key; int field; const char* value; } WAYS[] = {{"quick", 1, ""}, {"create", 2, ""}};
  for (const auto& way : WAYS) {
    open_menu();
    desk.hold = true;
    CHECK(press(way.key) && r.busy && r.message == std::string(tr("连接中…")) && (heard & ROOM_SOUND_DON));
    frame();
    CHECK(keys() == "-quick -create -join -back" && on(""));
    // pressing on does nothing, and × neither
    heard = 0;
    for (int i = 0; i < 20; ++i) frame(OTPV_BTN_CIRCLE), frame(OTPV_BTN_CROSS), tap(380, 500), tap(210, 950);
    CHECK(r.busy && !wished && heard == ROOM_SOUND_KA && r.view == ROOM_VIEW_MENU);
    desk.hold = false;
    CHECK(until(in_room) && !r.busy && !r.message[0] && desk.open == 1);
    const std::vector<Bytes> got = told();
    int joins = 0;
    for (const Bytes& m : got) joins += kind_of(m) == MULTI_SAY_JOIN;
    CHECK(joins == 1 && part_of(got[0], (uint32_t)way.field) == way.value);
  }

  open_menu();
  CHECK(press("join") && r.view == ROOM_VIEW_CODE && on("key:ok") && keys().find("back") != std::string::npos);
  CHECK(press("key:ok") && toast() == words("BAD_ROOM_CODE") && !r.busy);
  type("4821");
  CHECK(!strcmp(r.pad.digits, "4821") && press("key:ok") && !r.busy && toast() == words("BAD_ROOM_CODE"));
  CHECK(press("key:delete") && !strcmp(r.pad.digits, "482"));
  type("139");
  CHECK(!strcmp(r.pad.digits, "48213"));
  desk.hold = true;
  CHECK(press("key:ok") && r.busy && !strcmp(r.message, tr("连接中…")));
  frame();
  CHECK(r.view == ROOM_VIEW_CODE && !works("key:1") && !works("back"));
  desk.hold = false;
  CHECK(until(in_room) && !r.entering && !r.pad.digits[0]);
  CHECK(part_of(told()[0], 3) == "48213");

  // × in the entry goes back to the menu, with nothing typed the next time; a second one leaves
  open_menu();
  press("join");
  type("12");
  frame(OTPV_BTN_CROSS);
  CHECK(r.view == ROOM_VIEW_MENU && !wished && on("quick"));
  press("join");
  CHECK(!r.pad.digits[0] && press("back") && r.view == ROOM_VIEW_MENU && !wished);
  heard = 0;
  if (touch) press("back");
  else frame(OTPV_BTN_CROSS);
  CHECK(wished == ROOM_WISH_LEAVE && r.has_left && (heard & ROOM_SOUND_KA));
  // and after that nothing is taken
  heard = 0, wished = ROOM_WISH_NOTHING;
  for (int i = 0; i < 5; ++i) frame(OTPV_BTN_CIRCLE), frame(OTPV_BTN_CROSS), tap(380, 500);
  CHECK(!heard && !wished && !r.busy && multi_look()->status == MULTI_OUT);

  // × while a number is joined: the menu is there again, and the room comes all the same
  open_menu();
  press("join");
  type("48213");
  desk.hold = true;
  press("key:ok");
  frame(OTPV_BTN_CROSS);
  CHECK(r.view == ROOM_VIEW_MENU && r.busy);
  desk.hold = false;
  CHECK(until(in_room));
}

static void refused() {
  const char* const CODES[] = {"ROOM_FULL", "ROOM_NOT_FOUND", "ROOM_BUSY", "UPDATE_REQUIRED", "BANNED", "SERVER_FULL", "ALREADY_IN_ROOM"};
  for (const char* code : CODES) {
    open_menu();
    greet({closed(code)});
    press("join");
    type("10001");
    press("key:ok");
    CHECK(until(settled) && r.view == ROOM_VIEW_CODE && r.message == words(code) && !strcmp(r.pad.digits, "10001") && works("key:ok"));
    // the number can be put right
    greet({welcome(), of(1).bytes()});
    CHECK(press("key:delete"));
    type("2");
    press("key:ok");
    CHECK(until(in_room) && !r.message[0]);
  }
  // no network, no such service, a version of another protocol: said by the services before a stream is opened
  const char* const FOUND[] = {"SERVER_UNREACHABLE", "NOT_AVAILABLE", "UPDATE_REQUIRED", "TIMEOUT"};
  for (const char* code : FOUND) {
    open_menu();
    const int opened = desk.opened;
    desk.find_says = code;
    CHECK(press("quick") && until(settled) && r.view == ROOM_VIEW_MENU && r.message == words(code) && desk.opened == opened);
    CHECK(keys() == "quick create join back");
    desk.find_says = "";
    CHECK(press("quick") && until(in_room));
  }
  open_menu();
  greet({closed("SOMETHING_NEW")});
  press("quick");
  CHECK(until(settled) && strstr(r.message, "SOMETHING_NEW") && r.message == words("SOMETHING_NEW"));
  CHECK(press("join") && !r.message[0]);  // the entry begins without it
}

static void signing_in() {
  open_menu();
  s_account = 0;
  CHECK(press("create") && wished == ROOM_WISH_SIGN_IN && !r.busy && multi_look()->status == MULTI_OUT);
  // the panel is over it: nothing here is pressed
  wished = ROOM_WISH_NOTHING, heard = 0;
  for (int i = 0; i < 3; ++i) frame(OTPV_BTN_CIRCLE), frame(OTPV_BTN_CROSS), tap(380, 500);
  CHECK(!wished && !heard);
  room_screen_signed_in(&r, 0);
  CHECK(r.message == words("SIGN_IN_REQUIRED") && !r.busy);
  // as a guest is no account
  press("create");
  room_screen_signed_in(&r, 1);
  CHECK(r.message == words("SIGN_IN_REQUIRED") && !r.busy);
  // the way that was asked for goes on
  press("join");
  type("48213");
  press("key:ok");
  CHECK(wished == ROOM_WISH_SIGN_IN);
  s_account = 1;
  room_screen_signed_in(&r, 1);
  CHECK(r.busy && until(in_room) && part_of(told()[0], 3) == "48213");

  // a sign-in the server does not take is asked for once more, and then said
  open_menu();
  desk.session_says = "AUTH_REQUIRED";
  press("quick");
  CHECK(until(settled) && wished == ROOM_WISH_SIGN_IN && !r.message[0]);
  wished = ROOM_WISH_NOTHING;
  room_screen_signed_in(&r, 1);
  CHECK(until(settled) && !wished && r.message == words("AUTH_REQUIRED"));
  press("quick");
  CHECK(until(settled) && wished == ROOM_WISH_SIGN_IN);
  room_screen_signed_in(&r, 0);
  CHECK(r.message == words("AUTH_REQUIRED"));
}

// ---------------------------------------------------------------- the room

static void lobby() {
  enter(of(1));
  CHECK(keys() == "open -start stamps leave" && on("stamps") && r.now->room.max_members == 5);
  CHECK(shows(of(2)) && keys() == "kick:" + RIVAL + " open start stamps leave" && on("start") && heard == ROOM_SOUND_JOINED);
  heard = 0;

  std::string who;
  CHECK(press("start") && said_to_room(MULTI_SAY_LOCK_MEMBERS));

  // opening takes two presses within three seconds
  CHECK(press("open") && toast() == tr("再按一次公开房间，之后不能改回。") && says_nothing());
  for (int i = 0; i < 31; ++i) frame(0, 0.1f);
  CHECK(press("open") && says_nothing() && press("open") && said_to_room(MULTI_SAY_OPEN_ROOM));
  push(for_all(of(2)));
  CHECK(until([] { return r.now->room.is_public; }) && !has("open") && works("start"));

  // so does a kick, of the same one
  CHECK(shows(of(3)));
  const std::string b = "kick:" + RIVAL, c = "kick:" + std::string(32, 'c');
  CHECK(press(b.c_str()) && toast().find("Katsu") != std::string::npos && press(c.c_str()) && toast().find("三郎") != std::string::npos && says_nothing());
  CHECK(press(c.c_str()) && said_to_room(MULTI_SAY_KICK, &who) && who == std::string(32, 'c'));
  CHECK(shows(of(2)) && !has(c.c_str()) && has(b.c_str()));

  // and leaving, whichever way it is asked for
  frame(OTPV_BTN_CROSS);
  CHECK(toast() == TRC("room", "再按一次退出房间。") && says_nothing() && in_room());
  CHECK(press("leave") && toast().empty() && until([] { return r.view == ROOM_VIEW_MENU; }) && !r.message[0] && !wished && keys() == "quick create join back" && on("quick"));
  CHECK(desk.open == 0);

  // a guest
  enter(of(3, RIVAL.c_str()), "quick");
  CHECK(keys() == "stamps leave" && on("stamps"));
  // the host goes and it is this player's now
  FakeRoom left = of(3);
  left.members.erase(left.members.begin() + 1);
  CHECK(shows(left) && keys() == "kick:" + std::string(32, 'c') + " open start stamps leave" && on("start") && !(heard & ROOM_SOUND_JOINED));
  CHECK(shows(of(3, RIVAL.c_str())) && keys() == "stamps leave" && on("stamps"));
  // told no
  push(notice("NOT_HOST"));
  CHECK(until([] { return toast() == words("NOT_HOST"); }) && in_room());

  // nobody to begin with while the others are not back, or lost
  FakeRoom two = of(2);
  two.members[1].more = field(14, 1);
  enter(two);
  CHECK(has("start") && !works("start") && on("stamps"));
  two = of(3);
  two.members[1].more = field(14, 1);
  CHECK(shows(two) && works("start") && on("start"));
  two = of(2);
  two.members[1].more = Bytes("\x28\x00", 2);  // connected: false, which pb.h leaves out
  CHECK(shows(two) && !works("start") && on("stamps"));
}

static void focus() {
  if (touch) return;
  // Within a state the focus stays where the player has put it, whoever comes or goes.
  enter(of(2));
  CHECK(on("start"));
  walk("leave");
  CHECK(shows(of(4)) && on("leave") && shows(of(1)) && on("leave") && shows(of(2)) && on("leave"));
  // What it was on is gone: the nearest thing that is wanted.
  walk(("kick:" + RIVAL).c_str());
  CHECK(shows(of(1)) && on("stamps"));
  CHECK(shows(of(2)) && on("stamps"));  // and there it stays now
  // On start until somebody goes: not to be pressed any more.
  walk("start");
  CHECK(on("start") && shows(of(1)) && !on("start") && !on("") && press("stamps"));
  frame(OTPV_BTN_CROSS);
  // One comes while the button is held to kick another: the question is asked of a name, not of a place.
  FakeRoom three = of(3);
  CHECK(shows(three));
  walk(("kick:" + std::string(32, 'c')).c_str());
  frame(OTPV_BTN_CIRCLE);
  three.members.erase(three.members.begin() + 1);
  CHECK(shows(three) && on(("kick:" + std::string(32, 'c')).c_str()));
  told();
  std::string who;
  frame(OTPV_BTN_CIRCLE);
  CHECK(said_to_room(MULTI_SAY_KICK, &who) && who == std::string(32, 'c'));
}

// By key: where each of the four leads from it, "" where it stays.
struct Ways { std::string from, left, right, up, down; };
static void leads(const std::vector<Ways>& all) {
  static const uint32_t KEYS[4] = {OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_UP, OTPV_BTN_DOWN};
  for (const Ways& w : all) {
    const std::string to[4] = {w.left, w.right, w.up, w.down};
    for (int k = 0; k < 4; ++k) {
      r.ui.keeps_column = 0;
      CHECK(plates_focus(&r.ui, w.from.c_str()));
      frame(KEYS[k]);
      const std::string want = to[k].empty() ? w.from : to[k];
      if (!on(want.c_str())) printf("from %s by key %d: %s, not %s\n", w.from.c_str(), k, plates_focused(&r.ui), want.c_str());
      CHECK(on(want.c_str()));
    }
  }
}
// The keys go to what stands there, stop at the edge, and keep the column on the way up and down.
static void by_place() {
  if (touch) return;
  const std::string b = "kick:" + RIVAL, c = "kick:" + std::string(32, 'c');
  open_menu();
  leads({{"quick", "", "create", "", "back"}, {"create", "quick", "join", "", "back"}, {"join", "create", "", "", "back"}, {"back", "", "", "quick", ""}});
  CHECK(plates_focus(&r.ui, "join"));
  r.ui.keeps_column = 0;
  frame(OTPV_BTN_DOWN), frame(OTPV_BTN_UP);
  CHECK(on("join"));
  CHECK(press("join") && r.view == ROOM_VIEW_CODE);
  leads({{"key:1", "", "key:2", "", "key:4"}, {"key:3", "key:2", "", "", "key:6"}, {"key:5", "key:4", "key:6", "key:2", "key:8"}, {"key:9", "key:8", "", "key:6", "key:ok"},
         {"key:0", "key:delete", "key:ok", "key:8", "back"}, {"back", "", "", "key:delete", ""}});
  enter(of(3));
  leads({{b, "", c, "", "start"}, {c, b, "", "", "start"}, {"open", "", "start", b, "stamps"}, {"start", "open", "", c, "stamps"}, {"stamps", "", "leave", "open", ""}, {"leave", "stamps", "", "start", ""}});
  CHECK(press("stamps") && r.stamps_open && on("stamp:0"));
  leads({{"stamp:0", "", "stamp:1", "", "stamp:8"}, {"stamp:7", "stamp:6", "", "", "stamp:15"}, {"stamp:15", "stamp:14", "", "stamp:7", "closeStamps"}, {"closeStamps", "", "", "stamp:11", ""}});
  frame(OTPV_BTN_CROSS);
}

static void stamps() {
  enter(of(2, RIVAL.c_str()));
  CHECK(press("stamps") && r.stamps_open && on("stamp:0") && !has("leave"));
  std::string which;
  CHECK(press("stamp:9") && !r.stamps_open);
  const std::vector<Bytes> got = [] { frame(); usleep(50000); return told(); }();
  CHECK(got.size() == 1 && kind_of(got[0]) == MULTI_SAY_STAMP && part_of(got[0], 1) == "9");
  push(stamp(RIVAL, 7));
  RoomMember who[MULTI_MEMBERS];
  CHECK(until([&] { return room_members(&r, r.now, who) == 2 && who[1].stamp == 7; }) && who[0].stamp == -1);
  frame(0, 2.9f);
  room_members(&r, r.now, who);
  CHECK(who[1].stamp == 7);
  frame(0, 0.2f);
  room_members(&r, r.now, who);
  CHECK(who[1].stamp == -1);
  // × closes them and does not ask to leave; so does the plate
  press("stamps");
  frame(OTPV_BTN_CROSS);
  CHECK(!r.stamps_open && toast().empty() && in_room());
  press("stamps");
  const char* close = nullptr;
  for (int i = 0; i < r.ui.count; ++i)
    if (room_stamp_pressed(r.ui.plates[i].key) == STAMP_CLOSE) close = r.ui.plates[i].key;
  CHECK(close && press(std::string(close).c_str()) && !r.stamps_open && says_nothing());
  // open while the room is over
  press("stamps");
  push(closed("ROOM_CLOSED"));
  CHECK(until([] { return r.view == ROOM_VIEW_MENU; }) && !r.stamps_open && r.message == words("ROOM_CLOSED"));
}

static void ends() {
  for (const char* code : {"KICKED", "ROOM_CLOSED", "LEFT_BEHIND", "REPLACED", "TOO_MANY_MESSAGES", "SERVER_ERROR"}) {
    enter(of(3, RIVAL.c_str()));
    push(closed(code));
    CHECK(until([] { return r.view == ROOM_VIEW_MENU; }) && r.message == words(code) && !words(code).empty() && toast().empty());
    CHECK(keys() == "quick create join back" && on("quick") && !wished);
    greet({welcome(), of(1).bytes()});
    CHECK(press("create") && until(in_room) && !r.message[0]);  // and in again
  }
  // the question of whether to leave does not outlive the room
  enter(of(2));
  press("leave");
  push(closed("KICKED"));
  CHECK(until([] { return r.view == ROOM_VIEW_MENU; }));
  greet({welcome(), of(2).bytes()});
  press("create");
  CHECK(until(in_room));
  told();
  CHECK(press("leave") && says_nothing() && in_room());

  // over on another screen of the room's: said in a toast, and on the menu afterwards
  enter(of(2));
  r.up = 0;
  push(closed("KICKED"));
  for (const double by = grpc_now() + 5; grpc_now() < by && toast().empty(); usleep(500)) room_follow(&r, 0.0005f);
  CHECK(toast() == words("KICKED"));
}

static void lost() {
  enter(of(2));
  greet({welcome(), of(2).bytes()});
  cut("CONNECTION_LOST");
  CHECK(until([] { return r.now->status == MULTI_RECONNECTING; }));
  frame();
  CHECK(toast() == tr("连接中断，正在重连…") && r.view == ROOM_VIEW_ROOM && keys() == "kick:" + RIVAL + " open start stamps leave");
  for (int i = 0; i < 100 && r.now->status == MULTI_RECONNECTING; ++i) frame(0, 0.1f);  // it stays as long as that lasts
  CHECK(until([] { return toast() == words("RECONNECTED"); }, 15) && in_room() && !strcmp(r.now->room.code, "48213"));
  // no room to come back to
  greet({closed("ROOM_NOT_FOUND")});
  cut("CONNECTION_LOST");
  CHECK(until([] { return r.view == ROOM_VIEW_MENU; }, 20) && r.message[0] && keys() == "quick create join back");
  printf("     a room that is gone: %s\n", r.message);
  // left while it is tried
  enter(of(2));
  greet({});
  cut("CONNECTION_LOST");
  CHECK(until([] { return r.now->status == MULTI_RECONNECTING; }));
  press("leave");
  press("leave");
  CHECK(until([] { return r.view == ROOM_VIEW_MENU; }) && !r.message[0]);
}

static void leaving_early() {
  // the game goes elsewhere while a room is joined, and while a server says nothing to a leave
  open_menu();
  desk.hold = true;
  press("quick");
  frame();
  room_screen_close(&r);
  const double from = grpc_now();
  while (multi_look()->status != MULTI_OUT && grpc_now() - from < 5) usleep(500);
  CHECK(multi_look()->status == MULTI_OUT && grpc_now() - from < 1 && !multi_look()->had_room);
  enter(of(2));
  desk.mute = true;
  press("leave"), press("leave");
  for (int i = 0; i < 50; ++i) frame(OTPV_BTN_CIRCLE), frame(OTPV_BTN_CROSS), usleep(500);  // while it is waited for
  CHECK(until([] { return r.view == ROOM_VIEW_MENU; }) && !r.message[0]);
  multi_stop();
  CHECK(desk.open == 0);
}

static void mashing() {  // every plate there is, as fast as frames come
  static const uint32_t BUTTONS[] = {OTPV_BTN_CIRCLE, OTPV_BTN_RIGHT, OTPV_BTN_CIRCLE, OTPV_BTN_DOWN, OTPV_BTN_CROSS, OTPV_BTN_LEFT, OTPV_BTN_UP};
  unsigned seed = 7;
  int rooms = 0, menus = 0;
  open_menu();
  greet({welcome(), of(3).bytes()});
  for (int i = 0; i < 6000; ++i) {
    seed = seed * 1103515245u + 12345u;
    if (touch) tap((float)(seed >> 8 & 2047) * 0.94f, (float)(seed >> 19 & 1023) * 1.05f), frame();
    else frame(BUTTONS[(seed >> 16) % 7]);
    if (r.asked_for[0]) room_screen_signed_in(&r, 1);
    if (r.has_left) room_screen_open(&r, 1);
    if (i % 400 == 399) push(of(1 + i / 400 % 5).bytes());
    rooms += r.view == ROOM_VIEW_ROOM, menus += r.view == ROOM_VIEW_MENU;
    if (i % 4 == 0) usleep(300);
    if (r.ui.focus < 0 && !r.busy) { CHECK(!"without a focus"); break; }
    if (desk.open > 1) { CHECK(!"two streams"); break; }
  }
  CHECK(rooms > 0 && menus > 0);
  printf("     %d frames in a room, %d in the menu, %d streams\n", rooms, menus, (int)desk.opened);
  multi_stop();
}

// ---------------------------------------------------------------- the rest of a round

static void phases() {
  enter(of(2));
  FakeRoom round = of(2);
  round.round = 1;
  round.left_ms = 30000;
  round.phase = MULTI_SONG_SELECT;
  CHECK(shows(round) && heard == ROOM_SOUND_STARTED && keys() == "stamps leave" && room_call(r.now) == ROOM_CALL_CHOOSE);
  const int64_t left = multi_left_ms(r.now, grpc_now());
  CHECK(left > 28000 && left <= 30000);
  for (int phase : {MULTI_SONG_DRAW, MULTI_COURSE}) {
    round.phase = phase;
    CHECK(shows(round) && room_call(r.now) == ROOM_CALL_CHOOSE && keys() == "stamps leave");
  }
  CHECK(says_nothing());
  // loading: the play is room_play.c's (room_round_test); nothing is said here
  round.phase = MULTI_LOADING;
  round.more = song("fanmade", CHART, "");
  round.members[0].more = field(12, 1);
  CHECK(shows(round) && room_call(r.now) == ROOM_CALL_LOAD);
  CHECK(says_nothing() && toast().empty());
  round.members[0].more = "";
  CHECK(shows(round) && room_call(r.now) == ROOM_CALL_NOTHING);
  round.phase = MULTI_PLAYING;
  CHECK(shows(round) && room_call(r.now) == ROOM_CALL_NOTHING && keys() == "stamps leave");
  round.phase = MULTI_RESULT;
  round.more = result(1);
  CHECK(shows(round) && r.view == ROOM_VIEW_RESULT && keys() == "ok stamps" && on("ok"));
  CHECK(press("ok") && !room_result_waits(&r, r.now) && r.view == ROOM_VIEW_ROOM && keys() == "stamps leave");
  round.phase = 9;  // of a later server
  CHECK(shows(round) && keys() == "stamps leave" && !*room_phase_text(9));
  // back in the lobby this screen says so, about once a second, until the room has it
  round = of(2);
  round.members[0].more = field(14, 1);
  told();
  CHECK(shows(round) && said_to_room(MULTI_SAY_RETURNED) && says_nothing());
  frame(0, 0.6f), frame(0, 0.6f);
  CHECK(said_to_room(MULTI_SAY_RETURNED) && shows(of(2)));
  frame(0, 1.1f), frame(0, 1.1f);
  CHECK(says_nothing());
}

static void portraits_come() {
  FakeRoom room = of(3);
  room.members[1].more = field(3, "https://p.test/b");
  room.members[2].more = field(3, "https://p.test/c");
  portraits = {{"https://p.test/b", ""}};
  portraits_asked.clear();
  enter(room);
  RoomMember who[MULTI_MEMBERS];
  for (int i = 0; i < 60; ++i) frame();
  room_members(&r, r.now, who);
  CHECK(!who[1].picture[0] && !who[2].picture[0] && portraits_asked["https://p.test/c"] == 1);
  const int asked = portraits_asked["https://p.test/b"];
  CHECK(asked >= 3 && asked <= 6);  // in a second, not with every frame
  portraits["https://p.test/b"] = s_dir + "/portrait.png";
  for (int i = 0; i < 30; ++i) frame();
  room_members(&r, r.now, who);
  CHECK(who[1].picture == s_dir + "/portrait.png");
  // eight others come and go: there is always a place for those who are here
  for (int n = 0; n < 12; ++n) {
    const std::string url = "https://p.test/" + std::to_string(n);
    portraits[url] = s_dir + "/portrait.png";
    room.members[2].more = field(3, url);
    CHECK(shows(room));
    for (int i = 0; i < 2; ++i) frame();
    room_members(&r, r.now, who);
    CHECK(who[2].picture[0] && who[1].picture[0]);
  }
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
static void shot(const char* name) {
  for (int i = 0; i < 2; ++i) {  // texts settle where they are (text.c)
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    room_screen_draw(&r);
  }
  const std::string path = s_dir + "/" + name + "_" + lang_code() + ".png";
  CHECK(gfx_soft_save_png(path.c_str()));
}
static void portrait() {
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  gfx_rect(0, 0, 960, 544, OTPV_RGB(40, 120, 200));
  gfx_rect(300, 100, 360, 344, OTPV_RGB(250, 220, 60));
  CHECK(gfx_soft_save_png((s_dir + "/portrait.png").c_str()));
}

static void where() {  // MultiRoomScene.Build.cs
  const auto is = [](const char* key, float w, float h, float x, float y) {
    const int i = plates_find(&r.ui, key);
    if (i < 0) return false;
    const Plate& p = r.ui.plates[i];
    return p.w == w && p.h == h && p.x == x && p.y == y;
  };
  open_menu();
  CHECK(is("quick", 520, 340, 380, 500) && is("create", 520, 340, 960, 500) && is("join", 520, 340, 1540, 500) && is("back", 300, 92, 210, 950));
  press("join");
  CHECK(is("back", 300, 92, 210, 950));
  enter(of(5));
  CHECK(is("open", 420, 150, 480, 716) && is("start", 460, 150, 960, 716) && is("stamps", 300, 92, 210, 950) && is("leave", 300, 92, 1710, 950));
  for (int i = 1; i < 5; ++i) CHECK(has(("kick:" + std::string(32, (char)('a' + i))).c_str()));
}

static void looks() {
  static const char LONG[] = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
  const std::string wide = "一位名字特别特别特别特别特别特别特别特别特别长的玩家";
  for (int l = 0; l < LANGUAGES; ++l) {
    lang_set((Lang)l);
    printf("     one that is not fitted, to see that it is found out:\n");
    outside = 0;
    clean();
    plate_label("WWWWWWWWWWWWWWWWWWWW", 32, 960, 540, 0, 1, 0);
    inside("WWWW", 860, 500, 1060, 580);
    CHECK(outside == 1);
    outside = 0;
    open_menu();
    shot("menu");
    desk.hold = true;
    press("quick");
    frame();
    shot("connecting");
    desk.hold = false;
    until(in_room);
    shot("lobby_alone");
    for (const char* code : {"SIGN_IN_REQUIRED", "SERVER_UNREACHABLE", "NOT_AVAILABLE", "UPDATE_REQUIRED"}) {
      open_menu();
      desk.find_says = code;
      press("quick");
      until(settled);
      if (r.asked_for[0]) room_screen_signed_in(&r, 0);
      CHECK(r.message == words(code));
      shot((std::string("menu_") + code).c_str());
    }
    open_menu();
    greet({closed("ROOM_FULL")});
    press("join");
    type("10001");
    press("key:ok");
    until(settled);
    shot("code_full");

    // five, with the longest names
    FakeRoom five = of(5);
    for (FakeMember& m : five.members) m.name = m.slot % 2 ? LONG : wide;
    five.members[1].more = field(3, "https://p.test/b");
    portraits = {{"https://p.test/b", s_dir + "/portrait.png"}};
    enter(five);
    frame();
    for (int i = 0; i < 20; ++i) frame();
    shot("lobby_five");
    press(("kick:" + RIVAL).c_str());
    shot("kick");
    // each card by itself, on nothing: it keeps to its place
    RoomMember who[MULTI_MEMBERS];
    const int n = room_members(&r, r.now, who);
    Plates unfocused = r.ui;  // whose light goes past the edge
    unfocused.focus = -1;
    CHECK(n == 5 && !strncmp(who[1].name, "WWWW", 4));
    for (int i = 0; i < n; ++i) {
      const float w = room_card_width(5), x = room_card_x(5, i);
      clean();
      room_card_draw(&unfocused, &who[i], ROOM_LOBBY, x, ROOM_CARD_Y, w);
      inside("a card", x - w / 2 - 1, ROOM_CARD_Y - 133, x + w / 2 + 1, ROOM_CARD_Y + 133);
      if (i) CHECK(x - w / 2 >= room_card_x(5, i - 1) + w / 2);
    }
    // the lobby's plates with their two lines, under every condition
    const Plate start = r.ui.plates[plates_find(&r.ui, "start")], open = r.ui.plates[plates_find(&r.ui, "open")];
    for (int away = 0; away < 5; ++away) {
      FakeRoom some = five;
      for (int i = 1; i <= away; ++i) some.members[(size_t)i].more = field(14, 1);
      CHECK(shows(some));
      Plates none = r.ui;
      none.focus = -1;
      std::swap(none, r.ui);
      clean();
      draw_lobby(&r);
      std::swap(none, r.ui);
      const float(*now)[3] = (const float(*)[3])gfx_soft_pixels();
      int out = 0;
      for (int i = 0; i < 960 * 544; ++i) {
        const float x = (float)(i % 960) + 0.5f, y = (float)(i / 960) + 0.5f;
        const auto within = [&](const Plate& p) { return x > DSX(p.x - p.w / 2) - 1 && x < DSX(p.x + p.w / 2) + 1 && y > DSY(p.y - p.h / 2) - 1 && y < DSY(p.y + p.h / 2) + 1; };
        out += memcmp(now[i], before[i], sizeof now[i]) && !within(start) && !within(open);
      }
      if (out) ++outside, printf("     the lobby's plates (%s, %d away): %d outside\n", lang_code(), away, out);
      if (away == 2) shot("lobby_away");
      if (away == 4) shot("lobby_need");
    }
    // what is said of a code fits its line, on one row
    for (const char* code : {"SIGN_IN_REQUIRED", "AUTH_REQUIRED", "LEFT_BEHIND", "NOT_AVAILABLE", "SOURCE_UNKNOWN", "A_CODE_OF_A_LATER_SERVER_XXXXX"}) {
      clean();
      room_line_draw(LINE_MESSAGE, words(code).c_str());
      inside(code, 960 - 751, 800 - 49, 960 + 751, 800 + 49);
      clean();
      plate_label(words(code).c_str(), 34, 960, 968, 1100, 0, 0);
      inside(code, 960 - 556, 900, 960 + 556, 1040);
    }
    // the head of the room: the number, what it is, the phase, the clock
    clean();
    char number[64];
    snprintf(number, sizeof number, tr("房间 %s"), "88888");
    plate_label(number, 54, 160, 194, 0, 0, -1);
    inside("the number", 150, 140, 556, 256);
    clean();
    plate_label(room_phase_text(MULTI_LOBBY), 44, 1010, 194, 560, 0, 0);
    const float(*head)[3] = (const float(*)[3])gfx_soft_pixels();
    int phase_from = 960;
    for (int i = 0; i < 960 * 544; ++i)
      if (memcmp(head[i], before[i], sizeof head[i]) && i % 960 < phase_from) phase_from = i % 960;
    for (const char* kind : {tr("公开"), tr("私人")}) {
      clean();
      plate_label(kind, 28, 560, 200, 190, 0, -1);
      inside(kind, 550, 150, (float)phase_from * 2, 250);
    }
    for (int phase = MULTI_LOBBY; phase <= MULTI_RESULT; ++phase) {
      clean();
      plate_label(room_phase_text(phase), 44, 1010, 194, 560, 0, 0);
      inside(room_phase_text(phase), 1010 - 286, 140, 1010 + 286, 256);
    }

    enter(of(3, RIVAL.c_str()));
    push(stamp(RIVAL, 3));
    until([] { return r.stamps[0].left > 0; });
    shot("lobby_guest");
    push(for_all(of(3, RIVAL.c_str())));
    until([] { return r.now->room.is_public; });
    shot("lobby_public");
    press("stamps");
    shot("stamps");
    frame(OTPV_BTN_CROSS);
    press("leave");
    shot("leave");
    cut("CONNECTION_LOST");
    until([] { return r.now->status == MULTI_RECONNECTING; });
    frame();
    shot("reconnecting");
    enter(of(3, RIVAL.c_str()));
    push(closed("KICKED"));
    until([] { return r.view == ROOM_VIEW_MENU; });
    shot("kicked");
    enter(of(3));
    FakeRoom round = of(3);
    round.round = 1, round.left_ms = 42000, round.phase = MULTI_SONG_SELECT;
    CHECK(shows(round));
    shot("phase_select");
    round.phase = MULTI_PLAYING;
    CHECK(shows(round));
    shot("phase_playing");
    CHECK(outside == 0);
  }
  lang_set(LANG_ZH);
}

static void pictures() {
  size_t bytes = 0;
  int n = 0;
  for (; room_screen_picture(n); ++n) {
    const GfxTexture* t = skin_get(room_screen_picture(n));
    CHECK(t);
    if (!t) continue;
    const int w = gfx_texture_width(t), h = gfx_texture_height(t);
    printf("     %-34s %4d x %-4d %7d bytes\n", room_screen_picture(n), w, h, w * h * 4);
    bytes += (size_t)w * (size_t)h * 4;
  }
  printf("     %d pictures, %zu bytes\n", n, bytes);
  CHECK(room_screen_ready() && skin_cached("") - skin_cached("hints/") == n);
  room_screen_close(&r);
  CHECK(skin_cached("") == skin_cached("hints/"));  // the buttons are every screen's
}

// ---------------------------------------------------------------- the game around it

static OtpvGame s_game;
static std::vector<int> acts;
static int on_action(void*, OtpvActionType act, const char*, double, OtpvSongEntry*, int, int, int, int) {
  acts.push_back(act);
  return 0;
}
static bool did(int act) {
  bool found = false;
  for (int a : acts) found |= a == act;
  acts.clear();
  return found;
}
static void turn(uint32_t pressed = 0) {
  game_update(&s_game, 1.f / 60, 0, 0, pressed);
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  game_render(&s_game);
}
static bool turn_until(const std::function<bool()>& done, int frames = 3000) {
  for (int i = 0; i < frames; ++i, usleep(300)) {
    turn();
    if (done()) return true;
  }
  return false;
}
static void around() {
  const OtpvCallbacks cb = {on_action, nullptr};
  multi_stop();
  multi_use(&FAKE);
  greet({welcome(), of(1).bytes()});
  s_account = 1;
  game_init(&s_game, s_dir.c_str(), nullptr, nullptr, cb);
  s_game.screen = OTPV_SCREEN_ENTRY, s_game.cover = 0;
  turn();
  game_open_room(&s_game);
  CHECK(turn_until([] { return s_game.screen == OTPV_SCREEN_ROOM && !s_game.cover; }));
  CHECK(s_game.room.view == ROOM_VIEW_MENU && skin_cached("multi/room_bg.png") == 1 && !skin_cached("entry/"));
  acts.clear();
  turn(OTPV_BTN_RIGHT);
  CHECK(did(OTPV_ACT_SFX_MOVE) && !strcmp(plates_focused(&s_game.room.ui), "create"));
  turn(OTPV_BTN_CIRCLE);
  CHECK(did(OTPV_ACT_SFX_OK) && turn_until([] { return s_game.room.now->status == MULTI_IN_ROOM; }));
  acts.clear();
  push(of(2).bytes());
  CHECK(turn_until([] { return s_game.room.now->room.member_count == 2; }) && did(OTPV_ACT_SFX_ROOM_JOINED));
  FakeRoom round = of(2);
  round.phase = MULTI_SONG_SELECT;
  push(round.bytes());
  CHECK(turn_until([] { return s_game.room.now->room.phase == MULTI_SONG_SELECT; }) && did(OTPV_ACT_SFX_ENTRY_SELECT));
  // the round is chosen for on song select, and the room's screen has it back afterwards (room_select_test)
  CHECK(turn_until([] { return s_game.screen == OTPV_SCREEN_SELECT && !s_game.cover; }));
  push(of(2).bytes());
  CHECK(turn_until([] { return s_game.screen == OTPV_SCREEN_ROOM && !s_game.cover; }));
  // a finger, then × until it is Entry again
  for (int i = 0; i < 2; ++i) game_pointer(&s_game, OTPV_POINTER_DOWN, 1710, 950), game_pointer(&s_game, OTPV_POINTER_UP, 1710, 950), turn();
  CHECK(turn_until([] { return s_game.room.view == ROOM_VIEW_MENU; }));
  // without an account: the panel, and × closes that alone
  s_account = 0;
  turn(OTPV_BTN_CIRCLE);
  CHECK(s_game.login.open && s_game.login.stage == LOGIN_CHOOSE);  // that press was the room's alone
  turn(), turn(OTPV_BTN_CROSS);
  CHECK(!s_game.login.open && s_game.screen == OTPV_SCREEN_ROOM && !s_game.cover && s_game.room.message == words("SIGN_IN_REQUIRED"));
  turn(OTPV_BTN_CROSS);
  CHECK(turn_until([] { return s_game.screen == OTPV_SCREEN_ENTRY && !s_game.cover; }));
  CHECK(skin_cached("multi/") == skin_cached("multi/entry_board") && !skin_cached("game/lane/lane_difficulty.png"));
  game_fini(&s_game);
}

// ---------------------------------------------------------------- no text comes late

static std::string late;
// As on the console, with the thread that makes the characters, and frames that have no time to make one themselves.
static void drawn(int frames = 1) {
  static unsigned other = 0x4E00;
  for (int i = 0; i < frames; ++i, ++other) {
    const char spent[] = {(char)(0xE0 | other >> 12), (char)(0x80 | (other >> 6 & 63)), (char)(0x80 | (other & 63)), 0};
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    text_draw(0, 900, 8, 0xFFFFFFFFu, 0, spent);
    text_missing();
    room_screen_draw(&r);
    if (text_missed()[0]) late += std::string(text_missed()) + "\n";
    text_missing();
    frame();
    usleep(2000);
  }
}
static void covered() {
  text_only_asked(1);
  for (int part = 0; part < ROOM_AHEAD_PARTS; ++part) room_screen_draw_ahead(&r, part);
  text_only_asked(0);
  drawn(100);
  late.clear();
}
static bool in_time(const char* what) {
  drawn(30);
  if (!late.empty()) printf("     %s (%s): %s", what, lang_code(), late.c_str());
  const bool all = late.empty();
  late.clear();
  return all;
}
static void nothing_late() {
  for (Lang lang : {LANG_ZH, LANG_EN, LANG_JA}) {
    lang_set(lang);
    open_menu();
    covered();
    CHECK(press("join") && in_time("the keypad"));
    type("48213");
    CHECK(in_time("the number"));
    r.entering = 0;
    FakeRoom room = of(5);
    room.members[1].name = "\u9ebb\u96c0\u9b3c", room.members[2].name = "Quixotic J\u00fcrgen", room.members[3].name = "\u9f8d";
    greet({welcome(), room.bytes()});
    frame();
    CHECK(press("create"));
    frame();
    for (const double by = grpc_now() + 5; !in_room() && grpc_now() < by;) drawn();
    CHECK(in_room() && in_time("the lobby"));
    CHECK(press("stamps") && in_time("the stamps") && press("closeStamps"));
    push(stamp(RIVAL, 12));
    CHECK(in_time("a stamp"));
    push(notice("NOT_HOST"));
    CHECK(in_time("a notice"));
    CHECK(press("leave") && in_time("the question"));
    room.round = 1;
    room.left_ms = 30000;
    for (int phase : {MULTI_SONG_SELECT, MULTI_SONG_DRAW, MULTI_COURSE, MULTI_LOADING, MULTI_PLAYING}) {
      room.phase = phase;
      if (phase == MULTI_LOADING) room.more = song("fanmade", CHART, "");
      CHECK(shows(room) && in_time(room_phase_text(phase)));
    }
    // back from the play, under the cover
    room_screen_open(&r, 0);
    covered();
    room.phase = MULTI_RESULT;
    room.more += result(1);
    CHECK(shows(room));
    CHECK(in_time("the ranking") && r.view == ROOM_VIEW_RESULT);
    CHECK(press("ok") && in_time("after it"));
    room.phase = MULTI_LOBBY;
    CHECK(shows(room) && in_time("the lobby again"));
    CHECK(press("leave") && press("leave") && until([] { return r.view == ROOM_VIEW_MENU; }) && in_time("the menu again"));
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
  portrait();
  for (int by = 0; by < 2; ++by) {
    touch = by;
    printf("%s\n", touch ? "with fingers" : "with keys");
    menu();
    refused();
    signing_in();
    lobby();
    focus();
    by_place();
    stamps();
    ends();
    leaving_early();
    mashing();
  }
  touch = false;
  lost();
  phases();
  portraits_come();
  where();
  looks();
  pictures();
  around();
  text_start_thread();
  text_hurry(1);
  nothing_late();
  text_free();
  multi_stop();
  printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
