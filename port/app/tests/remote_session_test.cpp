// The session of remote two-player play by itself (remote_session.cpp, remote_link.cpp) with a clock, a site and a server
// of this file's. The first part is upstream's RemoteSessionTests.cs, test by test and under its names; then what the
// server may do besides, and whole games of two of them against each other over lines that break (remote_hall.h).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>

#include "../src/remote_session.h"
#include "remote_hall.h"
#include "remote_rooms.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static const char MATCH[] = "0123456789abcdef0123456789abcdef", NEXT[] = "fedcba9876543210fedcba9876543210";
static const double AHEAD = 7000000;  // the server's clock before the game's
typedef std::vector<OnlineInput> Drum;
static Drum inputs(std::initializer_list<double> times) {
  Drum out;
  for (double ms : times) out.push_back({ms, (int)out.size() % 4});
  return out;
}

struct Link {
  std::string session;
  std::vector<Bytes> got;
  std::deque<std::pair<Bytes, double>> inbox;
  std::string ends;  // the stream's end, with this code, once the inbox is empty
  bool shut = false;
};

struct World {
  double now = 100;
  std::string find_code, renew_code, session_code;
  bool stays = true, opens = true, mute = false;
  std::vector<int> asked;  // the sessions, by `renew`
  std::vector<std::unique_ptr<Link>> links;
  std::vector<std::string> events;
  std::string log;
  Bytes taken;
  RoomServices services;
  std::unique_ptr<RemoteSession> session;
  DuoRoom room;
  uint32_t acknowledged = 0;
  std::function<void(Link&, const Fields&)> joined;  // what the server does with a join
  int target = 0;

  World() {
    services = {
        [](void* u, char* url, size_t size, int* protocol) {
          World& w = *(World*)u;
          snprintf(url, size, "http://duo.test");
          *protocol = 1;
          return w.find_code.c_str();
        },
        [](void* u, int renew, char* session, size_t size) {
          World& w = *(World*)u;
          w.asked.push_back(renew);
          snprintf(session, size, "%s", renew ? "new" : "old");
          return renew ? w.renew_code.c_str() : w.session_code.c_str();
        },
        [](void* u) { return (int)((World*)u)->stays; },
        [](void* u, const char*, const char* session) -> void* {
          World& w = *(World*)u;
          if (!w.opens) return nullptr;
          CHECK(w.links.empty() || w.links.back()->shut);  // one at a time, or two would write the same clock
          w.links.emplace_back(new Link);
          w.links.back()->session = session;
          return w.links.back().get();
        },
        [](void* u, void* link, const void* message, size_t size) {
          World& w = *(World*)u;
          Link& l = *(Link*)link;
          const Bytes m((const char*)message, size);
          CHECK(!l.shut && size);
          l.got.push_back(m);
          if (kind_of(m) == REMOTE_SAY_JOIN) w.joined(l, Fields(m).part(1));
          if (kind_of(m) == REMOTE_SAY_LEAVE) w.push(duo_closed("LEFT"), l), l.ends = "CONNECTION_LOST";
        },
        [](void* u, void* link, RoomHeard* out) {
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
          w.taken = l.inbox.front().first;
          out->at = l.inbox.front().second;
          l.inbox.pop_front();
          out->data = (const uint8_t*)w.taken.data();
          out->size = w.taken.size();
          return 1;
        },
        [](void*, void* link) { ((Link*)link)->shut = true; },
        [](void* u) { return ((World*)u)->now; },
        [](void* u, const char* line) { ((World*)u)->log += std::string(line) + "\n"; },
        this};
    joined = [this](Link& l, const Fields&) { welcome(l); };
  }

  void welcome(Link& l) {
    push(duo_welcome(room.members[0].seat, "token", acknowledged), l);
    push(room.bytes(), l);
  }
  void refuse(const char* code) { joined = [=](Link& l, const Fields&) { push(duo_closed(code), l), l.ends = "CONNECTION_LOST"; }; }
  void breaks() { joined = [](Link& l, const Fields&) { l.ends = "CONNECTION_LOST"; }; }
  void open(int target, const char* text = "") {
    RemoteSaid said = {};
    said.target = this->target = target;
    snprintf(said.text, sizeof said.text, "%s", text);
    session.reset();
    session.reset(new RemoteSession(services, said, [this](const RemoteEvent& e) {
      events.push_back(e.kind == REMOTE_ENTERED ? "entered" : e.kind == REMOTE_PARTNER_GONE ? "left" : e.kind == REMOTE_LOAD ? "load" :
                       std::string(e.code) + "/" + (e.seat < 0 ? "" : std::to_string(e.seat)));
      CHECK(e.kind != REMOTE_LOAD || (state().has_match && state().play.round == state().room.round && !state().play.over));
    }));
  }
  Link& link() { return *links.back(); }
  bool live() { return !links.empty() && !link().shut; }
  const RemoteState& state() { return session->state(); }
  const RemoteRound& play() { return state().play; }
  // From the server, as the line's thread gets it.
  void push(const Bytes& m, Link& l) {
    if (!session->watch().arrived((const uint8_t*)m.data(), m.size(), now)) l.inbox.emplace_back(m, now);
  }
  void push(const Bytes& m) { push(m, link()); }
  bool step() { return session->step(); }
  // The line's thread and the session, for so long.
  bool pass(double seconds) {
    bool on = true;
    for (const double until = now + seconds; on && now < until - 1e-9;) {
      now = fmin(until, now + 0.01);
      if (live()) {
        uint8_t ping[RemoteWatch::PING_MOST];
        bool silent;
        const size_t size = session->watch().work(now, ping, &silent);
        if (size) {
          session->watch().leaving(ping, size, now);
          if (!mute) push(duo_pong((uint32_t)Fields(Bytes((char*)ping, size)).part(13).whole(1), now * 1000 + AHEAD));
        }
        if (silent) link().ends = "CONNECTION_LOST";
      }
      on = step();
    }
    return on;
  }
  void until(const std::function<bool()>& done, double most = 5) {
    for (const double by = now + most; !done() && now < by;) pass(0.05);
    CHECK(done());
  }
  void end_with(const char* code) {
    for (int i = 0; i < 1000 && step(); ++i) now += 0.05;
    CHECK(state().status == REMOTE_OUT && !strcmp(state().code, code));
    if (strcmp(state().code, code)) printf("  %s, not %s\n", state().code, code);
  }

  // What the player has said on this connection, by its kind.
  std::vector<Fields> sent(int kind) { return sent(kind, link()); }
  std::vector<Fields> sent(int kind, const Link& l) {
    std::vector<Fields> out;
    for (const Bytes& m : l.got)
      if (kind_of(m) == kind) out.push_back(Fields(m).part((uint32_t)kind));
    return out;
  }
  Fields only(int kind) {
    const std::vector<Fields> all = sent(kind);
    CHECK(all.size() == 1);
    return all.empty() ? Fields() : all.back();
  }

