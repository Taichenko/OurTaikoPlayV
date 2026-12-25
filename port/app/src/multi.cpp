#include "multi.h"

#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#include "multi_session.h"
#include "online.h"
#include "room_link.h"
#include "site_rooms.h"
#include "threads_vita.h"

namespace {

const char PATH[] = "/ourtaiko.multiplay.v1.MultiEnso/Connect";  // MultiTransport.cs:49
const size_t SEND_MOST = 64 << 10;
const int LOOK_US = 10 * 1000;    // how often the thread looks at what came and what is to be said
const double ACCOUNT_SEC = 0.25;  // and at who plays
const unsigned SAID = 32, EVENTS = 32;

// A ring of one that puts and one that takes, without a lock. What does not fit is refused.
template <class T, unsigned N>
class Ring {
 public:
  bool put(const T& one) {
    const unsigned at = put_.load(std::memory_order_relaxed);
    if (at - taken_.load(std::memory_order_acquire) == N) return false;
    all_[at % N] = one;
    put_.store(at + 1, std::memory_order_release);
    return true;
  }
  bool take(T* out) {
    const unsigned at = taken_.load(std::memory_order_relaxed);
    if (at == put_.load(std::memory_order_acquire)) return false;
    *out = all_[at % N];
    taken_.store(at + 1, std::memory_order_release);
    return true;
  }

 private:
  T all_[N];
  std::atomic<unsigned> put_{0}, taken_{0};
};

// The newest of a thing for one that looks, by one that writes: each has a copy of its own, and the third is
// exchanged for it. Neither ever waits for the other.
class Newest {
 public:
  void show(const MultiState& s) {
    all_[mine_] = s;
    mine_ = middle_.exchange(mine_ | NEW, std::memory_order_acq_rel) & 3;
  }
  const MultiState* look() {
    if (middle_.load(std::memory_order_relaxed) & NEW) seen_ = middle_.exchange(seen_, std::memory_order_acq_rel) & 3;
    return &all_[seen_];
  }

