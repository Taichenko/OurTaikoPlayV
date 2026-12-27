// マルチ演奏's session: first by itself (multi_session.cpp) with a clock, a site and a server of this file's, by what
// upstream's MultiSession.cs does and MultiRoomFlowTests.cs expects; then its thread (multi.cpp) as the game uses it.
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "../src/grpc_line.h"
#include "../src/multi.h"
#include "../src/multi_session.h"
#include "multi_rooms.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

// ---------------------------------------------------------------- by itself

struct Link {
  std::string session;
  std::vector<Bytes> got;
  std::deque<Bytes> inbox;
  std::string ends;  // the stream's end, with this code, once the inbox is empty
  bool shut = false;
};

struct World {
  double now = 100;
  std::string found = "http://room.test", find_code, session_code;
  int protocol = 2, finds = 0;
  bool stays = true, opens = true;
  std::vector<int> asked;  // the sessions, by `renew`
  std::vector<std::unique_ptr<Link>> links;
  std::function<void(Link&)> on_open = [](Link&) {};
  std::vector<std::string> events;
  std::string log;
  Bytes taken;
  MultiSession::Server server;
  MultiServices services;
  std::unique_ptr<MultiSession> session;

  World() {
    services = {
        [](void* u, char* url, size_t size, int* protocol) {
          World& w = *(World*)u;
          ++w.finds;
          snprintf(url, size, "%s", w.found.c_str());
          *protocol = w.protocol;
          return w.find_code.c_str();
        },
        [](void* u, int renew, char* session, size_t size) {
          World& w = *(World*)u;
          w.asked.push_back(renew);
          snprintf(session, size, "%s", renew ? "new" : "old");
          return w.session_code.c_str();
        },
        [](void* u) { return (int)((World*)u)->stays; },
        [](void* u, const char* url, const char* session) -> void* {
          World& w = *(World*)u;
          CHECK(w.found == url);
          if (!w.opens) return nullptr;
          CHECK(w.links.empty() || w.links.back()->shut);  // one at a time
          w.links.emplace_back(new Link);
          w.links.back()->session = session;
          w.on_open(*w.links.back());
          return w.links.back().get();
        },
        [](void*, void* link, const void* message, size_t size) { ((Link*)link)->got.emplace_back((const char*)message, size); },
        [](void* u, void* link, MultiHeard* out) {
          World& w = *(World*)u;
          Link& l = *(Link*)link;
          CHECK(!l.shut);
          *out = {};
          out->at = w.now;
          if (l.inbox.empty()) {
            if (l.ends.empty()) return 0;
            out->ended = 1;
            snprintf(out->code, sizeof out->code, "%s", l.ends.c_str());
            l.ends.clear();
            return 1;
          }
          w.taken = l.inbox.front();
          l.inbox.pop_front();
          out->data = (const uint8_t*)w.taken.data();
          out->size = w.taken.size();
          return 1;
        },
        [](void*, void* link) { ((Link*)link)->shut = true; },
        [](void* u) { return ((World*)u)->now; },
        [](void* u, const char* line) { ((World*)u)->log += std::string(line) + "\n"; },
        this};
  }
  void join(int target, const char* code = "") {
    MultiSaid said = {};
    said.target = target;
    snprintf(said.text, sizeof said.text, "%s", code);
    session.reset(new MultiSession(services, said, &server, [this](const MultiEvent& e) {
      events.push_back(e.kind == MULTI_NOTICE ? e.code : std::string(e.who).substr(0, 1) + std::to_string(e.stamp));
    }));
  }
  // Into a room, by a server that answers a join as FakeRoomServer does.
  void enter() {
    const FakeRoom room;
    on_open = [room](Link& l) { l.inbox = {welcome(), room.bytes()}; };
    join(MULTI_JOIN_PRIVATE);
    session->step();
  }
  void refuse(const char* code) { on_open = [code](Link& l) { l.inbox = {closed(code)}, l.ends = "CONNECTION_LOST"; }; }
  bool wait(double seconds) { return now += seconds, session->step(); }
  Link& link() { return *links.back(); }
  const MultiState& state() { return session->state(); }
  std::vector<int> kinds() {
    std::vector<int> out;
    for (const Bytes& m : link().got) out.push_back(kind_of(m));
    return out;
  }
};