  DuoMember& me() { return room.members[0]; }
  DuoMember& partner() { return room.members[1]; }
  void show() { push(room.bytes()), step(); }
  void show(int phase) { room.phase = phase, show(); }
  void comes(int seat = 2) {
    DuoMember m;
    m.seat = seat, m.id = "ka", m.name = "Ka";
    room.members.push_back(m);
  }
  void meet() {  // in a room with a partner, whose song the player chooses
    open(REMOTE_JOIN_PRIVATE);
    step();
    CHECK(state().status == REMOTE_CONNECTED);
    comes();
    show(REMOTE_SELECT);
  }
  void load(int round = 2) {  // both ready with a song
    room.round = round, room.source = "fanmade", room.chart = "chart", room.match = "", room.stage_seed = 70 + round;
    for (DuoMember& m : room.members) m.prepared = m.loaded = m.finished = m.left_play = m.again = 0, m.flipped.clear(), m.has_setup = 1;
    me().setup = DuoSetup().bytes();
    if (room.members.size() > 1) {
      DuoSetup theirs;
      theirs.course = "Hard", theirs.side = "p2";
      partner().setup = theirs.bytes();
    }
    show(REMOTE_LOADING);
  }
  void start_named(double in_seconds = 2, const char* match = MATCH) {
    prepared("audio", {1, 4});
    me().prepared = 1;
    loaded("one", "two", 1.5);
    until([&] { return !sent(REMOTE_SAY_LOADED).empty(); });
    room.match = match;
    push(duo_start(room.round, match, (now + in_seconds) * 1000 + AHEAD));
    show(REMOTE_STARTING);
  }
  void start(double in_seconds = 2, const char* match = MATCH) { start_named(in_seconds, match), answer(true); }
  void to_play(double in_seconds = 2) { start(in_seconds), show(REMOTE_PLAYING); }
  void lose(const std::function<void()>& meanwhile = [] {}) {  // the connection, and it is made again after `meanwhile`
    const size_t before = links.size();
    link().ends = "CONNECTION_LOST";
    step();
    CHECK(state().status == REMOTE_RECONNECTING);
    meanwhile();
    step();
    CHECK(links.size() == before + 1 && state().status == REMOTE_CONNECTED);
  }

  // ---- the game's calls, as remote.cpp makes them ----
  RemoteSaid said(int kind, int round) {
    RemoteSaid s = {};
    s.kind = kind, s.round = round;
    return s;
  }
  void pick(const char* source, const char* chart) {
    RemoteSaid s = said(REMOTE_SAY_PICK_SONG, state().room.round);
    snprintf(s.text, sizeof s.text, "%s", source), snprintf(s.match, sizeof s.match, "%s", chart);
    session->say(s);
  }
  void unpick() { session->say(said(REMOTE_SAY_UNPICK_SONG, state().room.round)); }
  void set_setup(bool ready) {
    RemoteSaid s = said(REMOTE_SAY_SET_SETUP, state().room.round);
    s.setup = {3, 1, 3, "hash", 8, 15, 0, 0, 1};
    s.ok = ready;
    session->say(s);
  }
  void again(bool ready) {
    RemoteSaid s = said(REMOTE_SAY_AGAIN, state().room.round);
    s.ok = ready;
    session->say(s);
  }
  void prepared(const char* audio, const std::vector<int>& flipped) {
    RemoteSaid s = said(REMOTE_SAY_PREPARED, play().round);
    s.ok = 1;
    snprintf(s.hash[0], sizeof s.hash[0], "%s", audio);
    int* own = flipped.empty() ? nullptr : (int*)malloc(sizeof(int) * flipped.size());
    if (own) memcpy(own, flipped.data(), sizeof(int) * flipped.size());
    s.flipped = own;
    s.count = (int)flipped.size();
    session->say(s);
  }
  void load_failed(const char* code) {
    RemoteSaid s = said(REMOTE_SAY_PREPARED, play().round);
    snprintf(s.text, sizeof s.text, "%s", code);
    session->say(s);
  }
  void loaded(const char* one, const char* two, double lead) {
    RemoteSaid s = said(REMOTE_SAY_LOADED, play().round);
    s.ok = 1;
    snprintf(s.hash[0], sizeof s.hash[0], "%s", one), snprintf(s.hash[1], sizeof s.hash[1], "%s", two);
    s.lead_ms = remote_lead_ms(lead);
    session->say(s);
    step();
  }
  void answer(bool ok) {
    RemoteSaid s = said(REMOTE_SAY_START_ANSWER, play().round);
    s.ok = ok;
    session->say(s);
  }
  void report(const Drum& all, double progress) {
    const int have = session->reported(play().round);
    if (have >= 0 && have <= (int)all.size()) session->report(play().round, all.data() + have, (int)all.size() - have, progress, now);
    step();
  }
  void finish(const RemoteStats& stats, double final_ms) {
    RemoteSaid s = said(REMOTE_SAY_FINISH, play().round);
    s.stats = stats, s.ms = final_ms;
    session->say(s);
    step();
  }
  void leave_play() { session->say(said(REMOTE_SAY_ABANDON, play().round)); }
};

// ---------------------------------------------------------------- joining

static void WhyARoomCannotBeJoinedIsSaid() {
  const auto refused = [](const char* code, const std::function<void(World&)>& arrange) {
    World w;
    arrange(w);
    w.open(REMOTE_JOIN_CODE, "12345");
    w.end_with(code);
    CHECK(!w.state().has_room && w.events.empty());
    return w.links.size();
  };
  for (const char* code : {"NOT_AVAILABLE", "UPDATE_REQUIRED", "SERVER_UNREACHABLE"}) refused(code, [=](World& w) { w.find_code = code; });
  refused("SIGN_IN_REQUIRED", [](World& w) { w.session_code = "SIGN_IN_REQUIRED"; });
  for (const char* code : {"ROOM_NOT_FOUND", "ROOM_FULL", "SAME_ACCOUNT", "RULES_MISMATCH", "UPDATE_REQUIRED", "SERVER_FULL"}) refused(code, [=](World& w) { w.refuse(code); });
  CHECK(refused("CONNECTION_LOST", [](World& w) { w.breaks(); }) == 2);  // tried once more, then it is the player's
  World w;
  w.breaks();
  w.open(REMOTE_JOIN_CODE, "12345");
  w.end_with("CONNECTION_LOST");
  const Fields join = w.only(REMOTE_SAY_JOIN);
  CHECK(join.text(3) == "12345" && join.whole(5) == REMOTE_PROTOCOL && join.whole(6) == REMOTE_RULES);
}

static void AJoinWithoutAnAnswerIsMadeAgainOnce() {
  for (int target : {REMOTE_JOIN_CODE, REMOTE_JOIN_QUICK}) {
    World w;
    w.joined = [&](Link& l, const Fields&) { if (w.links.size() > 1) w.welcome(l); else l.ends = "CONNECTION_LOST"; };
    w.open(target, target == REMOTE_JOIN_CODE ? "12345" : "");
    w.step(), w.step();
    CHECK(w.state().status == REMOTE_CONNECTED && w.links.size() == 2 && w.events.empty());
    for (const auto& l : w.links) CHECK(w.sent(REMOTE_SAY_JOIN, *l).size() == 1 && w.sent(REMOTE_SAY_JOIN, *l)[0].has((uint32_t)target));
  }
  World w;  // a server that does not answer, twice
  w.joined = [](Link&, const Fields&) {};
  w.open(REMOTE_JOIN_CODE, "12345");
  w.step();
  CHECK(w.links.size() == 1 && w.pass(19.9) && w.links.size() == 1);
  w.pass(0.2);
  CHECK(w.links.size() == 2 && w.sent(REMOTE_SAY_JOIN).size() == 1 && w.state().status == REMOTE_CONNECTING);
  w.pass(20.1);
  CHECK(w.state().status == REMOTE_OUT && !strcmp(w.state().code, "TIMEOUT") && w.links.size() == 2);
  World two;  // a private room may have been made
  two.breaks();
  two.open(REMOTE_JOIN_PRIVATE);
  two.end_with("CONNECTION_LOST");
  CHECK(two.links.size() == 1);
}

