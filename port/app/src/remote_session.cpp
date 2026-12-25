#include "remote_session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

// RemoteSession.cs:60-64
const double JOIN_SEC = 20, RESUME_SEC = 5, LEAVE_SEC = 2, RETRY_SEC = 0.5, TICKET_SEC = 30;
const int AT_ONCE = 256;  // messages in a step: whoever wants to leave is heard in between

template <size_t N>
void put(char (&out)[N], const std::string& text) { snprintf(out, N, "%s", text.c_str()); }

bool same(const RemoteSetup& a, const RemoteSetup& b) {
  return a.course == b.course && a.side == b.side && a.block == b.block && !strcmp(a.hash, b.hash) && a.level == b.level && a.speed == b.speed && !a.inverse == !b.inverse &&
         !a.display == !b.display && a.random == b.random;
}

}  // namespace

// ---------------------------------------------------------------- the clock of a line

size_t RemoteWatch::work(double now, uint8_t ping[PING_MOST], bool* silent) {
  const int due = remote_pings_work(&pings, now);
  *silent = (due & REMOTE_SILENT) != 0;
  if (!(due & REMOTE_ASK)) return 0;
  PbOut o = {ping, 0, PING_MOST, 0};
  const size_t at = pb_begin(&o, REMOTE_SAY_CLOCK);
  pb_int(&o, 1, remote_clock_next_id(&clock));
  pb_end(&o, at);
  return o.size;
}

// The number of a ping or its answer, 0 for anything else.
static uint32_t ping_of(const uint8_t* message, size_t size, uint32_t kind, double* server_ms) {
  PbIn in = pb_in(message, size);
  PbField f;
  uint32_t id = 0;
  if (!pb_next(&in, &f) || f.field != kind || f.wire != 2) return 0;
  for (in = f.bytes; pb_next(&in, &f);) {
    if (f.field == 1 && f.wire == 0) id = (uint32_t)f.number;
    else if (f.field == 2 && f.wire == 1) *server_ms = pb_as_double(f.number);
  }
  return id;
}

void RemoteWatch::leaving(const uint8_t* message, size_t size, double now) {
  double none;
  if (const uint32_t id = ping_of(message, size, REMOTE_SAY_CLOCK, &none)) remote_clock_sent(&clock, id, now);
}

bool RemoteWatch::arrived(const uint8_t* message, size_t size, double now) {
  double server_ms = 0;
  remote_pings_heard(&pings);
  const uint32_t id = ping_of(message, size, REMOTE_TOLD_CLOCK, &server_ms);
  if (id) remote_clock_answered(&clock, id, server_ms, now);
  return id != 0;
}

// ---------------------------------------------------------------- the session

RemoteSession::RemoteSession(const RoomServices& services, const RemoteSaid& join, std::function<void(const RemoteEvent&)> tell, std::function<void()> last_words)
    : s_(services), join_(join), tell_(std::move(tell)), last_words_(std::move(last_words)), told_(new RemoteTold), leave_by_(INFINITY), lost_at_(NAN) {
  ticket_by_ = is_seat() ? now() + TICKET_SEC : INFINITY;
  remote_clock_make(&watch_.clock, REMOTE_TRIPS);
  watch_.stream = 0;
  state_.status = REMOTE_CONNECTING;
}

RemoteSession::~RemoteSession() {
  if (line_) s_.close(s_.user, line_);
  link_.reset();
  for (const auto& r : retired_) free(r.first);
}

void RemoteSession::retire(void* array) { retired_.emplace_back(array, ++state_.arrays); }

void RemoteSession::seen(unsigned arrays) {
  size_t kept = 0;
  for (const auto& r : retired_) {
    if ((int)(arrays - r.second) >= 0) free(r.first);
    else retired_[kept++] = r;
  }
  retired_.resize(kept);
}

void RemoteSession::event(int kind, const char* code, int seat) {
  RemoteEvent e = {};
  e.kind = kind;
  put(e.code, code);
  e.seat = seat;
  tell_(e);
}

// ---------------------------------------------------------------- what the player asks for

