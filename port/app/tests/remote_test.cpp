// remote.cpp as the game uses it, both threads as fast as they go: a partner with more strikes than there is room for at
// first, an own drum that comes faster than the ring takes it, and a connection that breaks all the time. For
// ThreadSanitizer and AddressSanitizer too. The server is this file's, on the room's own thread.
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "../src/grpc_line.h"
#include "../src/remote.h"
#include "remote_rooms.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static const char MATCH[] = "0123456789abcdef0123456789abcdef";
static const int THEIRS = 20000, OWN = 9000;
static OnlineInput theirs(int i) { return {i * 0.25 - 1000, i * 7 % 4}; }
static OnlineInput own(int i) { return {i * 0.5 - 1000, i * 5 % 4}; }

// ---------------------------------------------------------------- the server, all on the room's thread
struct Server {
  DuoRoom room;
  std::deque<Bytes> inbox;
  Bytes taken;
  bool open = false, broken = false;
  int seed = 1;
  double next = 0;
  std::vector<Bytes> batches;  // the player's, whole and in their order
  std::vector<OnlineInput> heard;
  double final_ms = 0;
  bool finished = false;
  uint32_t passed = 0;
  std::atomic<int> lines{0}, leaves{0};
  std::atomic<bool> stays{true}, sound{true};

  int chance(int n) { return (int)((unsigned)(seed = seed * 1103515245 + 12345) >> 8) % n; }
  void show() { inbox.push_back(room.bytes()); }
  Bytes batch(uint32_t number) {  // 100 strikes each
    std::vector<OnlineInput> some;
    for (int i = 0; i < 100; ++i) some.push_back(theirs((int)(number - 1) * 100 + i));
    return duo_batch(MATCH, number, theirs((int)number * 100).ms, some);
  }
  void hear(const Bytes& m) {
    const int kind = kind_of(m);
    const Fields f = Fields(m).part((uint32_t)kind);
    if (kind == REMOTE_SAY_JOIN) {
      const bool back = f.has(4);
      inbox.push_back(duo_welcome(1, "token", back ? (uint32_t)batches.size() : 0));
      if (room.phase == REMOTE_STARTING) inbox.push_back(duo_start(room.round, MATCH, grpc_now() * 1000 + 500));
      if (back && room.phase == REMOTE_PLAYING) passed = (uint32_t)f.part(4).whole(3);
      show();
    } else if (kind == REMOTE_SAY_CLOCK) {
    } else if (kind == REMOTE_SAY_LEAVE) {
      ++leaves, inbox.push_back(duo_closed("LEFT"));
    } else if (kind == REMOTE_SAY_PREPARED) {
      const Bytes flipped = f.text(5);
      if (flipped.size() != 3000) sound = false;
      room.members[0].prepared = room.members[1].prepared = 1, room.phase = REMOTE_STARTING, room.match = MATCH;
      inbox.push_back(duo_start(room.round, MATCH, grpc_now() * 1000 + 500)), show();
    } else if (kind == REMOTE_SAY_START_ANSWER) {
      room.phase = REMOTE_PLAYING, show();
    } else if (kind == REMOTE_SAY_INPUTS) {
      const uint32_t number = (uint32_t)f.whole(2);
      if (number == batches.size() + 1) {
        batches.push_back(m);
        const std::vector<double> times = f.reals(3);
        const Bytes types = f.text(4);
        for (size_t i = 0; i < times.size(); ++i) heard.push_back({times[i], types[i]});
      } else if (number > batches.size()) sound = false;
      inbox.push_back(duo_ack(MATCH, (uint32_t)batches.size()));
    } else if (kind == REMOTE_SAY_FINISH && f.whole(2) == (int64_t)batches.size()) {
      final_ms = f.real(3), finished = true;
      inbox.push_back(duo_finish_ack(MATCH));
    }
  }
  void work() {  // a little of the partner's drum
    if (room.phase != REMOTE_PLAYING || grpc_now() < next) return;
    next = grpc_now() + 0.001;  // so that the drum grows while the game looks at it
    if (passed < THEIRS / 100) inbox.push_back(batch(++passed));
    else if (passed == THEIRS / 100) ++passed, inbox.push_back(duo_partner_finish(MATCH, THEIRS / 100, 5000, field(1, 77)));
    if (chance(25) == 0) broken = true;
  }
};
static Server* server;

static RoomServices services() {
  return {[](void*, char* url, size_t size, int* protocol) { return snprintf(url, size, "http://duo.test"), *protocol = 1, ""; },
          [](void*, int, char* session, size_t size) { return snprintf(session, size, "s"), ""; },
          [](void*) { return (int)(server->stays && !remote_giving_up()); },
          [](void*, const char*, const char*) -> void* {
            if (server->open) server->sound = false;
            return server->open = true, server->broken = false, ++server->lines, server->inbox.clear(), server;
          },
          [](void*, void*, const void* message, size_t size) {
            if (!server->broken) server->hear(Bytes((const char*)message, size));
          },
          [](void*, void*, RoomHeard* out) {
            Server& s = *server;
            *out = {};
            out->at = grpc_now();
            s.work();
            if (s.broken) return out->ended = 1, snprintf(out->code, sizeof out->code, "CONNECTION_LOST"), 1;
            if (s.inbox.empty()) return 0;
            s.taken = s.inbox.front(), s.inbox.pop_front();
            return out->data = (const uint8_t*)s.taken.data(), out->size = s.taken.size(), 1;
          },
          [](void*, void*) { server->open = false; },
          [](void*) { return grpc_now(); },
          [](void*, const char*) {},
          nullptr};
}