static void ATicketIsTriedUntilItIsTooOld() {
  {
    World w;
    w.joined = [&](Link& l, const Fields&) { if (w.links.size() > 3) w.welcome(l); else l.ends = "CONNECTION_LOST"; };
    w.open(REMOTE_JOIN_SEAT, "ticket");
    w.until([&] { return w.links.size() == 3; });
    CHECK(w.state().status == REMOTE_CONNECTING && !w.session->never_sat());
    w.until([&] { return w.state().status == REMOTE_CONNECTED; });
    for (const auto& l : w.links) CHECK(w.sent(REMOTE_SAY_JOIN, *l)[0].text(7) == "ticket" && !w.sent(REMOTE_SAY_JOIN, *l)[0].has(4));
    CHECK(w.events.empty());
    w.push(duo_closed("TURN_OVER"));
    w.end_with("TURN_OVER");
    CHECK(!w.session->never_sat());
  }
  {
    World w;
    w.joined = [](Link&, const Fields&) {};
    w.open(REMOTE_JOIN_SEAT, "ticket");
    w.step();
    for (size_t tries = 1; tries <= 3; ++tries) {
      w.until([&] { return w.links.size() == tries; });
      w.now += 9;
      w.step();
    }
    w.until([&] { return w.links.size() == 4; });
    w.now += 9;
    w.end_with("CONNECTION_LOST");
    CHECK(w.session->never_sat() && w.links.size() == 4);
  }
  World w;
  w.refuse("ROOM_NOT_FOUND");
  w.open(REMOTE_JOIN_SEAT, "ticket");
  w.end_with("ROOM_NOT_FOUND");
  CHECK(w.session->never_sat() && w.links.size() == 1);
}

// Of upstream's, without RemoteFlow.ViewOf: which screen that is, is the screens'.
static void ARoomIsComeBackToWithoutTheRound() {
  for (int phase : {REMOTE_SETUP, REMOTE_PLAYING, REMOTE_RESULT}) {
    World w;
    w.comes();
    w.room.round = 3, w.room.phase = phase, w.room.completed = 1, w.room.source = "fanmade", w.room.chart = "chart";
    if (phase != REMOTE_SETUP) w.room.match = MATCH, w.me().left_play = 1;
    w.open(REMOTE_JOIN_CODE, "48213");
    w.step();
    CHECK(w.state().status == REMOTE_CONNECTED && !w.state().has_match && !w.play().round);
    CHECK(w.events == std::vector<std::string>{"entered"});
    // What the partner's play still says concerns nobody here.
    w.push(duo_batch(MATCH, 1, 100, {})), w.push(duo_partner_finish(MATCH, 0, 0, "")), w.step();
    CHECK(w.state().status == REMOTE_CONNECTED);
    if (phase == REMOTE_SETUP) continue;
    if (phase == REMOTE_PLAYING) w.show(REMOTE_RESULT);
    w.again(true);
    CHECK(w.only(REMOTE_SAY_AGAIN).whole(1) == 3);
    w.room.chooser = 2;
    w.show(REMOTE_SELECT);
    w.load(4);
    CHECK(w.state().has_match && w.events == (std::vector<std::string>{"entered", "load"}));
  }
}

static void ARefusedSessionIsTradedForANewOneOnce() {
  World w;
  w.joined = [&](Link& l, const Fields&) { if (l.session == "new") w.welcome(l); else l.ends = "AUTH_REQUIRED"; };
  w.open(REMOTE_JOIN_PRIVATE);
  w.step(), w.step();
  CHECK(w.state().status == REMOTE_CONNECTED && w.asked == (std::vector<int>{0, 1}));
  World two;
  two.joined = [](Link& l, const Fields&) { l.ends = "AUTH_REQUIRED"; };
  two.open(REMOTE_JOIN_PRIVATE);
  two.end_with("AUTH_REQUIRED");
  CHECK(two.links.size() == 2);
}

static void LookingForAPartnerCanBeStoppedAtAnyTime() {
  {
    World w;
    w.services.find = [](void* u, char*, size_t, int*) { return ((World*)u)->stays = false, "SERVER_UNREACHABLE"; };
    w.open(REMOTE_JOIN_QUICK);
    CHECK(!w.step() && !strcmp(w.state().code, "LEFT") && w.links.empty() && w.asked.empty());
  }
  {
    World w;
    w.services.session = [](void* u, int, char*, size_t) { return ((World*)u)->stays = false, "AUTH_REQUIRED"; };
    w.open(REMOTE_JOIN_QUICK);
    CHECK(!w.step() && !strcmp(w.state().code, "LEFT") && w.links.empty());
  }
  {  // a partner comes while the leaving is on its way: the leaving stands
    World w;
    w.open(REMOTE_JOIN_QUICK);
    w.step();
    CHECK(w.state().room.phase == REMOTE_WAITING_ROOM && w.state().seat == 0 && !remote_partner(&w.state()));
    w.comes();
    w.room.phase = REMOTE_SELECT;
    w.push(w.room.bytes());
    w.session->leave();
    w.end_with("LEFT");
    CHECK(w.events.empty());
  }
  World w;  // a server that says nothing does not keep the player
  w.joined = [](Link&, const Fields&) {};
  w.services.send = [](void*, void*, const void*, size_t) {};
  w.open(REMOTE_JOIN_PRIVATE);
  w.step();
  w.session->leave();
  CHECK(w.state().leaving && w.pass(1.9) && !w.pass(0.2) && !strcmp(w.state().code, "LEFT"));
}

// ---------------------------------------------------------------- a round

static void ASongIsChosenSetUpAndLoaded() {
  World w;
  w.meet();
  CHECK(w.events == std::vector<std::string>{"entered"} && remote_is_chooser(&w.state()) && !strcmp(remote_partner(&w.state())->name, "Ka"));
  w.pick("fanmade", "gone");
  CHECK(w.state().picking);
  w.push(duo_notice("SONG_UNAVAILABLE", 1)), w.step();
  CHECK(!w.state().picking);
  w.pick("fanmade", "late");
  w.push(duo_notice("DRAINING")), w.step();
  CHECK(!w.state().picking);
  w.pick("fanmade", "chart");
  w.room.round = 2, w.room.chart = "chart";
  w.show(REMOTE_SETUP);
  CHECK(!w.state().picking);
  w.set_setup(true), w.set_setup(false), w.unpick(), w.again(true);
  const std::vector<Fields> picks = w.sent(REMOTE_SAY_PICK_SONG), setups = w.sent(REMOTE_SAY_SET_SETUP);
  CHECK(picks.size() == 3 && picks[0].whole(1) == 1 && picks[0].text(3) == "gone" && picks[1].text(3) == "late" && picks[2].text(3) == "chart" && picks[2].text(2) == "fanmade");
  CHECK(setups.size() == 2 && setups[0].whole(1) == 2 && setups[0].whole(3) == 1 && setups[1].whole(3) == 0 && setups[0].text(2) == DuoSetup().bytes());
  CHECK(w.only(REMOTE_SAY_UNPICK_SONG).whole(1) == 2 && w.sent(REMOTE_SAY_AGAIN).empty());
  w.room.chooser = 2;
  w.show(REMOTE_SELECT);
  w.pick("fanmade", "chart");
  CHECK(!remote_is_chooser(&w.state()) && w.sent(REMOTE_SAY_PICK_SONG).size() == 3);
  w.load(3);
  w.show();
  CHECK(w.events == (std::vector<std::string>{"entered", "SONG_UNAVAILABLE/0", "DRAINING/", "load"}));
  const RemoteRound& p = w.play();
  CHECK(p.seat == 0 && p.seats[0].there && p.seats[1].there && p.seats[0].setup.course == 3 && p.seats[0].setup.side == 1 && p.seats[1].setup.course == 2 && p.seats[1].setup.side == 2);
  CHECK(p.seats[1].setup.speed == 15 && p.seats[1].setup.random == 1 && !strcmp(p.seats[1].name, "Ka") && p.stage_seed == 73);
}

