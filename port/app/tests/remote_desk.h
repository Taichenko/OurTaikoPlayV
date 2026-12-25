// The room server of remote two-player play for the tests that play the game's side with the real session and its thread,
// after RemoteRoomFlowTests.FakeDuo: it answers by itself what a server answers, on the room's thread, and the partner
// does what the test has them do.
#ifndef REMOTE_DESK_H
#define REMOTE_DESK_H

#include <time.h>
#include <unistd.h>

#include <atomic>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "../src/room_link.h"
#include "../src/remote.h"
#include "multi_rooms.h"
#include "remote_rooms.h"

static const char NUMBER[] = "48213";
static DuoSetup setup_of(const char* course, int block, int level, int ready_options = 0) {
  DuoSetup s;
  s.course = course, s.side = "single", s.block = block, s.level = level, s.speed = ready_options ? 20 : 10, s.inverse = ready_options != 0, s.random = ready_options != 0;
  return s;
}
static Bytes stats_bytes(int score, int good = 7, int ok = 1, int bad = 0, int crown = 2) {  // PlayStats
  return field(1, score) + field(2, good) + field(3, ok) + field(4, bad) + field(5, 8) + field(6, 12) + field_of(7, 9000) + field(8, 1) + field(9, crown);
}

struct Duo {  // shared with the room's thread
  std::mutex mutex;
  std::deque<Bytes> inbox;
  std::vector<Bytes> got;
  std::string ends, find_says, session_says, refusal;
  std::atomic<int> opened{0}, open{0}, matches{0};
  std::atomic<bool> hold{false};
  Bytes taken;
  int seat = 0;  // the player's
  DuoRoom room;
  const RoomLinkWatch* watch = nullptr;
  bool mute = false, unavailable = false, partner_keeps_up = true, partner_holds_start = false, dead = false;
  std::string partner_name = "Katsu", json;