static void joining() {
  {
    World w;
    w.enter();
    CHECK(w.state().status == MULTI_IN_ROOM && w.state().connected && w.state().has_room && w.state().rooms == 1);
    CHECK(!strcmp(w.state().room.code, "48213") && w.state().me == ME && multi_is_host(&w.state()) && multi_me(&w.state())->slot == 0);
    CHECK(w.kinds() == std::vector<int>{MULTI_SAY_JOIN} && part_of(w.link().got[0], 2).empty() && part_of(w.link().got[0], 4) == "2");
    CHECK(w.link().session == "old" && w.asked == std::vector<int>{0} && w.finds == 1 && w.events.empty());
    // the next join asks the site no more, with the version it said
    w.session->stop();
    w.server.protocol = 1;
    w.join(MULTI_JOIN_CODE, "12045");
    w.session->step();
    CHECK(w.finds == 1 && part_of(w.link().got[0], 3) == "12045" && part_of(w.link().got[0], 4) == "1");
  }
  for (const char* code : {"ROOM_FULL", "ROOM_NOT_FOUND", "ROOM_BUSY", "UPDATE_REQUIRED", "BAD_ROOM_CODE", "SERVER_FULL"}) {
    World w;
    w.refuse(code);
    w.join(MULTI_JOIN_CODE, "12045");
    CHECK(!w.session->step());
    CHECK(w.state().status == MULTI_OUT && !strcmp(w.state().code, code) && !w.state().had_room && !w.state().connected && w.link().shut && w.links.size() == 1);
    CHECK(w.log == std::string("multi: no room: ") + code + "\n");
  }
  for (const char* code : {"NOT_AVAILABLE", "UPDATE_REQUIRED", "SERVER_UNREACHABLE", "SIGN_IN_REQUIRED"}) {
    World w;
    w.find_code = code;
    w.join(MULTI_JOIN_QUICK);
    CHECK(!w.session->step() && !strcmp(w.state().code, code) && w.links.empty() && w.asked.empty());
    CHECK(!w.session->step());
  }
  for (const char* code : {"AUTH_REQUIRED", "SIGN_IN_REQUIRED"}) {
    World w;
    w.session_code = code;
    w.join(MULTI_JOIN_QUICK);
    CHECK(!w.session->step() && !strcmp(w.state().code, code) && w.links.empty() && w.asked.size() == 1);
  }
  {  // no answer
    World w;
    w.join(MULTI_JOIN_QUICK);
    CHECK(w.session->step() && w.state().status == MULTI_JOINING && w.state().connected);
    CHECK(w.wait(19.9));
    CHECK(!w.wait(0.2) && !strcmp(w.state().code, "TIMEOUT") && w.link().shut);
  }
  {  // a welcome alone is no room
    World w;
    w.on_open = [](Link& l) { l.inbox = {welcome()}; };
    w.join(MULTI_JOIN_QUICK);
    w.session->step();
    CHECK(w.state().status == MULTI_JOINING && w.state().me == ME);
    w.link().ends = "TOO_MANY_MESSAGES";
    CHECK(!w.session->step() && !strcmp(w.state().code, "TOO_MANY_MESSAGES") && !w.state().had_room);
  }
  {  // nothing to open a stream with
    World w;
    w.opens = false;
    w.join(MULTI_JOIN_QUICK);
    w.session->step();
    CHECK(!w.session->step() && !strcmp(w.state().code, "CONNECTION_LOST"));
  }
  {  // bytes that are no message
    World w;
    w.on_open = [](Link& l) { l.inbox = {Bytes("\x12\x05x", 3)}; };
    w.join(MULTI_JOIN_QUICK);
    CHECK(!w.session->step() && !strcmp(w.state().code, "CONNECTION_LOST") && w.link().shut);
  }
}