static void BothSeatsLoadAndTheStartIsOnTheOwnClock() {
  World w;
  w.meet();
  w.load();
  CHECK(!w.play().flipped_known && !w.play().has_start && !w.play().match[0]);
  w.prepared("audio", {1, 4});
  CHECK(w.only(REMOTE_SAY_PREPARED).text(4) == "audio" && w.only(REMOTE_SAY_PREPARED).text(5) == "\1\4" && w.only(REMOTE_SAY_PREPARED).whole(2) == 1);
  w.partner().prepared = 1, w.partner().flipped = {2};
  w.show();
  CHECK(w.play().flipped_known && w.play().flipped_count == 1 && w.play().flipped[0] == 2);
  w.loaded("one", "two", 1.2345);
  CHECK(w.sent(REMOTE_SAY_LOADED).empty());  // the clock is not measured yet
  w.pass(2);
  const Fields loaded = w.only(REMOTE_SAY_LOADED);
  CHECK(loaded.whole(1) == 2 && loaded.whole(2) == 1 && loaded.text(4) == "one" && loaded.text(5) == "two" && loaded.whole(6) == 1235);
  // a start of an earlier round, and this one's
  w.push(duo_start(1, "old", 1)), w.step();
  CHECK(!w.play().has_start);
  const double zero = w.now + 4;
  w.push(duo_start(2, MATCH, zero * 1000 + AHEAD));
  w.room.match = MATCH;
  w.show(REMOTE_STARTING);
  CHECK(w.play().has_start && fabs(w.play().zero_at - zero) < 0.05 && !w.play().match[0]);
  const double told = w.play().zero_at;
  w.answer(true), w.answer(false);
  const Fields answer = w.only(REMOTE_SAY_START_ANSWER);
  CHECK(answer.whole(1) == 2 && answer.text(2) == MATCH && answer.whole(3) == 1);
  CHECK(!strcmp(w.play().match, MATCH) && !w.play().abandoned && !w.play().agreed);
  w.push(duo_start(2, NEXT, 5)), w.show(REMOTE_PLAYING);
  CHECK(!strcmp(w.play().match, MATCH) && w.play().zero_at == told && w.play().agreed);
}

static void ARoundGivenUpBeforeThePlayIsAbandoned() {
  World w;
  w.meet();
  w.load();
  w.load_failed("NETWORK_ERROR");
  CHECK(w.only(REMOTE_SAY_PREPARED).whole(2) == 0 && w.only(REMOTE_SAY_PREPARED).text(3) == "NETWORK_ERROR");
  w.room.round = 3;
  w.show(REMOTE_SETUP);
  CHECK(w.play().round == 2 && w.play().abandoned && w.play().over && !w.state().has_match);
  // The start is voided: its match id names nothing.
  w.load(4);
  w.start();
  CHECK(!w.play().abandoned && w.play().stage_seed == 74 && w.play().match[0]);
  w.room.round = 5, w.room.match = "";
  w.show(REMOTE_SETUP);
  CHECK(w.play().round == 4 && w.play().abandoned && w.play().voided && !w.play().match[0]);
  // The player goes before the start.
  w.load(6);
  w.prepared("audio", {});
  w.leave_play();
  CHECK(w.play().abandoned && w.sent(REMOTE_SAY_LOADED).size() == 2 && !w.sent(REMOTE_SAY_LOADED).back().whole(2) && w.sent(REMOTE_SAY_ABANDON).empty());
  w.load(7);
  w.push(duo_closed("PARTNER_LEFT"));
  w.end_with("PARTNER_LEFT");
  CHECK(w.play().abandoned && w.state().has_room && !strcmp(remote_partner(&w.state())->name, "Ka"));
}

static void GoingAfterHavingLoadedIsSaid() {
  World w;
  const auto loaded = [&] {
    const size_t before = w.sent(REMOTE_SAY_LOADED).size();
    w.prepared("audio", {});
    w.me().prepared = w.partner().prepared = 1;
    w.show();
    w.loaded("one", "two", 1);
    w.until([&] { return w.sent(REMOTE_SAY_LOADED).size() > before; });
  };
  w.meet();
  w.load();
  loaded();
  w.leave_play();
  Fields said = w.sent(REMOTE_SAY_LOADED).back();
  CHECK(w.sent(REMOTE_SAY_LOADED).size() == 2 && said.whole(1) == 2 && !said.whole(2) && said.text(3) == "LEFT" && w.play().abandoned);
  // The start was already on its way.
  w.room.match = MATCH;
  w.push(duo_start(2, MATCH, (w.now + 4) * 1000 + AHEAD));
  w.show(REMOTE_STARTING);
  CHECK(!w.only(REMOTE_SAY_START_ANSWER).whole(3) && !w.play().match[0]);
  // Gone while the line was lost: the room still has them as loaded.
  w.load(3);
  loaded();
  w.me().loaded = 1;
  w.show();
  w.lose([&] { w.leave_play(); });
  CHECK(!w.only(REMOTE_SAY_LOADED).whole(2));
  // The song could not be loaded, which was said into the lost line.
  w.load(4);
  w.prepared("audio", {});
  w.me().prepared = 1;
  w.show();
  w.lose([&] { w.load_failed("DECODE_FAILED"); });
  CHECK(!w.only(REMOTE_SAY_LOADED).whole(2) && w.only(REMOTE_SAY_LOADED).text(3) == "DECODE_FAILED");
  // The same, and the partner's loading had begun the start meanwhile.
  w.load(5);
  loaded();
  w.joined = [&](Link& l, const Fields&) {
    w.room.phase = REMOTE_STARTING, w.room.match = MATCH, w.me().loaded = w.partner().loaded = 1;
    w.push(duo_welcome(1, "token", 0), l);
    w.push(duo_start(5, MATCH, (w.now + 4) * 1000 + AHEAD), l);
    w.push(w.room.bytes(), l);
  };
  w.lose([&] { w.leave_play(); });
  CHECK(!w.only(REMOTE_SAY_START_ANSWER).whole(3));
}

static void AStartAgreedToKeepsItsMatchUnlessItIsTakenBack() {
  {
    World w;
    w.meet(), w.load(), w.start();
    w.breaks();
    w.link().ends = "CONNECTION_LOST";
    w.step();
    CHECK(w.state().status == REMOTE_RECONNECTING);
    w.now += 16;
    w.end_with("CONNECTION_LOST");
    CHECK(!strcmp(w.play().match, MATCH) && w.play().abandoned && !w.play().voided);
  }
  {
    World w;
    w.meet(), w.load(), w.start_named(), w.answer(false);
    CHECK(!w.play().match[0]);
  }
  World w;
  w.meet(), w.load(), w.start();
  w.push(duo_closed("PARTNER_LEFT"));
  w.end_with("PARTNER_LEFT");
  CHECK(!w.play().match[0] && w.play().abandoned && w.play().voided && w.play().line == REMOTE_LINE_UP && w.play().partner_state == REMOTE_PARTNER_LEFT);
}

// ---------------------------------------------------------------- the play

static void TheOwnDrumGoesOutAsItIsPlayed() {
  World w;
  w.meet(), w.load(), w.start();
  w.report({}, -900);
  CHECK(w.sent(REMOTE_SAY_INPUTS).empty());
  w.show(REMOTE_PLAYING);
  const Fields first = w.only(REMOTE_SAY_INPUTS);
  CHECK(first.whole(2) == 1 && first.real(5) == -900 && !first.has(3));
  Drum drum = inputs({10, 12, 12});
  w.report(drum, 13);
  Fields strikes = w.sent(REMOTE_SAY_INPUTS).back();
  CHECK(w.sent(REMOTE_SAY_INPUTS).size() == 2 && strikes.whole(2) == 2 && strikes.text(1) == MATCH && strikes.real(5) == 13);
  CHECK(strikes.reals(3) == (std::vector<double>{10, 12, 12}) && strikes.text(4) == Bytes("\0\1\2", 3));
  w.report(drum, 20);
  CHECK(w.sent(REMOTE_SAY_INPUTS).size() == 2);
  w.now += 0.1;
  drum.push_back({8, 3});
  w.report(drum, 9);
  const Fields third = w.sent(REMOTE_SAY_INPUTS).back();
  CHECK(w.sent(REMOTE_SAY_INPUTS).size() == 3 && third.reals(3) == std::vector<double>{8} && third.real(5) == 20);
  for (int i = 0; i < 300; ++i) drum.push_back({100.0 + i, i % 4});
  w.report(drum, 500);
  const std::vector<Fields> split = w.sent(REMOTE_SAY_INPUTS);
  CHECK(split.size() == 5 && split[3].reals(3).size() == 256 && split[3].real(5) == 356 && split[4].reals(3).size() == 44 && split[4].real(5) == 500);
}