template <class F>
static bool wait_until(F done, double sec = 20) {
  for (const double by = grpc_now() + sec; grpc_now() < by; usleep(200))
    if (done()) return true;
  return false;
}

static void begin(int phase) {
  delete server;
  server = new Server;
  DuoMember partner;
  for (int i = 0; i < 500; ++i) partner.flipped.push_back(i);
  partner.seat = 2, partner.id = "ka", partner.name = "Ka", partner.has_setup = 1, partner.setup = DuoSetup().bytes();
  server->room.members.push_back(partner);
  server->room.members[0].has_setup = 1, server->room.members[0].setup = DuoSetup().bytes();
  server->room.phase = phase, server->room.round = 2, server->room.source = "fanmade", server->room.chart = "chart", server->room.json = "{}";
}

static void a_song() {
  begin(REMOTE_LOADING);
  CHECK(remote_quick_match() && !remote_quick_match());
  const RemoteState* s = nullptr;
  CHECK(wait_until([&] { return s = remote_look(), s->has_match != 0; }));
  RemoteEvent e;
  CHECK(remote_take(&e) && e.kind == REMOTE_ENTERED && wait_until([&] { return remote_take(&e) != 0; }) && e.kind == REMOTE_LOAD);
  std::vector<int> flipped(3000);
  for (int i = 0; i < 3000; ++i) flipped[(size_t)i] = i % 128;
  CHECK(remote_prepared("audio", flipped.data(), 3000));
  CHECK(wait_until([&] { return s = remote_look(), s->play.has_start != 0; }) && remote_answer_start(1));
  CHECK(wait_until([&] { return s = remote_look(), s->play.agreed != 0; }));
  RemotePlayout playout;
  remote_playout_make(&playout, &s->play.partner, 0.25, 0);
  std::vector<OnlineInput> played;
  int struck = 0, wrong = 0, frames = 0, refused = 0;
  double song_ms = -1000;
  bool finished = false;
  RemoteStats stats = {};
  for (const double by = grpc_now() + 60; grpc_now() < by; ++frames) {
    s = remote_look();
    if (!remote_follow(s, 2, &playout, s->play.zero_at + song_ms / 1000)) break;
    if (frames < 400 && frames % 8 == 0) {  // a slow frame: what this state points to has to be there after it
      usleep(15000);
      for (int i = 0; i < s->play.partner.count; ++i) wrong += s->play.partner.inputs[i].ms != theirs(i).ms;
      for (int i = 0; i < s->play.flipped_count; ++i) wrong += s->play.flipped[i] != i;
    }
    while ((int)played.size() < OWN && own((int)played.size()).ms <= song_ms) played.push_back(own((int)played.size()));
    if (!finished) {
      remote_report(played.data(), (int)played.size(), song_ms);
      if ((int)played.size() == OWN) finished = remote_finish(&stats, own(OWN).ms) != 0, refused += !finished;
    }
    remote_playout_frame(&playout, song_ms);
    double at;
    int is_ka, is_right;
    while (remote_playout_take(&playout, &at, &is_ka, &is_right)) {
      const OnlineInput want = theirs(struck++);
      wrong += at != want.ms || is_ka != (want.type == 0 || want.type == 3) || is_right != (want.type >= 2);
    }
    if (song_ms < 9000) song_ms += 40;  // the own drum is there long before the ring can take it
    if (finished && s->play.finish_known && remote_inputs_whole(&s->play.partner) && remote_playout_reached(&playout, 5000)) break;
    if (frames % 16 == 0) usleep(100);
  }
  CHECK(finished && struck == THEIRS && !wrong && s->play.partner_state == REMOTE_PARTNER_FINISHED && s->play.stats.score == 77);
  remote_stop();
  CHECK(server->sound && server->finished && server->final_ms == own(OWN).ms && (int)server->heard.size() == OWN && server->leaves == 1 && !server->open);
  int other = 0;
  for (int i = 0; i < OWN && i < (int)server->heard.size(); ++i) other += server->heard[(size_t)i].ms != own(i).ms || server->heard[(size_t)i].type != own(i).type;
  CHECK(!other);
  printf("%d and %d strikes over %d lines, %d frames, the end refused %d times\n", struck, (int)server->heard.size(), server->lines.load(), frames, refused);
}

// Ended at any moment, with words still on their way that nobody will take.
static void ended() {
  int flipped[100] = {};
  for (int i = 0; i < 300; ++i) {
    begin(REMOTE_LOADING);
    CHECK(remote_create_private());
    for (int k = 0; k < i % 40; ++k) {
      remote_look();
      remote_prepared("audio", flipped, 100);
      remote_answer_start(1);
      const OnlineInput some[] = {own(0), own(1), own(2)};
      remote_report(some, k % 4, k);
      usleep((useconds_t)(i % 7) * 50);
    }
    if (i % 3 == 0) remote_leave();
    if (i % 3 == 1) server->stays = false;
    if (i % 3 != 2) CHECK(wait_until([] { return remote_look()->status == REMOTE_OUT; }) && !strcmp(remote_look()->code, "LEFT"));
    if (i % 2) remote_forget();
    else remote_stop();
    CHECK(i % 3 == 2 && i % 2 ? true : remote_look()->status == REMOTE_OUT && !remote_look()->has_room);
    remote_stop();
    CHECK(!server->open);
  }
}

int main() {
  const RoomServices own_services = services();
  remote_use(&own_services);
  for (int i = 0; i < 5; ++i) a_song();
  ended();
  remote_use(nullptr);
  delete server;
  printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