// ARefusedSessionIsTradedForOnce
static void sessions() {
  World w;
  w.on_open = [](Link& l) {
    if (l.session == "old") l.ends = "AUTH_REQUIRED";
    else l.inbox = {welcome(), FakeRoom().bytes()};
  };
  w.join(MULTI_JOIN_PRIVATE);
  w.session->step();
  w.session->step();
  CHECK(w.state().status == MULTI_IN_ROOM && w.asked == (std::vector<int>{0, 1}) && w.links.size() == 2 && w.links[0]->shut && w.link().session == "new");
  CHECK(part_of(w.link().got[0], 2).empty());
  // refused again: no third try
  World again;
  again.on_open = [](Link& l) { l.ends = "AUTH_REQUIRED"; };
  again.join(MULTI_JOIN_QUICK);
  while (again.session->step()) {}
  CHECK(again.asked == (std::vector<int>{0, 1}) && again.links.size() == 2 && !strcmp(again.state().code, "AUTH_REQUIRED") && !again.state().had_room);
  // nor on the way back: another for each time that the room was lost
  World back;
  back.enter();
  back.on_open = [](Link& l) { l.ends = "AUTH_REQUIRED"; };
  back.link().ends = "CONNECTION_LOST";
  while (back.wait(1)) {}
  CHECK(back.asked == (std::vector<int>{0, 0, 1, 0, 0, 0, 0, 0}) && !strcmp(back.state().code, "CONNECTION_LOST"));
  // One that ran out while the player was in the room, twice.
  World old;
  old.enter();
  for (int i = 0; i < 2; ++i) {
    old.on_open = [](Link& l) {
      if (l.session == "old") l.ends = "AUTH_REQUIRED";
      else l.inbox = {welcome(), FakeRoom().bytes()};
    };
    old.link().ends = "CONNECTION_LOST";
    CHECK(old.session->step() && old.state().status == MULTI_RECONNECTING);
    old.wait(0.51);
    CHECK(old.session->step() && old.state().status == MULTI_IN_ROOM);
  }
  CHECK(old.asked == (std::vector<int>{0, 0, 1, 0, 1}) && old.events == (std::vector<std::string>{"RECONNECTED", "RECONNECTED"}));
  // The site is not to be had just then: the next attempt asks it again.
  World late;
  late.enter();
  late.on_open = [&late](Link& l) { l.ends = "AUTH_REQUIRED", late.session_code = "AUTH_REQUIRED"; };
  late.link().ends = "CONNECTION_LOST";
  late.session->step();
  late.wait(0.51);
  CHECK(late.session->step() && late.asked == (std::vector<int>{0, 0, 1}) && late.state().status == MULTI_RECONNECTING);
  late.session_code = "";
  late.on_open = [](Link& l) {
    if (l.session == "old") l.ends = "AUTH_REQUIRED";
    else l.inbox = {welcome(), FakeRoom().bytes()};
  };
  late.wait(2);
  CHECK(late.session->step() && late.asked == (std::vector<int>{0, 0, 1, 0, 1}) && late.state().status == MULTI_IN_ROOM);
}