static Drum strikes_at(std::initializer_list<double> times) {
  Drum out;
  for (double ms : times) out.push_back({ms, 2});
  return out;
}

static void ThePartnersDrumAndEndAreTakenOnce() {
  World w;
  w.meet(), w.load(), w.to_play();
  w.report({}, -500);
  for (const Bytes& m : {duo_batch(MATCH, 2, 40, strikes_at({30})), duo_batch(MATCH, 1, 20, strikes_at({5, 6})), duo_batch(MATCH, 2, 40, strikes_at({30})), duo_batch("another", 3, 9999, strikes_at({1}))})
    w.push(m);
  w.step();
  const RemoteInputs& in = w.play().partner;
  CHECK(in.count == 3 && in.inputs[0].ms == 5 && in.inputs[1].ms == 6 && in.inputs[2].ms == 30 && in.inputs[2].type == 2 && in.complete_ms == 40 && in.last_batch == 2);
  CHECK(w.play().partner_state == REMOTE_PARTNER_PLAYING);
  w.partner().connected = 0, w.show();
  CHECK(w.play().partner_state == REMOTE_PARTNER_AWAY);
  w.partner().connected = 1, w.show();
  w.push(duo_partner_finish("another", 1, 0, "")), w.step();
  CHECK(!w.play().has_stats);
  w.push(duo_partner_finish(MATCH, 2, 90, field(1, 1234) + field(2, 5) + field_of(10, 7000.5) + field(11, 1) + field(12, 2))), w.step();
  CHECK(remote_inputs_whole(&in) && in.complete_ms == 90 && w.play().partner_state == REMOTE_PARTNER_FINISHED);
  CHECK(w.play().has_stats && w.play().stats.score == 1234 && w.play().stats.gauge == 7000.5 && w.play().stats.cleared && w.play().stats.crown == 2);
}

// What was measured is seen in the next song's delay: upstream's list of it is RemoteDelay's, which remote_timing_test has.
static void WhatALossHeldBackDoesNotMeasureTheLine() {
  World w;
  w.meet(), w.load(), w.to_play();
  uint32_t number = 0;
  double at = w.now;
  const auto come = [&](double progress) { w.push(duo_batch(MATCH, ++number, progress, {})); };
  // Behind by 300 ms, again and again: that is the line.
  for (int i = 0; i < 6; ++i) w.report({}, 1000 + i * 100), come(700 + i * 100), w.step();
  CHECK(w.play().delay_sec > 0.33 && w.play().delay_sec < 0.335);
  // The partner's line goes, and what was played meanwhile comes in at once: 390 ms behind and more, and no measure.
  w.partner().connected = 0, w.show();
  w.report({}, 3000);
  for (int i = 0; i < 20; ++i) come(1300 + i * 10);
  w.partner().connected = 1, w.show();
  for (int i = 0; i < 20; ++i) come(2000 + i);
  w.step();
  CHECK(w.play().delay_sec < 0.335);
  // The own: the server sends what is missing before it shows the room.
  w.joined = [&](Link& l, const Fields&) {
    w.push(duo_welcome(1, "token", 0), l);
    for (int i = 0; i < 20; ++i) w.push(duo_batch(MATCH, ++number, 4000 + i, {}), l);
    w.push(w.room.bytes(), l);
  };
  w.lose([&] { w.report({}, 5000); });
  CHECK(w.play().delay_sec < 0.335 && w.play().partner.last_batch == number && at == w.now);
  for (int i = 0; i < 100; ++i) w.report({}, 6000 + i), come(6000 + i - 380), w.step();  // played after it was back: it counts again
  CHECK(w.play().delay_sec == 0.4);
}

static void TheEndIsSaidUntilTheServerHasIt() {
  World w;
  w.meet(), w.load(), w.to_play();
  w.report(inputs({10}), 11);
  RemoteStats stats = {};
  stats.score = 900, stats.good = 3, stats.bad = 1, stats.max_combo = 2, stats.gauge = 8000, stats.cleared = 1, stats.crown = 1;
  w.finish(stats, 4000);
  w.report(inputs({10, 5000}), 6000);
  const Fields finish = w.only(REMOTE_SAY_FINISH), last = w.sent(REMOTE_SAY_INPUTS).back();
  CHECK(finish.text(1) == MATCH && finish.whole(2) == last.whole(2) && finish.real(3) == 4000 && last.real(5) == 4000 && w.sent(REMOTE_SAY_INPUTS).size() == 2);
  CHECK(finish.part(4).whole(1) == 900 && finish.part(4).whole(11) == 1 && finish.part(4).whole(12) == 1 && finish.part(4).real(10) == 8000);
  w.now += 2.5, w.step();
  CHECK(w.sent(REMOTE_SAY_FINISH).size() == 2 && !w.play().finish_known);
  w.push(duo_finish_ack(MATCH)), w.step();
  w.now += 5, w.step();
  CHECK(w.sent(REMOTE_SAY_FINISH).size() == 2 && w.play().finish_known);
  // The next song of the same room: another link, and the last one's messages change nothing.
  w.me().finished = w.partner().finished = 1;
  w.show(REMOTE_RESULT);
  w.again(true);
  CHECK(w.only(REMOTE_SAY_AGAIN).whole(1) == 2 && w.only(REMOTE_SAY_AGAIN).whole(2) == 1);
  w.room.chooser = 2, w.room.match = "";
  w.show(REMOTE_SELECT);
  CHECK(!w.state().has_match && w.play().round == 2 && !strcmp(w.play().match, MATCH) && !w.play().abandoned);  // what was played stays played
  w.load(3);
  w.start(2, NEXT);
  w.push(duo_partner_finish(MATCH, 0, 0, "")), w.push(duo_finish_ack(MATCH));
  w.show(REMOTE_PLAYING);
  CHECK(!strcmp(w.play().match, NEXT) && w.play().partner_state == REMOTE_PARTNER_PLAYING && !w.play().finish_known);
}

static void LeavingThePlayStopsTheDrumAndKeepsTheRoom() {
  World w;
  w.meet(), w.load(), w.to_play();
  w.report(inputs({10}), 11);
  w.leave_play();
  w.report(inputs({10, 20}), 30);
  w.finish({}, 40);
  CHECK(w.only(REMOTE_SAY_ABANDON).text(1) == MATCH && w.sent(REMOTE_SAY_FINISH).empty() && w.only(REMOTE_SAY_INPUTS).real(5) == 11 && w.state().status == REMOTE_CONNECTED);
}

// ---------------------------------------------------------------- at a cabinet of the hall: the session's part of it

static void sit(World& w, int seat) {
  w.me().seat = w.room.chooser = seat + 1;
  w.room.code = "", w.room.phase = REMOTE_SELECT;
  w.open(REMOTE_JOIN_SEAT, "ticket");
  w.step();
  CHECK(w.state().status == REMOTE_CONNECTED);
}

