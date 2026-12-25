#include "multi.h"

#include <cstdio>
#include <cstring>

#include "multi_session.h"
#include "online.h"
#include "room_run.h"

namespace {

struct Multi {
  using State = MultiState;
  using Said = MultiSaid;
  using Event = MultiEvent;
  using Session = MultiSession;
  using Server = MultiSession::Server;
  struct Channel {};
  static const unsigned SAID = 32, EVENTS = 32;
  static const bool KEEPS = false;

  static const RoomWay* way() {
    static const RoomWay WAY = {"/api/v2/game/multiplay", MULTI_PROTOCOL, "/ourtaiko.multiplay.v1.MultiEnso/Connect", 64 << 10, grpc_code_of};  // MultiTransport.cs:49
    return &WAY;
  }
  static State first() {
    State s = {};
    s.status = MULTI_JOINING;
    return s;
  }
  static Session* make(const RoomServices& services, const Said& join, Server* server, std::function<void(const Event&)> tell, std::function<void()> last_words) {
    return new Session(services, join, server, std::move(tell), std::move(last_words));
  }
  static const RoomLinkWatch* watch(Session&, Channel&) { return nullptr; }
  static void say(Session& session, Channel&, const Said& said) { session.say(said); }
  static void turn(Session&, Channel&) {}
  static void drop(const Said&) {}
  static bool in_room(const State& s) { return s.status == MULTI_IN_ROOM; }
  static bool hears(const State& s) { return s.connected != 0; }
  static useconds_t pause_us(const State&) { return 10 * 1000; }
};

RoomRun<Multi> run;

int start(int target, const char* number) {
  MultiSaid join = {};
  join.target = target;
  snprintf(join.text, sizeof join.text, "%s", number);
  return run.start(join, multi_stop);
}

int say(const MultiSaid& said) { return run.say(said); }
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

const MultiState* multi_look(void) { return run.look(); }
int multi_take(MultiEvent* out) { return run.take(out); }

const MultiMember* multi_find(const MultiState* s, const char* id) {
  for (int i = 0; s->has_room && id[0] && i < s->room.member_count; ++i)
    if (!strcmp(s->room.members[i].id, id)) return &s->room.members[i];
  return nullptr;
}
const MultiMember* multi_me(const MultiState* s) { return multi_find(s, s->me); }
int multi_is_host(const MultiState* s) { return s->has_room && !strcmp(s->room.host, s->me); }

int64_t multi_left_ms(const MultiState* s, double now) {
  return s->has_room ? rooms_left_ms(s->room.deadline_ms, s->room.server_ms, now - s->room_at) : -1;
}

const OtpvSongEntry* multi_song(const MultiState* s, const OtpvSongEntry* listed, int count, const char** code) {
  const bool there = s->has_room && s->room.has_song;
  return rooms_song_for(s->has_song ? &s->song : nullptr, s->described, there ? s->room.song.source : "", there ? s->room.song.chart : "", listed, count, code);
}

int multi_signed_in(void) { return online_enabled() && online_current(nullptr); }
int multi_quick_match(void) { return start(MULTI_JOIN_QUICK, ""); }
int multi_create_private(void) { return start(MULTI_JOIN_PRIVATE, ""); }
int multi_join(const char* code) { return start(MULTI_JOIN_CODE, code); }

void multi_leave(void) { run.leave(); }
int multi_giving_up(void) { return run.giving_up(); }
void multi_forget(void) { run.forget(); }
void multi_stop(void) { run.stop(); }
void multi_use(const MultiServices* services) { run.use(services); }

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