// ADroppedStreamJoinsTheRoomAgain, and the times of RejoinAsync
static void coming_back() {
  World w;
  w.enter();
  w.link().ends = "CONNECTION_LOST";
  CHECK(w.session->step() && w.state().status == MULTI_RECONNECTING && w.state().has_room && !w.state().connected && w.link().shut);
  MultiSaid said = {};
  said.kind = MULTI_SAY_RETURNED;
  w.session->say(said);  // lost
  CHECK(w.wait(0.4) && w.links.size() == 1);
  CHECK(w.wait(0.11) && w.links.size() == 2);
  CHECK(w.state().status == MULTI_IN_ROOM && w.events == std::vector<std::string>{"RECONNECTED"} && w.finds == 1);
  CHECK(w.kinds() == std::vector<int>{MULTI_SAY_JOIN} && part_of(w.link().got[0], 3) == "48213");
  // half a second and then two apart; each of the first two gets nowhere in its own way
  w.on_open = [](Link& l) { l.ends = "CONNECTION_LOST"; };
  w.link().ends = "CONNECTION_LOST";
  w.session->step();
  w.wait(0.51);
  CHECK(w.links.size() == 3 && w.state().status == MULTI_RECONNECTING);
  w.on_open = [](Link&) {};
  w.wait(1.9);
  CHECK(w.links.size() == 3);
  w.wait(0.11);
  CHECK(w.links.size() == 4 && w.state().status == MULTI_RECONNECTING && w.state().connected);
  w.on_open = [](Link& l) { l.inbox = {welcome(), FakeRoom().bytes()}; };
  w.wait(20);  // no answer: the third
  CHECK(w.link().shut && w.state().has_room);
  w.wait(2);
  CHECK(w.links.size() == 5 && w.state().status == MULTI_IN_ROOM && w.events.size() == 2);
  // and none of them does, for as long as the server keeps the place
  w.on_open = [](Link& l) { l.ends = "AUTH_UNAVAILABLE"; };
  w.link().ends = "BANNED";
  CHECK(w.session->step());
  double waited = 0;
  while (w.wait(0.1)) waited += 0.1;
  CHECK(w.links.size() == 11 && waited > 10.3 && waited < 11.2);
  CHECK(w.state().status == MULTI_OUT && w.state().had_room && !w.state().has_room && !strcmp(w.state().code, "CONNECTION_LOST"));
  CHECK(w.log.find("multi: attempt 6: AUTH_UNAVAILABLE\nmulti: out of the room: CONNECTION_LOST\n") != std::string::npos);
  CHECK(w.log.find("48213") == std::string::npos && w.log.find("Don") == std::string::npos);

  for (const char* code : {"ROOM_NOT_FOUND", "ROOM_BUSY", "ROOM_CLOSED", "ROOM_FULL"}) {  // no use in another
    World gone;
    gone.enter();
    gone.refuse(code);
    gone.link().ends = "CONNECTION_LOST";
    gone.session->step();
    CHECK(!gone.wait(0.51) && gone.links.size() == 2 && !strcmp(gone.state().code, "CONNECTION_LOST") && gone.state().had_room);
  }
  {  // any other refusal: the attempt failed
    World other;
    other.enter();
    other.refuse("SERVER_ERROR");
    other.link().ends = "CONNECTION_LOST";
    while (other.wait(1)) {}
    CHECK(other.links.size() == 7);
  }
  {  // each attempt takes its time: three of them, however late that is
    World slow;
    slow.enter();
    slow.on_open = [](Link&) {};
    slow.link().ends = "CONNECTION_LOST";
    while (slow.wait(20)) {}
    CHECK(slow.links.size() == 4 && !strcmp(slow.state().code, "CONNECTION_LOST"));
  }
  {  // a message that is none breaks the stream, not the room
    World broken;
    broken.enter();
    broken.link().inbox = {Bytes("\xff\xff", 2), closed("KICKED")};
    CHECK(broken.session->step() && broken.state().status == MULTI_RECONNECTING && !strcmp(broken.state().room.code, "48213"));
    broken.wait(0.51);
    CHECK(broken.state().status == MULTI_IN_ROOM);
  }
}

static void leaving() {
  {
    World w;
    w.enter();
    w.session->leave();
    w.session->leave();
    CHECK(w.session->step() && w.state().status == MULTI_LEAVING && w.kinds() == (std::vector<int>{MULTI_SAY_JOIN, MULTI_SAY_LEAVE}));
    w.link().inbox = {closed("LEFT")};
    CHECK(!w.wait(0.1) && w.state().status == MULTI_OUT && w.state().had_room && !w.state().code[0] && w.link().shut);
  }
  {  // the server says nothing
    World w;
    w.enter();
    w.session->leave();
    CHECK(w.wait(1.9) && !w.wait(0.2) && !w.state().code[0] && w.link().shut);
  }
  {  // the stream ends meanwhile: nobody comes back
    World w;
    w.enter();
    w.session->leave();
    w.link().ends = "CONNECTION_LOST";
    CHECK(!w.session->step() && !w.state().code[0] && w.links.size() == 1);
  }
  {  // the host was quicker
    World w;
    w.enter();
    w.session->leave();
    w.link().inbox = {closed("KICKED")};
    CHECK(!w.session->step() && !strcmp(w.state().code, "KICKED"));
  }
  {  // between two attempts, and in the middle of one
    World w;
    w.enter();
    w.link().ends = "CONNECTION_LOST";
    w.session->step();
    w.session->leave();
    CHECK(!w.session->step() && !w.state().code[0] && w.state().had_room && w.links.size() == 1);
    World two;
    two.enter();
    two.on_open = [](Link&) {};
    two.link().ends = "CONNECTION_LOST";
    two.session->step();
    two.wait(0.51);
    two.session->leave();
    CHECK(two.session->step() && two.state().status == MULTI_LEAVING && two.kinds() == (std::vector<int>{MULTI_SAY_JOIN, MULTI_SAY_LEAVE}));
    two.link().inbox = {closed("ROOM_NOT_FOUND")};
    CHECK(!two.session->step() && !two.state().code[0] && two.events.empty());
  }
  {  // given up before there is a room: at once, and the server hears of it
    World w;
    w.join(MULTI_JOIN_QUICK);
    w.session->step();
    w.stays = false;
    CHECK(!w.session->step() && w.state().status == MULTI_OUT && !w.state().had_room && !w.state().code[0]);
    CHECK(w.link().shut && w.kinds() == (std::vector<int>{MULTI_SAY_JOIN, MULTI_SAY_LEAVE}));
  }
  {  // given up while the site is asked
    World w;
    w.services.find = [](void* u, char*, size_t, int*) { return ((World*)u)->stays = false, "SERVER_UNREACHABLE"; };
    w.join(MULTI_JOIN_QUICK);
    CHECK(!w.session->step() && !w.state().code[0] && w.links.empty() && w.asked.empty());
  }
  {  // another account plays by now
    World w;
    w.enter();
    w.stays = false;
    CHECK(w.session->step() && w.state().status == MULTI_LEAVING);
  }
  {
    World w;
    w.enter();
    w.session->stop();
    CHECK(!w.session->step() && w.link().shut && w.kinds().back() == MULTI_SAY_LEAVE);
  }
  {  // the end of the thing itself
    World w;
    w.enter();
    Link& l = w.link();
    w.session.reset();
    CHECK(l.shut);
  }
}