static void ACabinetIsPlayedAloneAtEitherSeat() {
  for (int seat : {0, 1}) {
    World w;
    sit(w, seat);
    CHECK(w.only(REMOTE_SAY_JOIN).text(7) == "ticket" && w.state().seat == seat && !remote_partner(&w.state()) && remote_is_chooser(&w.state()));
    const OnlineBlock blocks[] = {{1, 0, 5, 11, ""}, {3, 0, 5, 12, ""}, {3, 1, 5, 13, ""}, {3, 2, 5, 14, ""}};
    RemoteSetup setup;
    CHECK(remote_setup_for(&w.state(), blocks, 4, 3, 10, 0, 0, 0, &setup) && setup.block == 12);  // the course as one plays it
    w.load();
    CHECK(w.play().seat == seat && !w.play().seats[1 - seat].there && w.play().seats[seat].setup.course == 3);
    w.prepared("audio", {1, 4});
    w.me().prepared = 1;
    w.loaded(seat ? "" : "own", seat ? "own" : "", 1.5);
    w.pass(2);
    CHECK(w.only(REMOTE_SAY_LOADED).text(4) == (seat ? "" : "own") && w.only(REMOTE_SAY_LOADED).text(5) == (seat ? "own" : ""));
    w.start_named();
    w.answer(true);
    w.show(REMOTE_PLAYING);
    Drum drum = inputs({10});
    w.report(drum, 11);
    CHECK(w.only(REMOTE_SAY_INPUTS).reals(3) == std::vector<double>{10});
    w.lose([&] { drum.push_back({20, 1}), w.report(drum, 21); });
    const Fields resume = w.only(REMOTE_SAY_JOIN).part(4);
    CHECK(resume.text(1) == "token" && resume.text(2) == MATCH);
    CHECK(w.sent(REMOTE_SAY_INPUTS).size() == 2 && w.sent(REMOTE_SAY_INPUTS)[0].reals(3) == std::vector<double>{10} && w.sent(REMOTE_SAY_INPUTS)[1].reals(3) == std::vector<double>{20});
    CHECK(w.play().round == 2 && w.play().partner_state == REMOTE_PARTNER_PLAYING && !w.play().has_stats);
    w.finish({}, 4000);
    w.only(REMOTE_SAY_FINISH);
    w.push(duo_finish_ack(MATCH));
    w.me().finished = 1;
    w.show(REMOTE_RESULT);
    CHECK(w.play().finish_known);
    w.again(true);
    CHECK(w.only(REMOTE_SAY_AGAIN).whole(2) == 1);
    w.show(REMOTE_SELECT);
    w.load(3);
    w.to_play();
    w.leave_play();
    CHECK(w.only(REMOTE_SAY_ABANDON).text(1) == MATCH);
    w.me().left_play = 1;
    w.show(REMOTE_RESULT);
    CHECK(w.state().status == REMOTE_CONNECTED);
    w.push(duo_closed("TURN_OVER"));
    w.end_with("TURN_OVER");
    CHECK(w.events == (std::vector<std::string>{"load", "load"}));
  }
}

static void ACabinetGoesOnWithoutThePartner() {
  World w;
  sit(w, 1);
  w.comes(1);
  w.show(REMOTE_SELECT);
  w.load();
  CHECK(w.play().seats[0].there && w.play().seats[0].setup.course == 2);
  w.room.members.pop_back();
  w.room.match = "";
  w.show(REMOTE_SELECT);
  CHECK(w.play().abandoned && !w.state().has_match && !remote_partner(&w.state()) && remote_is_chooser(&w.state()));
  w.load(3);
  CHECK(!w.play().seats[0].there && w.play().seats[1].there);
  w.show(REMOTE_SELECT);
  w.comes(1);
  w.show();
  w.load(4);
  w.to_play();
  w.partner().left_play = 1, w.partner().connected = 0;
  w.show();
  CHECK(w.play().partner_state == REMOTE_PARTNER_LEFT && !w.play().abandoned);
  w.report(inputs({10}), 11);
  CHECK(w.only(REMOTE_SAY_INPUTS).reals(3) == std::vector<double>{10});
  w.me().finished = 1;
  w.show(REMOTE_RESULT);
  CHECK(w.state().has_match);
  w.room.members.pop_back();
  w.show(REMOTE_SELECT);
  w.load(5);
  CHECK(!w.play().seats[0].there);
  CHECK(w.events == (std::vector<std::string>{"entered", "load", "left", "load", "load", "left", "load"}));
}

// ---------------------------------------------------------------- lost connections

static void ALostConnectionIsMadeAgainAndBothSidesCatchUp() {
  World w;
  w.meet(), w.load(), w.to_play();
  Drum drum = inputs({10});
  w.report(drum, 11);
  drum.push_back({20, 1}), w.report(drum, 21);
  drum.push_back({30, 1}), w.report(drum, 31);
  w.push(duo_ack(MATCH, 1)), w.push(duo_batch(MATCH, 1, 12, {})), w.step();
  Link& lost = w.link();
  const size_t before = w.links.size();
  w.acknowledged = 2;  // the server got one more than it could say; the next attempts reach nobody
  int attempts = 0;
  w.joined = [&](Link& l, const Fields&) { if (++attempts < 6) l.ends = "CONNECTION_LOST"; else w.welcome(l); };
  lost.ends = "CONNECTION_LOST";
  w.step();
  CHECK(w.state().status == REMOTE_RECONNECTING && lost.shut && w.links.size() == before);
  for (int i = 0; i < 300; ++i) drum.push_back({40.0 + i, i % 4});
  w.report(drum, 400);
  CHECK(w.links.size() == before + 1);  // at once, and then every half a second
  CHECK(w.pass(0.4) && w.links.size() == before + 1);
  CHECK(w.pass(0.15) && w.links.size() == before + 2);
  w.until([&] { return w.state().status == REMOTE_CONNECTED; });
  CHECK(attempts == 6);
  const Fields resume = w.only(REMOTE_SAY_JOIN).part(4);
  CHECK(resume.text(1) == "token" && resume.text(2) == MATCH && resume.whole(3) == 1);
  const std::vector<Fields> again = w.sent(REMOTE_SAY_INPUTS);
  CHECK(again.size() == 3 && again[0].whole(2) == 3 && again[0].reals(3).size() == 1 && again[1].whole(2) == 4 && again[1].reals(3).size() == 256 && again[2].whole(2) == 5 &&
        again[2].reals(3).size() == 44);
  CHECK(again[0].data->compare(*w.sent(REMOTE_SAY_INPUTS, lost)[2].data) == 0);  // sent again as it was
  CHECK(w.events == (std::vector<std::string>{"entered", "load"}));
}

// The song that is over stays for the game to look at, and is none of the room's any more.
static void ALossAfterASongSaysNothingOfIt() {
  World w;
  w.meet(), w.load(), w.to_play();
  w.push(duo_batch(MATCH, 1, 12, {})), w.step();
  w.lose();
  CHECK(w.only(REMOTE_SAY_JOIN).part(4).text(2) == MATCH && w.only(REMOTE_SAY_JOIN).part(4).whole(3) == 1);
  w.show(REMOTE_RESULT);
  w.lose();
  CHECK(w.only(REMOTE_SAY_JOIN).part(4).text(2) == MATCH);
  w.room.match = "";
  w.show(REMOTE_SELECT);
  CHECK(!w.state().has_match && w.play().round && w.play().over);
  for (int phase : {REMOTE_SELECT, REMOTE_SETUP}) {
    if (phase == REMOTE_SETUP) ++w.room.round, w.show(phase);
    w.lose();
    const Fields resume = w.only(REMOTE_SAY_JOIN).part(4);
    CHECK(resume.text(1) == "token" && !resume.has(2) && !resume.has(3));
  }
}

static void WhatWasSaidIntoALostConnectionIsSaidAgain() {
  World w;
  w.meet();
  w.room.round = 2, w.room.chart = "chart";
  w.show(REMOTE_SETUP);
  w.set_setup(true);
  w.lose();
  CHECK(w.only(REMOTE_SAY_SET_SETUP).whole(3) == 1);
  w.me().setup = DuoSetup().bytes(), w.me().has_setup = w.me().ready = 1;
  w.show();
  w.lose();
  CHECK(w.sent(REMOTE_SAY_SET_SETUP).empty());
  w.load(3);
  w.prepared("audio", {1});
  w.lose();
  CHECK(w.only(REMOTE_SAY_PREPARED).text(4) == "audio" && w.only(REMOTE_SAY_PREPARED).text(5) == "\1");
  CHECK(w.events == (std::vector<std::string>{"entered", "load"}));
  w.start();
  w.lose();
  CHECK(w.only(REMOTE_SAY_START_ANSWER).whole(3) == 1);
  w.show(REMOTE_PLAYING);
  w.finish({}, 100);
  w.lose();
  CHECK(w.only(REMOTE_SAY_FINISH).whole(2) == w.only(REMOTE_SAY_INPUTS).whole(2));
}