void RemoteSession::say(const RemoteSaid& said) {
  const bool of_play = link_ && said.round == link_->round();
  const bool of_room = state_.has_room && said.round == state_.room.round && step_ != OVER;
  const int phase = state_.room.phase;
  switch (said.kind) {
    case REMOTE_SAY_PICK_SONG:
      if (of_room && phase == REMOTE_SELECT && remote_is_chooser(&state_)) send(pick_ = said);
      break;
    case REMOTE_SAY_UNPICK_SONG:
      if (of_room && phase == REMOTE_SETUP && remote_is_chooser(&state_)) send(unpick_ = said);
      break;
    case REMOTE_SAY_SET_SETUP:
      if (of_room && phase == REMOTE_SETUP) send(setup_ = said);
      break;
    case REMOTE_SAY_AGAIN:
      if (of_room && phase == REMOTE_RESULT) send(again_ = said);
      break;
    case REMOTE_SAY_PREPARED:
      if (of_play) link_->prepared(said);
      else free((void*)said.flipped);
      break;
    case REMOTE_SAY_LOADED: if (of_play) link_->loaded(said); break;
    case REMOTE_SAY_START_ANSWER: if (of_play) link_->answer_start(said.ok != 0); break;
    case REMOTE_SAY_FINISH: if (of_play) link_->finish(said.stats, said.ms); break;
    case REMOTE_SAY_ABANDON: if (of_play) link_->leave(); break;
    default: break;
  }
  show();
}

void RemoteSession::leave() {
  if (step_ == OVER || state_.leaving) return;
  if (!line_) return close("LEFT");
  last_words_();
  state_.leaving = 1;
  leave_by_ = now() + LEAVE_SEC;
  RemoteSaid said = {};
  said.kind = REMOTE_SAY_LEAVE;
  write(said);
}

void RemoteSession::stop() {
  leave();
  if (step_ != OVER) close("LEFT");
}

// ---------------------------------------------------------------- the connection

void RemoteSession::write(const RemoteSaid& said) {
  uint8_t small[4096];
  const size_t most = remote_said_most(&said);
  std::unique_ptr<uint8_t[]> large(most > sizeof small ? new uint8_t[most] : nullptr);
  uint8_t* const message = large ? large.get() : small;
  const size_t size = remote_write(&said, message, most > sizeof small ? most : sizeof small);
  if (size) s_.send(s_.user, line_, message, size);
}

// Without a connection nothing goes, and resume() says it again.
void RemoteSession::send(const RemoteSaid& said) {
  if (step_ == ONLINE && !state_.leaving) write(said);
}

void RemoteSession::find() {
  char url[256] = "";
  const std::string code = s_.find(s_.user, url, sizeof url, &protocol_);
  if (!s_.stays(s_.user)) return leave();
  if (!code.empty()) return close(code);
  url_ = url;
  sign_in(false);
}

void RemoteSession::sign_in(bool renew) {
  renewed_ = renew;
  step_ = SIGN_IN;
}

void RemoteSession::signed_in() {
  char session[128] = "";
  const std::string code = s_.session(s_.user, renewed_, session, sizeof session);
  if (!s_.stays(s_.user)) leave();
  else if (now() > gives_up_at()) close("CONNECTION_LOST");
  else if (!code.empty() || !session[0]) lost(code.empty() ? "SIGN_IN_REQUIRED" : code);
  else open(session);
  memset(session, 0, sizeof session);
}

void RemoteSession::open(const char* session) {
  // The last line's thread is at its end, and drop() had the clock forget what it asked.
  remote_pings_make(&watch_.pings, REMOTE_PING_SEC, REMOTE_FAST_PINGS, REMOTE_SILENCE_SEC, 1, now());
  watch_.stream = 0;
  RemoteSaid join = join_;
  join.kind = REMOTE_SAY_JOIN;
  join.protocol = protocol_;
  if (joined()) {
    join.target = REMOTE_JOIN_RESUME;
    put(join.text, token_);
    if (playing()) link_->describe(&join);  // one that is over is only still looked at
  }
  step_ = JOIN;
  join_by_ = now() + (joined() || is_seat() ? RESUME_SEC : JOIN_SEC);
  line_ = s_.open(s_.user, url_.c_str(), session);
  if (!line_) return lost("CONNECTION_LOST");
  write(join);
}

void RemoteSession::drop() {
  if (line_) s_.close(s_.user, line_);
  line_ = nullptr;
  remote_clock_forget(&watch_.clock);
}

