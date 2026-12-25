#include "remote.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "remote_session.h"
#include "room_run.h"

namespace {

// The own drum on its way to the room's thread, which may stand still for a while when it asks the site for another
// session: as many strikes as one plays in half a minute. What does not fit comes with a later report.
struct Strike { double ms; int type, round; };
struct Progress { double ms, at; int round, count; };  // up to where the first `count` strikes of the round are all there are

struct Remote {
  using State = RemoteState;
  using Said = RemoteSaid;
  using Event = RemoteEvent;
  using Session = RemoteSession;
  struct Server {};
  struct Channel {
    Ring<Strike, 2048> strikes;
    Newest<Progress> progress;
    std::atomic<unsigned> seen{0};  // RemoteState.arrays, as the game last looked
    int round = 0, given = 0;       // the game's: so many strikes of that round are in the ring or were
    bool whole = false;             // the last report fitted in
    RemoteSaid end = {};            // the thread's: the play's end, while strikes before it are missing
    RoomLinkWatch watch = {};
  };
  static const unsigned SAID = 16, EVENTS = 16;
  static const bool KEEPS = true;

  static const char* code_of(int status, const char* detail) {  // RemoteTransport.Fail
    return status == GRPC_RESOURCE_EXHAUSTED && !strcmp(detail, "SERVER_FULL") ? "SERVER_FULL" : grpc_code_of(status, detail);
  }
  static const RoomWay* way() {
    static const RoomWay WAY = {"/api/v2/game/duo", REMOTE_PROTOCOL, "/ourtaiko.duo.v1.Duo/Connect", 512 << 10, code_of};  // RemoteTransport.cs:38
    return &WAY;
  }
  static State first() {
    State s = {};
    s.status = REMOTE_CONNECTING;
    return s;
  }
  static Session* make(const RoomServices& services, const Said& join, Server*, std::function<void(const Event&)> tell, std::function<void()> last_words) {
    return new Session(services, join, std::move(tell), std::move(last_words));
  }

  static void work(void* user, GrpcLine* line, double now) {
    RemoteWatch* w = (RemoteWatch*)user;
    uint8_t ping[RemoteWatch::PING_MOST];
    bool silent;
    const size_t size = w->work(now, ping, &silent);
    if (size && w->stream) grpc_send_here(line, w->stream, ping, size);
    if (silent) grpc_lose_here(line, "nothing heard");
  }
  static void leaving(void* user, int, const uint8_t* message, size_t size, double now) { ((RemoteWatch*)user)->leaving(message, size, now); }
  static int arrived(void* user, int stream, const uint8_t* message, size_t size, double now) {
    RemoteWatch* w = (RemoteWatch*)user;
    w->stream = stream;
    return w->arrived(message, size, now);
  }
  static const RoomLinkWatch* watch(Session& session, Channel& c) {
    c.watch = {work, leaving, arrived, &session.watch()};
    return &c.watch;
  }