static void APlaceLostForGoodLeavesThePlayItsOwn() {
  {
    World w;
    w.meet(), w.load(), w.to_play();
    w.partner().connected = 0;
    w.show();
    w.breaks();
    w.link().ends = "CONNECTION_LOST";
    w.step();
    CHECK(w.state().status == REMOTE_RECONNECTING && w.play().line == REMOTE_LINE_AWAY && w.play().partner_state == REMOTE_PARTNER_AWAY);
    w.now += 16;
    w.end_with("CONNECTION_LOST");
    CHECK(!strcmp(w.play().match, MATCH) && !w.play().abandoned && w.play().line == REMOTE_LINE_LOST && w.play().partner_state == REMOTE_PARTNER_PLAYING);
    w.report(inputs({1}), 2);
    w.finish({}, 3);
  }
  World w;
  w.meet();
  w.refuse("RESUME_REFUSED");
  w.link().ends = "CONNECTION_LOST";
  w.end_with("RESUME_REFUSED");
}

static void ASilentLineIsALostOne() {
  World w;
  w.open(REMOTE_JOIN_PRIVATE);
  w.step();
  w.pass(3);
  w.mute = true;
  CHECK(w.pass(4.9) && w.links.size() == 1);  // the last answer came within the second before
  w.pass(1.5);
  CHECK(w.links.size() == 2 && w.links[0]->shut);
}

// ---------------------------------------------------------------- and besides

// In every phase: what was asked for goes out again, and nothing twice that the room shows.
static void ALossInEveryPhase() {
  World w;
  w.open(REMOTE_JOIN_PRIVATE);
  w.step();
  w.lose();  // WAITING
  CHECK(w.link().got.size() == 1 && w.only(REMOTE_SAY_JOIN).part(4).text(1) == "token" && !w.only(REMOTE_SAY_JOIN).has(2) && !w.only(REMOTE_SAY_JOIN).part(4).has(2));
  w.comes();
  w.show(REMOTE_SELECT);
  w.lose([&] { w.pick("official", "one"); });
  CHECK(w.only(REMOTE_SAY_PICK_SONG).text(2) == "official" && w.state().picking);
  w.room.round = 2, w.room.chart = "one";
  w.show(REMOTE_SETUP);
  w.lose([&] { w.unpick(); });
  CHECK(w.only(REMOTE_SAY_UNPICK_SONG).whole(1) == 2);
  // The room went on meanwhile: what was asked for comes too late, and is not said.
  w.lose([&] { w.set_setup(true), w.room.phase = REMOTE_SELECT; });
  CHECK(w.link().got.size() == 1);
  w.load(3);
  w.lose([&] { w.prepared("audio", {}), w.loaded("one", "two", 1); });
  CHECK(w.only(REMOTE_SAY_PREPARED).whole(2) == 1);
  w.pass(2);
  CHECK(w.only(REMOTE_SAY_LOADED).whole(2) == 1);
  w.room.match = MATCH, w.me().prepared = w.me().loaded = w.partner().prepared = w.partner().loaded = 1;
  // The start comes in with the way back.
  w.joined = [&](Link& l, const Fields&) {
    w.push(duo_welcome(1, "token", 0), l), w.push(duo_start(3, MATCH, (w.now + 3) * 1000 + AHEAD), l), w.push(w.room.bytes(), l);
  };
  w.room.phase = REMOTE_STARTING;
  w.lose();
  CHECK(w.play().has_start && w.sent(REMOTE_SAY_LOADED).empty() && w.sent(REMOTE_SAY_START_ANSWER).empty());
  w.answer(true);
  const double zero = w.play().zero_at;
  w.lose();
  CHECK(w.only(REMOTE_SAY_START_ANSWER).whole(3) == 1 && w.play().zero_at == zero);
  // PLAYING begins while the line is lost.
  w.joined = [&](Link& l, const Fields&) { w.welcome(l); };
  w.room.phase = REMOTE_PLAYING;
  w.lose([&] { w.report(inputs({5}), 6); });
  CHECK(w.play().agreed && w.only(REMOTE_SAY_INPUTS).reals(3).size() == 1);
  w.acknowledged = 1;
  w.lose([&] { w.leave_play(); });
  CHECK(w.only(REMOTE_SAY_ABANDON).text(1) == MATCH && w.sent(REMOTE_SAY_INPUTS).empty());
  w.me().left_play = 1;
  w.room.phase = REMOTE_RESULT;
  w.lose([&] { w.again(true); });
  CHECK(w.sent(REMOTE_SAY_ABANDON).empty() && w.sent(REMOTE_SAY_AGAIN).empty());  // it was not RESULT when it was asked for
  w.lose([&] { w.again(true); });
  CHECK(w.only(REMOTE_SAY_AGAIN).whole(1) == 3);
  w.me().again = 1;
  w.lose();
  CHECK(w.sent(REMOTE_SAY_AGAIN).empty() && w.link().got.size() == 1);
  // And between two attempts the player goes.
  w.breaks();
  w.link().ends = "CONNECTION_LOST";
  w.step(), w.step(), w.step();
  w.session->leave();
  CHECK(!w.step() && !strcmp(w.state().code, "LEFT"));
}

static void ASessionRefusedOnTheWayBack() {
  World w;
  w.meet();
  w.joined = [&](Link& l, const Fields&) { if (l.session == "new") w.welcome(l); else l.ends = "AUTH_REQUIRED"; };
  w.link().ends = "CONNECTION_LOST";
  w.step();
  w.until([&] { return w.state().status == REMOTE_CONNECTED; });
  CHECK(w.asked == (std::vector<int>{0, 0, 1}));
  for (const char* code : {"BANNED", "NOT_AVAILABLE"}) {
    World gone;
    gone.meet();
    gone.joined = [=](Link& l, const Fields&) { l.ends = code; };
    gone.link().ends = "CONNECTION_LOST";
    gone.end_with(code);
  }
  World late;  // the site takes its time to give another
  late.meet();
  late.joined = [](Link& l, const Fields&) { l.ends = "AUTH_REQUIRED"; };
  late.services.session = [](void* u, int renew, char* session, size_t size) { return ((World*)u)->now += renew ? 16 : 0, snprintf(session, size, "s"), ""; };
  World* const at = &late;
  RemoteSaid said = {};
  said.target = REMOTE_JOIN_PRIVATE;
  late.joined = [at](Link& l, const Fields&) { at->welcome(l); };
  late.session.reset(new RemoteSession(late.services, said, [](const RemoteEvent&) {}));
  late.step();
  late.joined = [](Link& l, const Fields&) { l.ends = "AUTH_REQUIRED"; };
  late.link().ends = "CONNECTION_LOST";
  late.end_with("CONNECTION_LOST");
  World busy;  // it cannot be checked now: tried again
  busy.meet();
  int tries = 0;
  busy.joined = [&](Link& l, const Fields&) { if (++tries < 4) l.ends = "AUTH_UNAVAILABLE"; else busy.welcome(l); };
  busy.link().ends = "CONNECTION_LOST";
  busy.step();
  busy.until([&] { return busy.state().status == REMOTE_CONNECTED; });
  CHECK(tries == 4);
}

