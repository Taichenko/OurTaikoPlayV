#include "multi_session.h"

#include <sys/time.h>

#include <cstdio>
#include <cstring>

namespace {

// MultiSession.cs:33-34, 280, 389
const int RECONNECT_ATTEMPTS = 3;
const double JOIN_SEC = 20, PING_SEC = 15, FIRST_RETRY_SEC = 0.5, RETRY_SEC = 2, LEAVE_SEC = 2;
// Upstream stops after three attempts, 4.5 s when each fails at once, as they do while the console has no Wi-Fi. The
// server keeps the player's place for 10 s (MultiSession.cs:264), so here there are more until that is over.
const double PLACE_KEPT_SEC = 12;
const int AT_ONCE = 64;  // messages in a step: whoever wants to leave is heard in between

template <size_t N>
void put(char (&out)[N], const std::string& text) { snprintf(out, N, "%s", text.c_str()); }

int64_t unix_ms() {
  struct timeval t;
  gettimeofday(&t, nullptr);
  return (int64_t)t.tv_sec * 1000 + t.tv_usec / 1000;
}

}  // namespace

MultiSession::MultiSession(const MultiServices& services, const MultiSaid& join, Server* server, std::function<void(const MultiEvent&)> tell,
                           std::function<void()> last_words)
    : s_(services), join_(join), server_(server), tell_(std::move(tell)), last_words_(std::move(last_words)), told_(new MultiTold) {
  state_.status = MULTI_JOINING;
}

void MultiSession::event(int kind, const char* code, const char* who, int stamp) {
  MultiEvent e = {};
  e.kind = kind;
  put(e.code, code);
  put(e.who, who);
  e.stamp = stamp;
  tell_(e);
}

void MultiSession::close() {
  if (link_) s_.close(s_.user, link_);
  link_ = nullptr;
  state_.connected = 0;
}

void MultiSession::say(const MultiSaid& said) {
  uint8_t message[MULTI_SAID_MOST];
  const size_t size = link_ ? multi_write(&said, message, sizeof message) : 0;
  if (size) s_.send(s_.user, link_, message, size);
}

// Why it is over: a room that was, or one never come to.
void MultiSession::end(const std::string& code) {
  close();
  step_ = OVER;
  log(std::string(state_.has_room ? "out of the room: " : "no room: ") + (code.empty() ? "LEFT" : code));
  state_.status = MULTI_OUT;
  put(state_.code, code == "LEFT" ? "" : code);
  state_.had_room = state_.has_room;
  state_.has_room = state_.has_song = 0;
  state_.status_count = 0;
}

void MultiSession::leave() {
  if (step_ == OVER || leaving_) return;
  leaving_ = true;
  if (!link_) return end("LEFT");
  last_words_();
  MultiSaid said = {};
  said.kind = MULTI_SAY_LEAVE;
  say(said);
  if (!state_.has_room) return end("LEFT");  // nobody waits for a room they do not want
  state_.status = MULTI_LEAVING;
  leave_by_ = now() + LEAVE_SEC;
}

void MultiSession::stop() {
  leave();
  if (step_ != OVER) end("LEFT");
}

// RejoinAsync's loop.
void MultiSession::try_again(const std::string& code) {
  if (attempt_) log("attempt " + std::to_string(attempt_) + ": " + code);
  const bool gone = attempt_ && (code == "ROOM_NOT_FOUND" || code == "ROOM_BUSY" || code == "ROOM_CLOSED" || code == "ROOM_FULL");
  const bool late = attempt_ >= RECONNECT_ATTEMPTS && now() + RETRY_SEC > lost_at_ + PLACE_KEPT_SEC;
  if (gone || late || !state_.room.code[0]) return end("CONNECTION_LOST");
  ++attempt_;
  step_ = WAIT;
  at_ = now() + (attempt_ == 1 ? FIRST_RETRY_SEC : RETRY_SEC);
  state_.status = MULTI_RECONNECTING;
}

// The stream is over, or did not come to a room.
void MultiSession::lost(const std::string& code) {
  close();
  if (leaving_) return end("LEFT");
  if (step_ == ONLINE) {
    log("the connection was lost: " + code);
    attempt_ = 0;
    lost_at_ = now();
    renewed_ = false;
    return try_again(code);
  }
  // The session may have been revoked: another one, once. Also on the way back, unlike upstream: a room outlasts one.
  if (code == "AUTH_REQUIRED" && !renewed_) {
    renew_ = renewed_ = true;
    step_ = SIGN_IN;
    return;
  }
  if (state_.has_room) try_again(code);
  else end(code);
}