  Duo() { fresh(0); }
  void fresh(int own) {
    std::lock_guard<std::mutex> lock(mutex);
    seat = own;
    room = DuoRoom();
    room.members.clear(), room.code.clear();
    room.title = "Room Song", json = chart_json(CHART);
    inbox.clear(), got.clear();
    ends = find_says = session_says = refusal = "";
    mute = unavailable = partner_holds_start = dead = false, partner_keeps_up = true, hold = false;
  }
  DuoMember* of(int place) {
    for (DuoMember& m : room.members)
      if (m.seat == place + 1) return &m;
    return nullptr;
  }
  DuoMember* me() { return of(seat); }
  DuoMember* other() { return of(1 - seat); }
  void say(const Bytes& m) { if (!mute) inbox.push_back(m); }
  void show() { say(room.bytes()); }
  void sit(int place, const char* id, const std::string& name) {
    DuoMember m;
    m.seat = place + 1, m.id = id, m.name = name;
    room.members.push_back(m);
  }
  void clear() { for (DuoMember& m : room.members) m.ready = m.prepared = m.loaded = m.finished = m.left_play = m.again = 0, m.flipped.clear(); }
  void no_setups() { for (DuoMember& m : room.members) m.has_setup = 0, m.setup.clear(); }
  void choose(const std::string& source, const std::string& chart) {
    room.source = source, room.chart = chart, room.json = json;
    room.phase = REMOTE_SETUP, ++room.round;
    no_setups(), clear();
  }
  void begin() {
    if (room.phase != REMOTE_SETUP || room.members.size() < 2) return;
    for (const DuoMember& m : room.members) if (!m.ready) return;
    room.phase = REMOTE_LOADING;
  }
  void end() {
    if (room.phase != REMOTE_PLAYING) return;
    bool all = true;
    for (const DuoMember& m : room.members) {
      if (!m.finished && !m.left_play) return;
      all = all && m.finished;
    }
    room.phase = REMOTE_RESULT;
    if (all) ++room.completed, room.chooser = 3 - room.chooser;
  }
  void next() {
    for (const DuoMember& m : room.members) if (!m.again) return;
    room.phase = REMOTE_SELECT, room.source = room.chart = room.json = room.match = "";
    no_setups(), clear();
  }
  void fall(const char* code, int whose) {  // back to the setup, nobody ready, what they had chosen kept
    say(duo_notice(code, whose < 0 ? 0 : whose + 1));
    room.phase = REMOTE_SETUP, ++room.round, room.match.clear();
    clear(), show();
  }
  void hear(const Bytes& m) {
    const int kind = kind_of(m);
    const Fields f = Fields(m).part((uint32_t)kind);
    if (kind == REMOTE_SAY_CLOCK) { say(duo_pong((uint32_t)f.whole(1), grpc_now() * 1000)); return; }
    got.push_back(m);
    if (mute) return;
    const bool of_round = (kind >= REMOTE_SAY_PICK_SONG && kind <= REMOTE_SAY_START_ANSWER) || kind == REMOTE_SAY_AGAIN;
    if (of_round && f.whole(1) != room.round) return;  // too late
    switch (kind) {
      case REMOTE_SAY_JOIN:
        if (!refusal.empty()) { say(duo_closed(refusal.c_str())); return; }
        if (!f.has(1) && room.code.empty()) room.code = NUMBER;
        if (!me()) sit(seat, "me", "Don");
        me()->connected = 1;
        say(duo_welcome(seat + 1, "token", 0));
        show();
        return;
      case REMOTE_SAY_LEAVE: say(duo_closed("LEFT")); return;
      case REMOTE_SAY_PICK_SONG:
        if (unavailable) { say(duo_notice("SONG_UNAVAILABLE", seat + 1)); return; }
        choose(f.text(2), f.text(3));
        break;
      case REMOTE_SAY_UNPICK_SONG: room.phase = REMOTE_SELECT, room.source = room.chart = room.json = "", no_setups(), clear(); break;
      case REMOTE_SAY_SET_SETUP: me()->has_setup = 1, me()->setup = f.text(2), me()->ready = (int)f.whole(3), begin(); break;
      case REMOTE_SAY_PREPARED:
        if (!f.whole(2)) { fall("LOAD_FAILED", seat); return; }
        me()->prepared = 1;
        if (partner_keeps_up && other()) other()->prepared = 1;
        break;
      case REMOTE_SAY_LOADED:
        if (!f.whole(2)) { fall("LOAD_FAILED", seat); return; }
        for (DuoMember& each : room.members) each.loaded = 1;
        char match[40];
        snprintf(match, sizeof match, "%032d", ++matches);
        room.match = match, room.phase = REMOTE_STARTING;
        say(duo_start(room.round, room.match, grpc_now() * 1000 + (double)f.whole(6) + 400));
        break;
      case REMOTE_SAY_START_ANSWER:
        if (partner_holds_start) return;
        room.phase = REMOTE_PLAYING;
        break;
      case REMOTE_SAY_INPUTS: say(duo_ack(f.text(1), (uint32_t)f.whole(2))); return;
      case REMOTE_SAY_FINISH: me()->finished = 1, say(duo_finish_ack(f.text(1))), end(); break;
      case REMOTE_SAY_ABANDON: me()->left_play = 1, end(); break;
      case REMOTE_SAY_AGAIN: me()->again = (int)f.whole(2), next(); break;
      default: return;
    }
    show();
  }

  // ---- what the test does with the room, which the player is shown
  void change(const std::function<void(DuoRoom&)>& with) {
    std::lock_guard<std::mutex> lock(mutex);
    with(room);
    show();
  }
  void before(const std::function<void(DuoRoom&)>& with) {
    std::lock_guard<std::mutex> lock(mutex);
    with(room);
  }
  void partner_enters() { change([this](DuoRoom& r) { sit(1 - seat, "katsu", partner_name); r.phase = REMOTE_SELECT; }); }
  void partner_there() { before([this](DuoRoom& r) { sit(1 - seat, "katsu", partner_name); r.phase = REMOTE_SELECT; }); }
  void partner_picks(const std::string& chart = CHART) { change([&](DuoRoom&) { choose("fanmade", chart); }); }
  void partner_sets(const DuoSetup& s, int ready) { change([&](DuoRoom&) { other()->has_setup = 1, other()->setup = s.bytes(), other()->ready = ready, begin(); }); }
  void partner_prepares() { change([this](DuoRoom&) { other()->prepared = 1; }); }
  void partner_connected(int on) { change([&](DuoRoom&) { other()->connected = on; }); }
  void partner_finishes(const Bytes& stats) {
    std::lock_guard<std::mutex> lock(mutex);
    other()->finished = 1;
    say(duo_partner_finish(room.match, 0, 5000, stats));
    end(), show();
  }
  void partner_again() { change([this](DuoRoom&) { other()->again = 1, next(); }); }
  void tell(const char* code, int whose = -1) {
    std::lock_guard<std::mutex> lock(mutex);
    say(duo_notice(code, whose + 1));
  }
  void falls(const char* code, int whose) {
    std::lock_guard<std::mutex> lock(mutex);
    fall(code, whose);
  }
  void close(const char* code) {
    std::lock_guard<std::mutex> lock(mutex);
    say(duo_closed(code));
  }
  void cut() {  // the line; what was still to be heard is lost
    std::lock_guard<std::mutex> lock(mutex);
    inbox.clear();
    ends = "CONNECTION_LOST";
  }
  void answers(bool on) {  // whether a new line gets through
    std::lock_guard<std::mutex> lock(mutex);
    dead = !on;
  }
  std::vector<Bytes> told() {
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<Bytes> out;
    out.swap(got);
    return out;
  }
  Bytes last(int kind) {  // of what was said since, "" without one
    std::lock_guard<std::mutex> lock(mutex);
    for (size_t i = got.size(); i-- > 0;)
      if (kind_of(got[i]) == kind) return got[i];
    return "";
  }
  int times(int kind) {
    std::lock_guard<std::mutex> lock(mutex);
    int n = 0;
    for (const Bytes& m : got) n += kind_of(m) == kind;
    return n;
  }
} duo;
static int s_account = 1;