static void the_room() {
  World w;
  w.enter();
  Link& l = w.link();
  // What comes is taken in its order; twice the same changes nothing, and what is older by its clock is still the last
  // thing the server said.
  FakeRoom five;
  five.clock_ms += 5000;
  five.round = 3;
  five.phase = MULTI_PLAYING;
  five.left_ms = 10000;
  for (int i = 1; i < 5; ++i) five.members.push_back({std::string(32, (char)('0' + i)), "P" + std::to_string(i), i, field(9, "Oni") + field(12, 1)});
  FakeRoom older = five;
  older.clock_ms -= 3000;
  older.phase = MULTI_LOADING;
  l.inbox = {start_play(3), stamp(ME, 4), five.bytes(), five.bytes(), start_play(3), field(4, status_of("1", 5) + status_of("2", 6)), stamp("nobody", 15), older.bytes()};
  w.session->step();
  const MultiState& s = w.state();
  CHECK(s.rooms == 4 && s.started_round == 3 && s.room.phase == MULTI_LOADING && s.room.round == 3 && s.room.member_count == 5);
  CHECK(s.room.members[4].slot == 4 && s.room.members[4].course == 3 && s.room.members[4].playing && s.room.members[0].course == -1);
  CHECK(s.status_count == 2 && s.statuses[1].play.score == 6 && s.status_times == 1);
  CHECK(w.events == (std::vector<std::string>{"a4", "n15"}));
  CHECK(!multi_find(&s, "nobody") && !multi_find(&s, "") && multi_find(&s, ME.c_str()) == multi_me(&s));
  // what is left, by the clock of here
  CHECK(multi_left_ms(&s, w.now) == 10000 && multi_left_ms(&s, w.now + 4) == 6000 && multi_left_ms(&s, w.now + 11) == 0);
  l.inbox = {FakeRoom().bytes()};
  w.session->step();
  CHECK(multi_left_ms(&s, w.now) == -1 && s.room.member_count == 1);

  // kinds of a later server, a pong
  l.inbox = {field(9, "x"), field(6, field(1, 1)), Bytes()};
  CHECK(w.session->step() && s.rooms == 5);

  // The song: read once, and again when it is another.
  const char* code;
  FakeRoom drawn;
  drawn.phase = MULTI_COURSE;
  drawn.round = 4;
  drawn.more = song("fanmade", CHART, chart_json(CHART));
  l.inbox = {drawn.bytes()};
  w.session->step();
  const OtpvSongEntry* e = multi_song(&s, nullptr, 0, &code);
  CHECK(e == &s.song && !*code && s.has_song && s.described && e->online_id == CHART && e->server == 1 && !strcmp(e->title, "房间歌") && !strcmp(e->subtitle, "Together"));
  CHECK(e && e->num_courses == 2 && e->courses[1].course_id == 3 && e->courses[1].level == 8 && e->courses[1].has_branch && e->offset_sec == -1.5 && !e->search);
  CHECK(s.room.song.course_count == 2 && s.room.song.courses[1].course == 3 && s.room.song.courses[1].level == 8 && s.room.picked_by == RIVAL);
  OtpvSongEntry list[3] = {};
  list[0].server = 2, snprintf(list[0].online_id, 33, "%s", CHART.c_str());
  list[1].server = 0, list[2].server = 1, snprintf(list[2].online_id, 33, "%s", CHART.c_str());
  const struct { Bytes song; const OtpvSongEntry* is; const char* code; } CASES[] = {
      {song("fanmade", CHART, ""), &list[2], ""},                                 // not described: from the lists
      {song("official", CHART, ""), &list[0], ""},
      {song("fanmade", RIVAL, ""), nullptr, "CHART_NOT_FOUND"},
      {song("fanmade", CHART, "{\"id\":\""), nullptr, "CHART_NOT_FOUND"},         // described, and not to be read
      {song("fanmade", CHART, "[]"), nullptr, "CHART_NOT_FOUND"},
      {song("fanmade", CHART, chart_json(RIVAL)), nullptr, "CHART_NOT_FOUND"},    // another one's
      {song("other", CHART, chart_json(CHART)), nullptr, "SOURCE_UNKNOWN"},
      {Bytes(), nullptr, "CHART_NOT_FOUND"},
  };
  for (const auto& c : CASES) {
    drawn.more = c.song;
    l.inbox = {drawn.bytes()};
    w.session->step();
    CHECK(multi_song(&s, list, 3, &code) == c.is && !strcmp(code, c.code));
  }

  // The result stays when the lobby comes without one, and after the room.
  FakeRoom lobby;
  lobby.round = 4;
  lobby.more = result(4);
  l.inbox = {lobby.bytes(), FakeRoom().bytes()};
  w.session->step();
  CHECK(s.has_result && s.result.round == 4 && s.result.team_score == 1500 && s.result.player_count == 1 && s.result.players[0].award == MULTI_MVP);
  lobby.more = result(0);
  l.inbox = {lobby.bytes(), notice("NOT_HOST"), closed("KICKED"), FakeRoom().bytes()};
  const unsigned rooms = s.rooms;
  CHECK(!w.session->step());
  CHECK(s.result.round == 4 && s.rooms == rooms + 1 && w.events.back() == "NOT_HOST");
  CHECK(s.status == MULTI_OUT && s.had_room && !s.has_room && !strcmp(s.code, "KICKED") && !s.status_count && !multi_me(&s) && multi_left_ms(&s, w.now) == -1);
  CHECK(!multi_song(&s, list, 3, &code) && w.link().shut);
}