// The connection, or an attempt at one, failed. A first join is tried once more by itself, for the server may have seated
// the player whose welcome was lost and gives them that seat again; not a new private room's, which would be a second one
// while nobody knows the first one's number. A room already joined is gone back to while the server keeps the place, and
// a seat tried for while its ticket is good. A refused session is traded for a new one once.
void RemoteSession::lost(const std::string& code) {
  const bool joining = step_ == JOIN;
  drop();
  if (state_.leaving) return close("LEFT");
  if (code == "AUTH_REQUIRED" && !renewed_) return sign_in(true);
  const bool refused = code == "AUTH_REQUIRED" || code == "SIGN_IN_REQUIRED" || code == "BANNED" || code == "NOT_AVAILABLE";
  if (joining && !joined() && !is_seat() && !joined_again_ && join_.target != REMOTE_JOIN_PRIVATE && (code == "CONNECTION_LOST" || code == "TIMEOUT")) {
    log("the join was not answered (" + code + "), trying it again");
    joined_again_ = true;
    return sign_in(false);
  }
  if ((!joined() && !is_seat()) || refused) return close(code);
  log("the connection was lost: " + code);
  const bool again = joined() ? !std::isnan(lost_at_) : joined_again_;
  retry_at_ = again ? now() + RETRY_SEC : now();
  step_ = WAIT;
  // Nothing was there yet to be lost: it is still the first way in.
  if (!joined()) return (void)(joined_again_ = true);
  if (!again) lost_at_ = now();
  if (state_.status == REMOTE_RECONNECTING) return;
  state_.status = REMOTE_RECONNECTING;
  if (link_) link_->disconnected();
}

// `told`: the server closed the room itself, and has shown it on this connection.
void RemoteSession::close(const std::string& code, bool told) {
  step_ = OVER;
  drop();
  if (link_) link_->end(code == "PARTNER_LEFT", told);
  state_.status = REMOTE_OUT;
  put(state_.code, code);
  log("closed: " + code);
}

// ---------------------------------------------------------------- what the server says

void RemoteSession::take(const RoomHeard& heard) {
  if (heard.ended) return lost(heard.code);
  RemoteTold& t = *told_;
  if (!remote_read(heard.data, heard.size, &t)) return log("a message that is none"), lost("CONNECTION_LOST");
  switch (t.kind) {
    case REMOTE_TOLD_WELCOME:
      put(state_.me, t.text);
      state_.seat = t.seat;
      token_ = t.token;
      if (token_.empty()) log("a welcome without a token, or with one that is too long: a lost connection ends it");
      acknowledged_ = t.number;
      if (t.reconnect_ms > 0) reconnect_sec_ = t.reconnect_ms / 1000.0;
      break;
    case REMOTE_TOLD_ROOM: take_room(heard.at); break;
    case REMOTE_TOLD_START_PLAY: if (playing() && t.round == link_->round()) link_->started(t, heard.at); break;
    case REMOTE_TOLD_INPUTS: if (playing() && !link_->received(t, heard.at)) lost("CONNECTION_LOST"); break;
    case REMOTE_TOLD_INPUT_ACK: if (playing()) link_->acknowledged(t.match, t.number); break;
    case REMOTE_TOLD_PARTNER_FINISH: if (playing()) link_->partner_finished(t); break;
    case REMOTE_TOLD_FINISH_ACK: if (playing()) link_->finish_acknowledged(t.match); break;
    case REMOTE_TOLD_NOTICE:
      log(std::string("notice ") + t.text + ": " + t.message);
      // The only answer a pick that was turned down gets.
      if (!strcmp(t.text, "NOT_CHOOSER") || !strcmp(t.text, "SONG_UNAVAILABLE") || !strcmp(t.text, "DRAINING")) pick_ = {};
      show();
      event(REMOTE_NOTICE, t.text, t.seat);
      break;
    case REMOTE_TOLD_CLOSED:
      log(std::string("the server closed it: ") + t.text + ": " + t.message);
      close(state_.leaving ? "LEFT" : t.text, step_ == ONLINE);
      break;
    default: break;
  }
}