static const RoomServices FAKE = {
    .find = [](void*, char* url, size_t size, int* protocol) {
      while (duo.hold && !remote_giving_up()) usleep(500);
      snprintf(url, size, "http://duo.test");
      *protocol = REMOTE_PROTOCOL;
      return duo.find_says.c_str();
    },
    .session = [](void*, int, char* session, size_t size) {
      snprintf(session, size, "s");
      return duo.session_says.c_str();
    },
    .stays = [](void*) { return (int)!remote_giving_up(); },
    .signed_in = [] { return s_account; }};

// The connection itself, instead of room_link_none.c's (test.sh leaves that out): what measures the clock is on it too.
extern "C" {
double grpc_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}
RoomLink* room_link_open(const char* url, const char* path, const char* session, size_t max_send) { return room_link_watched(url, path, session, max_send, nullptr); }
const char* grpc_code_of(int, const char* detail) { return detail; }
RoomLink* room_link_watched(const char*, const char*, const char*, size_t, const RoomLinkWatch* watch) {
  std::lock_guard<std::mutex> lock(duo.mutex);
  duo.inbox.clear();
  duo.ends = duo.dead ? "SERVER_UNREACHABLE" : "";
  duo.watch = watch;
  ++duo.open, ++duo.opened;
  return (RoomLink*)&duo;
}
static void on_its_way(const void* message, size_t size) {  // with the lock
  if (duo.watch) duo.watch->leaving(duo.watch->user, 1, (const uint8_t*)message, size, grpc_now());
  if (!duo.dead) duo.hear(Bytes((const char*)message, size));
}
void room_link_send(RoomLink*, const void* message, size_t size) {
  std::lock_guard<std::mutex> lock(duo.mutex);
  on_its_way(message, size);
}
void grpc_send_here(GrpcLine*, int, const void* message, size_t size) { on_its_way(message, size); }
void grpc_lose_here(GrpcLine*, const char*) { duo.ends = "CONNECTION_LOST"; }
int room_link_take(RoomLink*, GrpcEvent* out) {
  std::lock_guard<std::mutex> lock(duo.mutex);
  *out = {};
  out->stream = 1, out->at = grpc_now();
  if (duo.watch) duo.watch->work(duo.watch->user, nullptr, out->at);
  while (!duo.inbox.empty()) {
    duo.taken = duo.inbox.front();
    duo.inbox.pop_front();
    if (duo.watch && duo.watch->arrived(duo.watch->user, 1, (const uint8_t*)duo.taken.data(), duo.taken.size(), out->at)) continue;
    out->data = (const uint8_t*)duo.taken.data();
    out->size = duo.taken.size();
    return 1;
  }
  if (duo.ends.empty()) return 0;
  out->ended = 1, out->status = GRPC_UNAVAILABLE;
  snprintf(out->detail, sizeof out->detail, "%s", duo.ends.c_str());
  duo.ends.clear();
  return 1;
}
void room_link_close(RoomLink*) { --duo.open; }
}

#endif  // REMOTE_DESK_H