static void pings() {
  World w;
  w.enter();
  w.wait(14.9);
  CHECK(w.kinds().size() == 1);
  w.wait(0.2);
  CHECK(w.kinds().size() == 2 && w.kinds()[1] == MULTI_SAY_PING && part_of(w.link().got[1], 1).size() == 13);
  w.wait(15);
  CHECK(w.kinds().size() == 3);
}

static void flood() {  // whoever wants out is heard though the server never stops talking
  World w;
  w.enter();
  for (int i = 0; i < 1000; ++i) w.link().inbox.push_back(stamp(ME, 1));
  w.session->step();
  CHECK(w.events.size() == 64);
  w.session->leave();
  w.wait(2.1);
  CHECK(w.state().status == MULTI_OUT);
}

// ---------------------------------------------------------------- the thread

struct Desk {  // shared with the room's thread
  std::mutex mutex;
  std::deque<Bytes> inbox;
  std::vector<Bytes> got;
  std::string ends;
  std::atomic<int> open{0}, opened{0}, finding{0};
  std::atomic<bool> hold{false};
  Bytes taken;
  FakeRoom room;
  bool answers = true;
} desk;

static const MultiServices FAKE = {
    [](void*, char* url, size_t size, int* protocol) {
      ++desk.finding;
      while (desk.hold && !multi_giving_up()) usleep(500);
      snprintf(url, size, "http://room.test");
      return *protocol = 2, "";
    },
    [](void*, int, char* session, size_t size) { return snprintf(session, size, "s"), ""; },
    [](void*) { return (int)!multi_giving_up(); },
    [](void*, const char*, const char*) -> void* {
      std::lock_guard<std::mutex> lock(desk.mutex);
      desk.inbox.clear(), desk.ends.clear();
      if (desk.answers) desk.inbox = {welcome(), desk.room.bytes()};
      ++desk.open, ++desk.opened;
      return &desk;
    },
    [](void*, void*, const void* message, size_t size) {
      std::lock_guard<std::mutex> lock(desk.mutex);
      desk.got.emplace_back((const char*)message, size);
      if (kind_of(desk.got.back()) == MULTI_SAY_LEAVE) desk.inbox.push_back(closed("LEFT"));
    },
    [](void*, void*, MultiHeard* out) {
      std::lock_guard<std::mutex> lock(desk.mutex);
      *out = {};
      out->at = grpc_now();
      if (!desk.inbox.empty()) {
        desk.taken = desk.inbox.front();
        desk.inbox.pop_front();
        out->data = (const uint8_t*)desk.taken.data();
        out->size = desk.taken.size();
        return 1;
      }
      if (desk.ends.empty()) return 0;
      out->ended = 1;
      snprintf(out->code, sizeof out->code, "%s", desk.ends.c_str());
      desk.ends.clear();
      return 1;
    },
    [](void*, void*) { --desk.open; },
    [](void*) { return grpc_now(); },
    [](void*, const char*) {},
    nullptr};