  // The strikes of a round until there are `count` of them, or more where the ring fills; those of a round that is over
  // are thrown away. True once they are all there, or nobody wants them.
  static bool strikes(Session& session, Channel& c, int round, int count) {
    OnlineInput some[256];
    while (const Strike* s = c.strikes.peek()) {
      const int of = s->round, have = session.reported(of);
      const int most = c.strikes.peek(1023) ? REMOTE_MAX_INPUTS : count;
      if (have >= 0 && (of != round || have >= most)) break;
      unsigned n = 0;
      for (; n < 256 && (s = c.strikes.peek(n)) && s->round == of && (have < 0 || have + (int)n < most); ++n) some[n].ms = s->ms, some[n].type = s->type;
      if (!session.report(of, some, (int)n, NAN, 0)) return false;
      c.strikes.skip(n);
    }
    const int have = session.reported(round);
    return have < 0 || have >= count;
  }
  static void turn(Session& session, Channel& c) {
    session.seen(c.seen.load(std::memory_order_acquire));
    const Progress* p = c.progress.look();
    if (strikes(session, c, p->round, p->count) && p->round) session.report(p->round, nullptr, 0, p->ms, p->at);
    if (c.end.kind && strikes(session, c, c.end.round, c.end.count)) session.say(c.end), c.end.kind = 0;
  }
  static void say(Session& session, Channel& c, const Said& said) {
    if (said.kind == REMOTE_SAY_FINISH && !strikes(session, c, said.round, said.count)) c.end = said;
    else session.say(said);
  }
  static void drop(const Said& said) { free((void*)said.flipped); }
  static bool in_room(const State& s) { return s.status == REMOTE_CONNECTED; }
  static bool hears(const State& s) { return s.status != REMOTE_OUT; }
  // A batch goes out by the frame, a start is told once: while there is a song little may lie about here.
  static useconds_t pause_us(const State& s) { return s.has_match ? 4 * 1000 : 10 * 1000; }
};

RoomRun<Remote> run;

RemoteSaid saying(int kind, int round) {
  RemoteSaid said = {};
  said.kind = kind;
  said.round = round;
  return said;
}

int start(int target, const char* code) {
  RemoteSaid join = saying(REMOTE_SAY_JOIN, 0);
  join.target = target;
  snprintf(join.text, sizeof join.text, "%s", code);
  return run.start(join, remote_stop);
}

// What the room is told in one of its phases.
const RemoteState* in_phase(int phase) {
  const RemoteState* s = run.last();
  return run.open() && s->has_room && !s->leaving && s->room.phase == phase ? s : nullptr;
}
int say_of_play(RemoteSaid said) {
  const RemoteState* s = run.last();
  if (!run.open() || !s->play.round || s->play.over) return 0;
  said.round = s->play.round;
  return run.say(said);
}

template <size_t N>
void put(char (&out)[N], const char* text) { snprintf(out, N, "%s", text ? text : ""); }

}  // namespace