void MultiSession::open(const char* session) {
  link_ = s_.open(s_.user, server_->url.c_str(), session);
  if (!link_) return lost("CONNECTION_LOST");
  state_.connected = 1;
  MultiSaid join = join_;
  if (state_.has_room) {
    join.target = MULTI_JOIN_CODE;
    put(join.text, state_.room.code);
  }
  join.kind = MULTI_SAY_JOIN;
  join.number = server_->protocol;
  say(join);
  step_ = JOIN;
  at_ = now() + JOIN_SEC;
}

// The parts of a join that wait. False when it is given up meanwhile.
bool MultiSession::connect() {
  if (step_ == FIND) {
    char url[256] = "";
    const std::string code = server_->url.empty() ? s_.find(s_.user, url, sizeof url, &server_->protocol) : "";
    if (!s_.stays(s_.user)) return false;
    if (!code.empty()) return end(code), true;
    if (url[0]) server_->url = url;
  }
  char session[128] = "";
  const std::string code = s_.session(s_.user, renew_, session, sizeof session);
  renew_ = false;
  if (!s_.stays(s_.user)) return false;
  if (!code.empty()) {
    renewed_ = false;  // the site was not to be had: the next attempt asks again
    if (state_.has_room) try_again(code);
    else end(code);
  } else {
    open(session);
  }
  memset(session, 0, sizeof session);
  return true;
}

void MultiSession::take_room(const MultiHeard& heard) {
  const MultiRoom& r = told_->room;
  std::string code;
  if (song_.follow(r.has_song ? r.song.source : "", r.has_song ? r.song.chart : "", told_->chart, r.has_song ? told_->chart_size : 0, &state_.song, &code)) {
    state_.has_song = song_.has();
    state_.described = song_.described();
    if (!code.empty()) log("the room's song: " + code);
  }
  state_.room = r;
  state_.has_room = 1;
  state_.room_at = heard.at;
  ++state_.rooms;
  if (told_->has_result && told_->result.round > 0) state_.result = told_->result, state_.has_result = 1;
}

// False once there is nothing more to hear of this stream.
bool MultiSession::take(const MultiHeard& heard) {
  if (heard.ended) return lost(heard.code), false;
  if (!multi_read(heard.data, heard.size, told_.get())) return log("a message that is none"), lost("CONNECTION_LOST"), false;
  switch (told_->kind) {
    case MULTI_TOLD_WELCOME: put(state_.me, told_->text); break;
    case MULTI_TOLD_ROOM: {
      const bool joins = step_ == JOIN;
      take_room(heard);
      if (!joins) break;
      step_ = ONLINE;
      ping_at_ = now() + PING_SEC;
      if (!leaving_) state_.status = MULTI_IN_ROOM;
      log(attempt_ ? "back in the room" : "in a room");
      if (attempt_ && !leaving_) event(MULTI_NOTICE, "RECONNECTED", "", 0);
      attempt_ = 0;
      break;
    }
    case MULTI_TOLD_START_PLAY: state_.started_round = told_->number; break;
    case MULTI_TOLD_STATUSES:
      memcpy(state_.statuses, told_->statuses, sizeof state_.statuses);
      state_.status_count = told_->status_count;
      ++state_.status_times;
      break;
    case MULTI_TOLD_STAMP: event(MULTI_STAMP, "", told_->text, told_->number); break;
    case MULTI_TOLD_NOTICE: event(MULTI_NOTICE, told_->text, "", 0); break;
    case MULTI_TOLD_CLOSED:
      // While joining it is why that did not happen; else the room is over for this player.
      if (step_ == JOIN) lost(told_->text);
      else end(told_->text);
      return false;
    default: break;
  }
  return true;
}

void MultiSession::hear() {
  MultiHeard heard = {};
  for (int i = 0; i < AT_ONCE && s_.take(s_.user, link_, &heard); ++i)
    if (!take(heard)) return;
}

bool MultiSession::step() {
  if (step_ == OVER) return false;
  if (!s_.stays(s_.user)) {
    leave();
    if (step_ == OVER) return false;
  }
  if (step_ == WAIT && now() >= at_) step_ = SIGN_IN;
  if (step_ == FIND || step_ == SIGN_IN) {
    if (!connect()) leave();
  }
  if (step_ == JOIN || step_ == ONLINE) hear();
  if (step_ == JOIN && now() >= at_ && !leaving_) lost("TIMEOUT");
  if (step_ == ONLINE && now() >= ping_at_) {
    ping_at_ = now() + PING_SEC;
    MultiSaid ping = {};
    ping.kind = MULTI_SAY_PING;
    ping.time_ms = unix_ms();
    say(ping);
  }
  if (leaving_ && step_ != OVER && now() >= leave_by_) end("LEFT");
  return step_ != OVER;
}