void RemoteSession::take_room(double at) {
  const RemoteRoom& r = told_->room;
  if (state_.has_room && r.round < state_.room.round) return;
  const bool before = state_.has_room != 0, had = remote_partner(&state_) != nullptr;
  // The room moved on: what was asked for in the phase before is answered, or came too late.
  if (!before || r.round != state_.room.round || r.phase != state_.room.phase) pick_ = unpick_ = setup_ = again_ = {};
  std::string code;
  if (song_.follow(r.has_song ? r.song.source : "", r.has_song ? r.song.chart : "", told_->chart.at, r.has_song ? (size_t)(told_->chart.end - told_->chart.at) : 0, &state_.song,
                   &code)) {
    state_.has_song = song_.has();
    state_.described = song_.described();
    if (!code.empty()) log("the room's song: " + code);
    // One the room does not describe is a listed one, whose sides are known if it was played here before.
    OtpvSongEntry listed = {};
    listed.server = r.has_song && strspn(r.song.chart, "0123456789abcdef") == 32 && !r.song.chart[32] ? rooms_server_of(r.song.source) : 0;
    put(listed.online_id, r.song.chart);
    state_.block_count = state_.described ? online_read_blocks(std::string((const char*)told_->chart.at, (size_t)(told_->chart.end - told_->chart.at)), state_.blocks)
                         : listed.server  ? online_song_blocks(&listed, state_.blocks) : 0;
  }
  state_.room = r;
  state_.room_at = at;
  state_.has_room = 1;
  ++state_.rooms;
  // The next song's choosing still has the last one's round.
  if (playing() && (r.round != link_->round() || r.phase == REMOTE_SELECT)) {
    measured_ = link_->measured();
    link_->end(false, true);
    state_.has_match = 0;
  }
  if (step_ == JOIN) {
    // Before anything newer: batches have to reach the server in their order.
    step_ = ONLINE;
    renewed_ = false;
    lost_at_ = NAN;
    if (before) resume(acknowledged_);
  }
  const bool loads = r.phase == REMOTE_LOADING && !playing() && !state_.leaving;
  if (loads) {
    link_.reset();
    link_.reset(new RemoteLink(*this, r, state_.seat, measured_));
    state_.has_match = 1;
  }
  const RemoteMember* partner = remote_partner(&state_);
  if (playing()) link_->follow(r, partner, partner ? told_->members[partner - state_.room.members] : PbIn(), at);
  state_.status = REMOTE_CONNECTED;
  const bool enters = !state_.has_met && !state_.leaving && r.member_count > 1;
  if (enters) state_.has_met = 1;
  show();
  if (enters) event(REMOTE_ENTERED);
  if (had && !partner && !state_.leaving) event(REMOTE_PARTNER_GONE);
  if (loads) event(REMOTE_LOAD);
}

// Back in the room: what the player did that the room does not show was lost, and is sent again.
void RemoteSession::resume(uint32_t acknowledged) {
  log("back in the room, round " + std::to_string(state_.room.round) + ", phase " + std::to_string(state_.room.phase));
  const RemoteMember* me = remote_me(&state_);
  if (pick_.kind) send(pick_);
  if (unpick_.kind) send(unpick_);
  if (setup_.kind && me && (!me->has_setup || !same(setup_.setup, me->setup) || !setup_.ok != !me->ready)) send(setup_);
  if (again_.kind && me && !again_.ok != !me->again) send(again_);
  if (playing()) link_->resumed(state_.room, me, acknowledged);
}

void RemoteSession::show() {
  state_.picking = state_.has_room && state_.room.phase == REMOTE_SELECT && pick_.kind;
  if (link_) link_->show(&state_.play, state_.status == REMOTE_RECONNECTING, state_.status == REMOTE_OUT);
}

void RemoteSession::hear() {
  void* const line = line_;
  RoomHeard heard = {};
  int i = 0;
  while (i < AT_ONCE && s_.take(s_.user, line, &heard)) {
    ++i;
    take(heard);
    if (line_ != line) return;
  }
  if (now() >= leave_by_) close("LEFT");
  else if (step_ == JOIN && now() >= join_by_ && i < AT_ONCE) lost("TIMEOUT");
  else if (playing()) link_->flush();
}

bool RemoteSession::step() {
  if (step_ == OVER) return false;
  if (!s_.stays(s_.user)) leave();
  if (step_ == FIND) find();
  // A join under way when the time is up may still be answered.
  if ((step_ == WAIT || step_ == SIGN_IN) && now() > gives_up_at()) close("CONNECTION_LOST");
  if (step_ == WAIT && now() >= retry_at_) sign_in(false);
  if (step_ == SIGN_IN) signed_in();
  if (step_ == JOIN || step_ == ONLINE) hear();
  show();
  return step_ != OVER;
}