extern "C" {

const RemoteState* remote_look(void) {
  const RemoteState* s = run.look();
  if (Remote::Channel* c = run.channel()) c->seen.store(s->arrays, std::memory_order_release);
  return s;
}
int remote_take(RemoteEvent* out) { return run.take(out); }

const RemoteMember* remote_member(const RemoteState* s, int seat) {
  for (int i = 0; s->has_room && i < s->room.member_count; ++i)
    if (s->room.members[i].seat == seat) return &s->room.members[i];
  return nullptr;
}
const RemoteMember* remote_me(const RemoteState* s) { return remote_member(s, s->seat); }
const RemoteMember* remote_partner(const RemoteState* s) { return remote_member(s, 1 - s->seat); }
int remote_is_chooser(const RemoteState* s) { return s->has_room && s->room.chooser == s->seat; }
int64_t remote_left_ms(const RemoteState* s, double now) {
  return s->has_room ? rooms_left_ms(s->room.deadline_ms, s->room.server_ms, now - s->room_at) : -1;
}
const OtpvSongEntry* remote_song(const RemoteState* s, const OtpvSongEntry* listed, int count, const char** code) {
  const bool there = s->has_room && s->room.has_song;
  return rooms_song_for(s->has_song ? &s->song : nullptr, s->described, there ? s->room.song.source : "", there ? s->room.song.chart : "", listed, count, code);
}

int remote_signed_in(void) { return online_enabled() && online_current(nullptr); }
int remote_quick_match(void) { return start(REMOTE_JOIN_QUICK, ""); }
int remote_create_private(void) { return start(REMOTE_JOIN_PRIVATE, ""); }
int remote_join(const char* code) { return start(REMOTE_JOIN_CODE, code); }
void remote_leave(void) { run.leave(); }
int remote_giving_up(void) { return run.giving_up(); }
void remote_forget(void) { run.forget(); }
void remote_stop(void) { run.stop(); }
void remote_use(const RoomServices* services) { run.use(services); }

int remote_pick_song(const OtpvSongEntry* song) {
  const RemoteState* s = in_phase(REMOTE_SELECT);
  if (!s || !remote_is_chooser(s)) return 0;
  RemoteSaid said = saying(REMOTE_SAY_PICK_SONG, s->room.round);
  put(said.text, rooms_source_of(song->server));
  put(said.match, song->online_id);
  return said.text[0] && said.match[0] && run.say(said);
}

int remote_unpick_song(void) {
  const RemoteState* s = in_phase(REMOTE_SETUP);
  return s && remote_is_chooser(s) && run.say(saying(REMOTE_SAY_UNPICK_SONG, s->room.round));
}

int remote_setup_for(const RemoteState* s, const OnlineBlock* blocks, int count, int course, int speed, int inverse, int display, int random, RemoteSetup* out) {
  const OnlineBlock* b = online_seat_block(blocks, count, course, s->seat, remote_partner(s) != nullptr);
  if (!b) return 0;
  memset(out, 0, sizeof *out);
  out->course = b->course;
  out->side = b->side;
  out->block = b->id;
  put(out->hash, b->hash);
  out->level = b->level;
  out->speed = speed;
  out->inverse = inverse != 0;
  out->display = display != 0;
  out->random = random;
  return 1;
}

int remote_set_setup(const RemoteSetup* setup, int ready) {
  const RemoteState* s = in_phase(REMOTE_SETUP);
  if (!s) return 0;
  RemoteSaid said = saying(REMOTE_SAY_SET_SETUP, s->room.round);
  said.setup = *setup;
  said.ok = ready != 0;
  return run.say(said);
}

int remote_again(int ready) {
  const RemoteState* s = in_phase(REMOTE_RESULT);
  if (!s) return 0;
  RemoteSaid said = saying(REMOTE_SAY_AGAIN, s->room.round);
  said.ok = ready != 0;
  return run.say(said);
}

// ---- the play ----

int remote_prepared(const char* audio_hash, const int* flipped, int count) {
  RemoteSaid said = saying(REMOTE_SAY_PREPARED, 0);
  said.ok = 1;
  put(said.hash[0], audio_hash);
  if (count > 0) {
    int* own = (int*)malloc(sizeof *own * (size_t)count);  // the thread's from here on
    if (!own) return 0;
    memcpy(own, flipped, sizeof *own * (size_t)count);
    said.flipped = own;
    said.count = count;
  }
  if (say_of_play(said)) return 1;
  Remote::drop(said);
  return 0;
}

int remote_loaded(const char* digest_1p, const char* digest_2p, double lead_sec) {
  RemoteSaid said = saying(REMOTE_SAY_LOADED, 0);
  said.ok = 1;
  put(said.hash[0], digest_1p);
  put(said.hash[1], digest_2p);
  said.lead_ms = remote_lead_ms(lead_sec);
  return say_of_play(said);
}

int remote_load_failed(const char* code) {
  RemoteSaid said = saying(REMOTE_SAY_PREPARED, 0);
  put(said.text, code);
  return say_of_play(said);
}

int remote_in_time(const RemoteState* s, double now, double lead_sec) { return s->play.has_start && remote_zero_in_time(s->play.zero_at, now, lead_sec); }
double remote_song_ms(const RemoteState* s, double now, double offset_ms) { return remote_zero_song_ms(s->play.zero_at, now, offset_ms); }

int remote_answer_start(int ok) {
  RemoteSaid said = saying(REMOTE_SAY_START_ANSWER, 0);
  said.ok = ok != 0;
  return run.last()->play.has_start && say_of_play(said);
}

void remote_report(const OnlineInput* inputs, int count, double progress_ms) {
  const RemoteState* s = run.last();
  Remote::Channel* c = run.channel();
  if (!run.open() || !s->play.round || s->play.over) return;
  if (c->round != s->play.round) c->round = s->play.round, c->given = 0;
  if (count > REMOTE_MAX_INPUTS) count = REMOTE_MAX_INPUTS;
  while (c->given < count && c->strikes.put({inputs[c->given].ms, inputs[c->given].type, c->round})) ++c->given;
  c->whole = c->given >= count;
  if (c->whole) c->progress.show({progress_ms, grpc_now(), c->round, c->given});
}

int remote_finish(const RemoteStats* stats, double final_ms) {
  const Remote::Channel* c = run.channel();
  RemoteSaid said = saying(REMOTE_SAY_FINISH, 0);
  if (!c) return 0;
  said.stats = *stats;
  said.ms = final_ms;
  if (c->round == run.last()->play.round) {
    if (!c->whole) return 0;
    said.count = c->given;
  }
  return say_of_play(said);
}

int remote_leave_play(void) { return say_of_play(saying(REMOTE_SAY_ABANDON, 0)); }

int remote_follow(const RemoteState* s, int round, RemotePlayout* p, double now) {
  static const RemoteInputs NONE = {nullptr, 0, 0, 0, -INFINITY, 0, 0, 0, nullptr, 0};
  const bool there = round && s->play.round == round;
  p->of = there ? &s->play.partner : &NONE;
  if (there && s->play.has_start) remote_playout_follow(p, s->play.delay_sec, now - s->play.zero_at);
  return there;
}

}  // extern "C"