static void push(const Bytes& m) {
  std::lock_guard<std::mutex> lock(desk.mutex);
  desk.inbox.push_back(m);
}
static bool until(const std::function<bool(const MultiState&)>& done, double sec = 5) {
  for (const double by = grpc_now() + sec; grpc_now() < by; usleep(1000))
    if (done(*multi_look())) return true;
  return false;
}
static std::vector<int> said() {
  std::lock_guard<std::mutex> lock(desk.mutex);
  std::vector<int> out;
  for (const Bytes& m : desk.got) out.push_back(kind_of(m));
  desk.got.clear();
  return out;
}
static int in_room(const MultiState& s) { return s.status == MULTI_IN_ROOM; }
static int out_of_it(const MultiState& s) { return s.status == MULTI_OUT; }

static void the_thread() {
  MultiEvent e;
  CHECK(multi_look()->status == MULTI_OUT && !multi_look()->code[0] && !multi_take(&e) && !multi_returned());
  multi_leave(), multi_forget(), multi_stop();  // there is nothing
  multi_use(&FAKE);
  CHECK(multi_create_private() && multi_look()->status != MULTI_OUT);
  CHECK(!multi_quick_match() && !multi_join("12345"));
  CHECK(until(in_room) && desk.open == 1);
  said();

  const MultiState* s = multi_look();
  const std::string before = s->room.code;
  MultiPlay play = {1000, 10, 12, 10, 1, 0, 3, 5000, 1234};
  OtpvSongEntry song = {};
  CHECK(!multi_pick_song(&song, 3));  // the player's own: no source has it
  song.server = 2, snprintf(song.online_id, 33, "%s", CHART.c_str());
  CHECK(multi_lock_members() && multi_open_room() && multi_kick(RIVAL.c_str()) && multi_pick_song(&song, 3) && multi_pick_song(nullptr, 2) && multi_unpick_song());
  CHECK(multi_pick_course(4) && multi_set_ready(1) && multi_loaded(0, "LOAD_FAILED") && multi_send_status(&play) && multi_finish(&play, 1) && multi_send_stamp(9) && multi_returned());
  usleep(50000);
  CHECK(before == s->room.code);  // held through all of that
  {
    std::lock_guard<std::mutex> lock(desk.mutex);
    const std::vector<Bytes>& g = desk.got;
    CHECK(g.size() == 13 && part_of(g[3], 1) == "official" && part_of(g[3], 2) == CHART && part_of(g[3], 3) == "Oni" && part_of(g[4], 1) == "-" && part_of(g[4], 3) == "Hard");
    CHECK(part_of(g[2], 1) == RIVAL && part_of(g[6], 1) == "Edit" && part_of(g[8], 1) == "-" && part_of(g[8], 2) == "LOAD_FAILED" && part_of(g[9], 9) == "1234" && part_of(g[10], 2) == "1");
  }
  CHECK(said() == (std::vector<int>{3, 4, 13, 5, 5, 15, 6, 7, 8, 9, 10, 11, 14}));

  // An event comes after the room it belongs to.
  FakeRoom two;
  two.members.push_back({RIVAL, "Katsu", 1, ""});
  push(two.bytes());
  push(stamp(RIVAL, 7));
  CHECK(until([&](const MultiState& now) { return multi_take(&e) && multi_find(&now, e.who) != nullptr; }) && e.kind == MULTI_STAMP && e.stamp == 7);

  // Nobody looks for a while: the newest is there, and the news that fit.
  for (int i = 1; i <= 300; ++i) {
    two.round = i;
    push(two.bytes());
    push(stamp(RIVAL, i));
  }
  usleep(300000);
  CHECK(multi_look()->room.round == 300);
  int count = 0;
  while (multi_take(&e)) CHECK(e.stamp == ++count);
  CHECK(count == 32);

  {
    std::lock_guard<std::mutex> lock(desk.mutex);
    desk.ends = "CONNECTION_LOST";
  }
  CHECK(until([](const MultiState& n) { return n.status == MULTI_RECONNECTING; }) && !multi_returned());
  CHECK(until(in_room) && multi_take(&e) && !strcmp(e.code, "RECONNECTED") && desk.opened == 2);

  multi_leave();
  CHECK(until(out_of_it) && multi_look()->had_room && !multi_look()->code[0] && desk.open == 0);
  CHECK(!multi_returned() && multi_quick_match() && until(in_room) && desk.finding == 1);
  push(closed("KICKED"));
  CHECK(until(out_of_it) && !strcmp(multi_look()->code, "KICKED"));
  multi_forget();
  CHECK(!multi_look()->code[0]);

  // Given up, or the game ends, while the site does not answer.
  desk.hold = true;
  CHECK(multi_quick_match());
  while (desk.finding < 2) usleep(500);
  multi_leave();
  CHECK(until(out_of_it) && !multi_look()->had_room && desk.open == 0);
  CHECK(multi_quick_match());
  while (desk.finding < 3) usleep(500);
  const double from = grpc_now();
  multi_stop();
  CHECK(grpc_now() - from < 1 && multi_look()->status == MULTI_OUT);
  desk.hold = false;

  // A result just before the player goes is not lost.
  said();
  for (int i = 0; i < 40; ++i) {
    CHECK(multi_create_private() && until(in_room) && multi_finish(&play, 1));
    if (i & 1) multi_leave();
    else multi_stop();
    CHECK(until(out_of_it) && said() == (std::vector<int>{MULTI_SAY_JOIN, MULTI_SAY_FINISH, MULTI_SAY_LEAVE}));
  }

  // Ended at any moment.
  const int opened = desk.opened;
  said();
  for (int i = 0; i < 60; ++i) {
    desk.answers = i % 3 != 0;
    CHECK(multi_create_private());
    usleep((useconds_t)(i * 700));
    multi_look();
    if (i % 2) multi_leave();
    if (i % 4 < 3) multi_stop();
    else CHECK(until(out_of_it));
    CHECK(desk.open == 0);
  }
  CHECK(desk.opened > opened);
  multi_stop();
  multi_use(nullptr);
}

// The two threads as fast as they go, for ThreadSanitizer and for a room half written.
static void race() {
  multi_use(&FAKE);
  desk.answers = true;
  CHECK(multi_create_private() && until(in_room));
  FakeRoom r;
  int whole = 0, last = 0, backwards = 0;
  for (int i = 1; i <= 2000; ++i) {
    r.round = i;
    r.more = field(12, field(1, i) + field(2, i));
    push(r.bytes());
    const MultiState* s = multi_look();
    if (s->room.round && s->result.round == s->room.round && s->result.team_score == s->room.round) ++whole;
    else if (s->room.round) backwards += 1000;
    backwards += s->room.round < last;
    last = s->room.round;
    multi_set_ready(i & 1);
    if (i % 50 == 0) usleep(1000);
  }
  CHECK(until([](const MultiState& s) { return s.room.round == 2000; }) && whole > 0 && backwards == 0);
  multi_stop();
}

int main() {
  joining();
  sessions();
  coming_back();
  leaving();
  the_room();
  pings();
  flood();
  the_thread();
  race();
  printf("%d checks, %d failures; a state is %zu bytes\n", checks, failures, sizeof(MultiState));
  return failures != 0;
}