 private:
  enum { NEW = 4 };
  MultiState all_[3] = {};
  int mine_ = 0, seen_ = 1;  // the writer's, the reader's
  std::atomic<int> middle_{2};
};

struct Room {
  pthread_t thread;
  bool running = false;           // the game's: the thread is to be joined
  std::atomic<bool> over{false};  // it has nothing more to do; set before the state that says so is shown
  std::atomic<bool> connected{false};
  MultiSaid join;
  MultiServices services;
  std::string player;             // the thread's own
  double looked = 0;
  Newest newest;
  Ring<MultiSaid, SAID> said;
  Ring<MultiEvent, EVENTS> events;
};

Room* room;                           // the game's thread's; there from a join until it is forgotten
std::atomic<bool> giving_up{false}, stopping{false};
MultiSession::Server server;          // the thread's while there is one, then the game's
const MultiServices* chosen;          // multi_use's
const MultiState NOTHING = {};

// ---- the site's, and the real connection ----

struct Code {  // the last one said, for a caller in C
  std::string text;
  const char* of(std::string code) { text = std::move(code); return text.c_str(); }
} code;

const char* site_find(void* user, char* url, size_t size, int* protocol) {
  Room* r = (Room*)user;
  r->player = rooms_player();
  if (r->player.empty()) return "SIGN_IN_REQUIRED";
  RoomServer found;
  const std::string why = rooms_find("/api/v2/game/multiplay", MULTI_PROTOCOL, giving_up, &found);
  if (!why.empty()) return code.of(why);
  if (found.url.size() >= size) return "CONNECTION_LOST";  // as an address that is none
  memcpy(url, found.url.c_str(), found.url.size() + 1);
  *protocol = found.protocol;
  return "";
}

const char* site_session(void* user, int renew, char* session, size_t size) {
  Room* r = (Room*)user;
  if (r->player.empty()) r->player = rooms_player();
  std::string one;
  std::string why = rooms_session(r->player, renew != 0, giving_up, &one);
  if (why.empty() && one.size() >= size) why = "AUTH_REQUIRED";
  if (why.empty()) memcpy(session, one.c_str(), one.size() + 1);
  volatile char* at = one.empty() ? nullptr : &one[0];
  for (size_t i = 0; i < one.size(); ++i) at[i] = 0;
  return code.of(why);
}

int site_stays(void* user) {
  Room* r = (Room*)user;
  if (giving_up) return 0;
  const double now = grpc_now();
  if (r->player.empty() || now - r->looked < ACCOUNT_SEC) return 1;
  r->looked = now;
  return rooms_player() == r->player;
}

void* link_open(void*, const char* url, const char* session) { return room_link_open(url, PATH, session, SEND_MOST); }
void link_send(void*, void* link, const void* message, size_t size) { room_link_send((RoomLink*)link, message, size); }
int link_take(void*, void* link, MultiHeard* out) {
  GrpcEvent e;
  if (!room_link_take((RoomLink*)link, &e)) return 0;
  *out = {};
  out->ended = e.ended;
  if (e.ended) snprintf(out->code, sizeof out->code, "%s", e.status == GRPC_OK ? "CONNECTION_LOST" : grpc_code_of(e.status, e.detail));
  out->data = e.data;
  out->size = e.size;
  out->at = e.at;
  return 1;
}
void link_close(void*, void* link) { room_link_close((RoomLink*)link); }
double clock_now(void*) { return grpc_now(); }
void log_line(void*, const char* line) { net_log(line); }

MultiServices site_services(Room* r) {
  return {site_find, site_session, site_stays, link_open, link_send, link_take, link_close, clock_now, log_line, r, nullptr};
}

// ---- the thread ----

void* room_main(void* user) {
  Room* r = (Room*)user;
  thread_be(PRIORITY_COVERS, CORE_HELPERS);  // asks the site first, which is long work and nobody's hurry
  {
    MultiSession* session = nullptr;
    MultiState shown = {};
    shown.status = MULTI_JOINING;  // what start() has shown
    const auto show = [&] {
      if (!memcmp(&shown, &session->state(), sizeof shown)) return;
      memcpy(&shown, &session->state(), sizeof shown);  // what lies between the fields too
      r->newest.show(shown);
      r->connected = shown.connected != 0;
    };
    const auto said = [&] {
      for (MultiSaid one; r->said.take(&one);) session->say(one);
    };
    const auto tell = [&](const MultiEvent& e) {
      show();
      r->events.put(e);  // one too many is lost: the game has not looked for a long time, and it is about this moment
    };
    MultiSession one(r->services, r->join, &server, tell, said);
    session = &one;
    for (bool on = true, quick = false; on;) {
      said();
      if (stopping) one.stop();
      on = one.step();
      if (!on) {
        thread_be(PRIORITY_ROOM, CORE_HELPERS);  // whoever joins it does not wait
        r->over = true;
      }
      show();
      // On the way back it may have to ask the site again.
      if (on && quick != (one.state().status == MULTI_IN_ROOM)) thread_be((quick = !quick) ? PRIORITY_ROOM : PRIORITY_COVERS, CORE_HELPERS);
      if (on) usleep(LOOK_US);
    }
  }
  return nullptr;
}

void drop() {  // with its thread at an end, or about to be
  if (!room) return;
  if (room->running) pthread_join(room->thread, nullptr);
  delete room;
  room = nullptr;
}

int start(int target, const char* number) {
  if (room && !room->over) return 0;
  drop();
  giving_up = stopping = false;
  room = new (std::nothrow) Room;
  if (!room) return 0;
  room->join = {};
  room->join.target = target;
  snprintf(room->join.text, sizeof room->join.text, "%s", number);
  room->services = chosen ? *chosen : site_services(room);
  MultiState first = {};
  first.status = MULTI_JOINING;
  room->newest.show(first);
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);  // TLS and the JSON reader want more than the default
  room->running = pthread_create(&room->thread, &attr, room_main, room) == 0;
  pthread_attr_destroy(&attr);
  if (!room->running) return drop(), 0;
  online_at_stop(multi_stop);
  return 1;
}

int say(const MultiSaid& said) { return room && room->connected && room->said.put(said); }
int say(int kind) {
  MultiSaid said = {};
  said.kind = kind;
  return say(said);
}
int say(int kind, int number) {
  MultiSaid said = {};
  said.kind = kind;
  said.number = number;
  return say(said);
}

}  // namespace