static void WhatTheServerMayAlsoDo() {
  for (const char* code : {"LOAD_FAILED", "AUDIO_MISMATCH", "CHART_MISMATCH", "LOAD_TIMEOUT", "START_VOIDED"}) {
    World w;
    w.meet(), w.load(), w.start();
    w.room.round = 3, w.room.match = "";
    w.push(duo_notice(code, 2));
    w.show(REMOTE_SETUP);
    CHECK(w.events.back() == std::string(code) + "/1" && w.play().voided && !w.play().match[0] && w.state().status == REMOTE_CONNECTED);
    w.answer(true), w.leave_play(), w.report(inputs({1}), 2);  // the play has not heard of it yet
    CHECK(w.sent(REMOTE_SAY_START_ANSWER).size() == 1 && w.sent(REMOTE_SAY_ABANDON).empty() && w.sent(REMOTE_SAY_INPUTS).empty());
    w.load(4);
    CHECK(w.play().round == 4 && !w.play().over && !w.play().voided && !w.play().partner.count);
  }
  {
    World w;
    w.meet(), w.load(3), w.start();
    DuoRoom old = w.room;
    old.round = 2, old.phase = REMOTE_SETUP;
    w.push(old.bytes()), w.step();
    CHECK(w.state().room.round == 3 && w.state().has_match);  // of an earlier round
    // PLAYING of another match agrees to nothing.
    w.room.match = NEXT;
    w.show(REMOTE_PLAYING);
    CHECK(!w.play().agreed);
    w.push(duo_batch(MATCH, 1, NAN, {})), w.push(field(4, field(1, MATCH) + field(2, 1) + field(3, Bytes(16, 0)) + field(4, Bytes(1, 0)))), w.push(duo_batch(MATCH, 1, 5, {{1, 7}}));
    w.step();
    CHECK(w.play().partner.last_batch == 0 && w.state().status == REMOTE_CONNECTED);
    w.push(field(11, "x")), w.push(Bytes()), w.step();
    CHECK(w.state().status == REMOTE_CONNECTED);
    w.push(Bytes("\xff\xff", 2)), w.step();
    CHECK(w.state().status == REMOTE_RECONNECTING);  // no message: the line is given up, not the room
  }
  for (const char* code : {"IDLE", "DRAINING", "REPLACED", "PROTOCOL_ERROR", "PARTNER_LEFT"}) {
    World w;
    w.meet(), w.load(), w.to_play();
    w.push(duo_closed(code)), w.push(duo_batch(MATCH, 1, 5, {}));
    w.end_with(code);
    CHECK(!w.play().voided && !w.play().abandoned && !strcmp(w.play().match, MATCH) && w.play().over && !w.play().partner.last_batch);
    CHECK((w.play().partner_state == REMOTE_PARTNER_LEFT) == !strcmp(code, "PARTNER_LEFT"));
  }
  {  // another account plays by now
    World w;
    w.meet();
    w.stays = false;
    w.end_with("LEFT");
    CHECK(w.sent(REMOTE_SAY_LEAVE).size() == 1);
  }
  {  // the server's own time to come back
    World w;
    w.joined = [&](Link& l, const Fields&) { w.push(duo_welcome(1, "token", 0, "me", 4000), l), w.push(w.room.bytes(), l); };
    w.open(REMOTE_JOIN_PRIVATE), w.step();
    w.opens = false;
    w.link().ends = "CONNECTION_LOST";
    CHECK(w.pass(3.9) && !w.pass(0.3) && !strcmp(w.state().code, "CONNECTION_LOST"));
  }
  World w;  // the clock is asked eight times quickly and then every second, over two lines, and never by the same number
  w.open(REMOTE_JOIN_PRIVATE), w.step(), w.pass(20);
  CHECK(w.session->watch().clock.last_id >= 24 && w.session->watch().clock.last_id <= 28 && fabs(remote_clock_offset_ms(&w.session->watch().clock) - AHEAD) < 1e-3);
  const uint32_t before = w.session->watch().clock.last_id;
  w.lose(), w.pass(1);
  CHECK(w.session->watch().clock.last_id > before + 2);
  // What the lost line was asked is not measured on the next one.
  w.mute = true, w.pass(1.1);
  const RemoteClock& clock = w.session->watch().clock;
  const uint32_t unanswered = clock.last_id;
  const int trips = clock.count;
  w.lose();
  w.push(duo_pong(unanswered, w.now * 1000));
  CHECK(clock.count == trips && fabs(remote_clock_offset_ms(&clock) - AHEAD) < 1e-3);
}

// A partner who strikes more than there is room for at first: what the game holds stays good until it has looked again.
static void TheGameReadsWhileTheDrumGrows() {
  World w;
  w.meet(), w.load(), w.to_play();
  const RemoteState held = w.state();
  int count = 0;
  uint32_t number = 0;
  for (; count < 9000; count += 250) {
    Drum more;
    for (int i = 0; i < 250; ++i) more.push_back({(double)(count + i), i % 4});
    w.push(duo_batch(MATCH, ++number, count + 250, more));
    w.step();
    if (count == 5000) {
      const RemoteState kept = w.state();
      CHECK(kept.play.partner.count == 5250 && kept.play.partner.inputs != held.play.partner.inputs);
      for (int i = 0; i < kept.play.partner.count; ++i) CHECK(kept.play.partner.inputs[i].ms == i);
    }
  }
  CHECK(!held.play.partner.count && held.play.partner.inputs);
  w.session->seen(held.arrays);  // the game still has the state it began with
  volatile double sum = held.play.partner.inputs[0].ms;  // AddressSanitizer: still there
  (void)sum;
  w.session->seen(w.state().arrays);
  for (int i = 0; i < 9000; ++i) CHECK(w.play().partner.inputs[i].ms == i);
}

// ---------------------------------------------------------------- whole games

static void whole_games() {
  int rounds = 0, cuts = 0, voided = 0, resent = 0;
  for (unsigned seed = 1; seed <= 150; ++seed) {
    const HallResult r = play_in_hall(seed);
    checks += r.checks;
    if (!r.wrong.empty()) ++failures, printf("hall %u: %s\n", seed, r.wrong.c_str());
    rounds += r.rounds, cuts += r.cuts, voided += r.voided, resent += r.resent;
  }
  printf("%d songs of two in 150 rooms, %d lines cut, %d starts voided, %d batches sent again\n", rounds, cuts, voided, resent);
  CHECK(rounds == 300 && cuts > 300 && voided && resent > 100);
}

int main() {
  WhyARoomCannotBeJoinedIsSaid();
  AJoinWithoutAnAnswerIsMadeAgainOnce();
  ATicketIsTriedUntilItIsTooOld();
  ARoomIsComeBackToWithoutTheRound();
  ARefusedSessionIsTradedForANewOneOnce();
  LookingForAPartnerCanBeStoppedAtAnyTime();
  ASongIsChosenSetUpAndLoaded();
  BothSeatsLoadAndTheStartIsOnTheOwnClock();
  ARoundGivenUpBeforeThePlayIsAbandoned();
  GoingAfterHavingLoadedIsSaid();
  AStartAgreedToKeepsItsMatchUnlessItIsTakenBack();
  TheOwnDrumGoesOutAsItIsPlayed();
  ThePartnersDrumAndEndAreTakenOnce();
  WhatALossHeldBackDoesNotMeasureTheLine();
  TheEndIsSaidUntilTheServerHasIt();
  LeavingThePlayStopsTheDrumAndKeepsTheRoom();
  ACabinetIsPlayedAloneAtEitherSeat();
  ACabinetGoesOnWithoutThePartner();
  ALostConnectionIsMadeAgainAndBothSidesCatchUp();
  ALossAfterASongSaysNothingOfIt();
  WhatWasSaidIntoALostConnectionIsSaidAgain();
  APlaceLostForGoodLeavesThePlayItsOwn();
  ASilentLineIsALostOne();
  ALossInEveryPhase();
  ASessionRefusedOnTheWayBack();
  WhatTheServerMayAlsoDo();
  TheGameReadsWhileTheDrumGrows();
  whole_games();
  printf("%d checks, %d failures; a state is %zu bytes, what is said %zu\n", checks, failures, sizeof(RemoteState), sizeof(RemoteSaid));
  return failures != 0;
}