extern "C" {

const MultiState* multi_look(void) {
  if (!room) return &NOTHING;
  if (room->running && room->over) {
    pthread_join(room->thread, nullptr);
    room->running = false;
  }
  return room->newest.look();
}

int multi_take(MultiEvent* out) { return room && room->events.take(out); }

const MultiMember* multi_find(const MultiState* s, const char* id) {
  for (int i = 0; s->has_room && id[0] && i < s->room.member_count; ++i)
    if (!strcmp(s->room.members[i].id, id)) return &s->room.members[i];
  return nullptr;
}
const MultiMember* multi_me(const MultiState* s) { return multi_find(s, s->me); }
int multi_is_host(const MultiState* s) { return s->has_room && !strcmp(s->room.host, s->me); }

int64_t multi_left_ms(const MultiState* s, double now) {
  if (!s->has_room || s->room.deadline_ms <= 0) return -1;
  const double left = (double)s->room.deadline_ms - (double)s->room.server_ms - (now - s->room_at) * 1000;
  return left > 0 ? left < 9e18 ? (int64_t)left : INT64_MAX : 0;
}

const OtpvSongEntry* multi_song(const MultiState* s, const OtpvSongEntry* listed, int count, const char** code) {
  *code = "";
  if (s->has_song) return &s->song;
  *code = s->has_room && s->room.has_song && !rooms_server_of(s->room.song.source) ? "SOURCE_UNKNOWN" : "CHART_NOT_FOUND";
  if (!s->has_room || !s->room.has_song || s->described) return nullptr;
  const OtpvSongEntry* song = rooms_listed(listed, count, s->room.song.source, s->room.song.chart);
  if (song) *code = "";
  return song;
}

int multi_signed_in(void) { return chosen && chosen->signed_in ? chosen->signed_in() : online_enabled() && online_current(nullptr); }
int multi_quick_match(void) { return start(MULTI_JOIN_QUICK, ""); }
int multi_create_private(void) { return start(MULTI_JOIN_PRIVATE, ""); }
int multi_join(const char* code) { return start(MULTI_JOIN_CODE, code); }

void multi_leave(void) {
  if (room && !room->over) giving_up = true;
}
int multi_giving_up(void) { return giving_up; }

void multi_forget(void) {
  if (room && !room->over) return;
  drop();
  server = MultiSession::Server();
}

void multi_stop(void) {
  stopping = giving_up = true;
  drop();
  server = MultiSession::Server();
}

void multi_use(const MultiServices* services) { chosen = services; }

int multi_lock_members(void) { return say(MULTI_SAY_LOCK_MEMBERS); }
int multi_open_room(void) { return say(MULTI_SAY_OPEN_ROOM); }
int multi_unpick_song(void) { return say(MULTI_SAY_UNPICK_SONG); }
int multi_returned(void) { return say(MULTI_SAY_RETURNED); }
int multi_set_ready(int ready) { return say(MULTI_SAY_SET_READY, ready != 0); }
int multi_send_stamp(int stamp) { return say(MULTI_SAY_STAMP, stamp); }

int multi_kick(const char* id) {
  MultiSaid said = {};
  said.kind = MULTI_SAY_KICK;
  snprintf(said.text, sizeof said.text, "%s", id);
  return say(said);
}

int multi_pick_song(const OtpvSongEntry* song, int course) {
  MultiSaid said = {};
  said.kind = MULTI_SAY_PICK_SONG;
  said.course = course;
  if (song) {
    snprintf(said.text, sizeof said.text, "%s", rooms_source_of(song->server));
    snprintf(said.chart, sizeof said.chart, "%s", song->online_id);
    if (!said.text[0] || !said.chart[0]) return 0;
  }
  return say(said);
}

int multi_pick_course(int course) {
  MultiSaid said = {};
  said.kind = MULTI_SAY_PICK_COURSE;
  said.course = course;
  return say(said);
}

int multi_loaded(int ok, const char* error) {
  MultiSaid said = {};
  said.kind = MULTI_SAY_LOADED;
  said.number = ok != 0;
  snprintf(said.text, sizeof said.text, "%s", error);
  return say(said);
}

int multi_send_status(const MultiPlay* play) {
  MultiSaid said = {};
  said.kind = MULTI_SAY_STATUS;
  said.play = *play;
  return say(said);
}

int multi_finish(const MultiPlay* play, int cleared) {
  MultiSaid said = {};
  said.kind = MULTI_SAY_FINISH;
  said.play = *play;
  said.number = cleared != 0;
  return say(said);
}

}  // extern "C"
