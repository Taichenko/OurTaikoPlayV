#include "remote_link.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

template <size_t N>
void put(char (&out)[N], const char* text) { snprintf(out, N, "%s", text); }

RemoteSaid saying(int kind, int round) {
  RemoteSaid said = {};
  said.kind = kind;
  said.round = round;
  return said;
}

}  // namespace

RemoteLink::RemoteLink(RemoteLinkHost& host, const RemoteRoom& room, int seat, const std::vector<double>& measured)
    : host_(host), round_(room.round), seat_(seat) {
  shown_.round = room.round;
  shown_.seat = seat;
  shown_.stage_seed = room.stage_seed;
  for (int i = 0; i < room.member_count; ++i) {
    const RemoteMember& m = room.members[i];
    RemoteSeat& s = shown_.seats[m.seat];
    s.there = 1;
    put(s.name, m.name);
    s.setup = m.setup;
  }
  alone_ = !shown_.seats[1 - seat].there;
  whole_ = remote_timing_make(&timing_, measured.data(), (int)measured.size()) != 0;
  if (!whole_) give_up("OUT_OF_MEMORY");
}

RemoteLink::~RemoteLink() {
  // These a state of the game's may still have.
  if (timing_.partner.inputs) host_.retire(timing_.partner.inputs);
  timing_.partner.inputs = nullptr;
  if (flipped_) host_.retire(flipped_);
  free((void*)prepared_.flipped);
  remote_timing_free(&timing_);
}

std::vector<double> RemoteLink::measured() const {
  std::vector<double> out(REMOTE_CARRIED);
  out.resize((size_t)remote_delay_measured(&timing_.delay, out.data()));
  return out;
}

std::string RemoteLink::delay_told() {
  char out[320];
  remote_delay_told(&timing_.delay, out, sizeof out);
  return out;
}

void RemoteLink::show(RemoteRound* out, bool reconnecting, bool closed) {
  if (!shown_yet_) memcpy(out, &shown_, sizeof *out);
  shown_yet_ = true;
  out->over = over_;
  out->flipped_known = flipped_known_;
  out->flipped_count = flipped_count_;
  out->flipped = flipped_;
  out->has_start = match_[0] != 0;
  out->zero_at = match_[0] ? timing_.zero_at : 0;
  out->agreed = agreed_;
  // From the own yes to the start on. When the connection is lost for good before the partner's yes is seen, nobody here
  // can know whether the match came about, and the play of it goes on: its score names the match.
  put(out->match, agreed_ || (answer_.kind && answer_.ok && !voided_) ? match_ : "");
  out->abandoned = abandoned_;
  out->voided = voided_;
  out->line = reconnecting ? REMOTE_LINE_AWAY : closed && !partner_left_ ? REMOTE_LINE_LOST : REMOTE_LINE_UP;
  out->partner_state = partner_finished_ ? REMOTE_PARTNER_FINISHED : partner_left_ ? REMOTE_PARTNER_LEFT : partner_away_ ? REMOTE_PARTNER_AWAY : REMOTE_PARTNER_PLAYING;
  out->partner = timing_.partner;
  out->partner.waiting = nullptr;  // this thread's own
  out->delay_sec = remote_timing_delay_sec(&timing_, host_.now());
  out->has_stats = partner_finished_;
  out->stats = partner_stats_;
  out->finish_known = timing_.own.finish_known;
}

// ---------------------------------------------------------------- the play's side

void RemoteLink::prepared(const RemoteSaid& said) {
  if (!said.ok || over_ || prepared_.kind) {
    free((void*)said.flipped);
    if (!said.ok) give_up(said.text);
    return;
  }
  prepared_ = said;
  host_.send(prepared_);
}

void RemoteLink::loaded(const RemoteSaid& said) {
  if (over_ || loaded_.kind) return;
  loaded_ = said;
  flush();
}

// Says that this console will not play the round, at whatever step of the loading it is: having loaded is taken back too
// while no start has come, and one that comes then is answered with no (started).
void RemoteLink::give_up(const char* error) {
  if (over_ || agreed_) return;
  given_up_ = true;
  if (match_[0]) {
    answer_start(false);
  } else if (!prepared_.kind) {
    prepared_ = saying(REMOTE_SAY_PREPARED, round_);
    put(prepared_.text, error);
    host_.send(prepared_);
  } else if (prepared_.ok && (!loaded_sent_ || loaded_.ok)) {
    loaded_sent_ = true;
    loaded_ = saying(REMOTE_SAY_LOADED, round_);
    put(loaded_.text, error);
    host_.send(loaded_);
  }
}

void RemoteLink::answer_start(bool ok) {
  if (over_ || !match_[0] || answer_.kind) return;
  answer_ = saying(REMOTE_SAY_START_ANSWER, round_);
  put(answer_.match, match_);
  answer_.ok = ok;
  host_.send(answer_);
}

bool RemoteLink::report(const OnlineInput* more, int count, double progress_ms, double at) {
  return remote_own_more(&timing_.own, more, count, progress_ms, at) != 0;
}

void RemoteLink::finish(const RemoteStats& stats, double final_ms) {
  if (timing_.own.left || timing_.own.ended) return;
  stats_ = stats;
  remote_own_finish(&timing_.own, final_ms);
  host_.log((agreed_ ? "played to the end: " : "played a match that was never agreed: ") + delay_told());
  flush();
}

void RemoteLink::leave() {
  if (timing_.own.left || timing_.own.ended) return;
  if (!agreed_) give_up("LEFT"), abandoned_ = true;
  remote_own_leave(&timing_.own);
  host_.log((agreed_ ? "left the play: " : "left before the start: ") + delay_told());
  send_leave();
}

void RemoteLink::send_leave() {
  if (!timing_.own.left || !agreed_ || over_) return;
  RemoteSaid said = saying(REMOTE_SAY_ABANDON, round_);
  put(said.match, match_);
  host_.send(said);
}

// ---------------------------------------------------------------- the session's side

void RemoteLink::send_batch(const RemoteBatch& batch) {
  RemoteSaid said = saying(REMOTE_SAY_INPUTS, round_);
  put(said.match, match_);
  said.number = batch.number;
  said.inputs = batch.inputs;
  said.count = batch.count;
  said.ms = batch.progress_ms;
  host_.send(said);
}

void RemoteLink::flush() {
  if (over_ || !host_.online()) return;
  // The start is given in the server's time, which means nothing here before the clock is measured.
  if (loaded_.kind && !loaded_sent_ && remote_clock_ready(&host_.clock())) loaded_sent_ = true, host_.send(loaded_);
  if (!agreed_ || !whole_) return;
  const double now = host_.now();
  for (RemoteBatch batch; remote_own_batch(&timing_.own, now, &batch);) send_batch(batch);
  if (!remote_own_finish_due(&timing_.own, now)) return;
  RemoteSaid said = saying(REMOTE_SAY_FINISH, round_);
  put(said.match, match_);
  said.number = timing_.own.last_batch;
  said.ms = timing_.own.final_ms;
  said.stats = stats_;
  host_.send(said);
}

// The room's newest snapshot, of this round. `partner`: NULL once they are out of the room, and in a play without one;
// `message` is what it was read from.
void RemoteLink::follow(const RemoteRoom& room, const RemoteMember* partner, PbIn message, double at) {
  if (!agreed_ && is_match(room.match) && (room.phase == REMOTE_PLAYING || room.phase == REMOTE_RESULT)) {
    agreed_ = true;
    remote_timing_agreed(&timing_, &host_.clock(), at);
    host_.log("the start is agreed as " + std::to_string(seat_ + 1) + "P, song time 0 in " + std::to_string((int)std::lround((timing_.zero_at - host_.now()) * 1000)) + " ms, " +
              delay_told());
    // Left between the answer and the agreement: the server only now has a play to leave.
    send_leave();
  }
  if (!alone_) {
    if (!partner) {
      partner_left_ = true;
    } else {
      partner_away_ = !partner->connected;
      remote_timing_partner_up(&timing_, partner->connected, at);
      partner_left_ = partner->left_play != 0;
      if (!flipped_known_ && partner->prepared) {
        const int count = remote_flipped(message, nullptr, 0);
        flipped_ = count ? (int*)malloc(sizeof(int) * (size_t)count) : nullptr;
        if (count && !flipped_) {
          give_up("OUT_OF_MEMORY");
        } else {
          flipped_count_ = count;
          remote_flipped(message, flipped_, count);
        }
        flipped_known_ = flipped_ || !count;
      }
    }
  }
  flush();
}

void RemoteLink::started(const RemoteTold& start, double at) {
  if (match_[0]) return;
  put(match_, start.match);
  // Once: the clock goes on being measured, the start is not moved after the play has been told.
  remote_timing_start(&timing_, &host_.clock(), start.ms, at);
  if (given_up_) answer_start(false);
}

void RemoteLink::disconnected() { remote_timing_line_lost(&timing_); }  // the first snapshot after it says that it is back

bool RemoteLink::received(const RemoteTold& batch, double at) {
  if (!is_match(batch.match)) return true;
  RemoteInputs& in = timing_.partner;
  int taken = REMOTE_NOT_A_BATCH;
  if (batch.time_count == batch.type_count && batch.time_count <= REMOTE_BATCH_INPUTS) {
    // The game reads this array meanwhile: a larger one takes its place, which it finds in the next state.
    const int needed = in.count + in.waiting_inputs + batch.time_count;
    if (needed > in.room) {
      int room = in.room ? in.room : REMOTE_ROOM;
      while (room < needed) room *= 2;
      OnlineInput* larger = (OnlineInput*)malloc(sizeof *larger * (size_t)room);
      if (!larger) return false;
      if (in.count) memcpy(larger, in.inputs, sizeof *larger * (size_t)in.count);
      if (in.inputs) host_.retire(in.inputs);
      in.inputs = larger;
      in.room = room;
    }
    taken = remote_timing_batch(&timing_, batch.number, batch.times_ms, batch.types, batch.time_count, batch.ms, at);
  }
  if (taken == REMOTE_NOT_A_BATCH) host_.log("batch " + std::to_string(batch.number) + " is not one");
  return taken != REMOTE_NO_MEMORY;
}

void RemoteLink::acknowledged(const char* match, uint32_t batch) {
  if (is_match(match)) remote_own_acknowledged(&timing_.own, batch);
}

void RemoteLink::partner_finished(const RemoteTold& finish) {
  if (!is_match(finish.match) || partner_finished_) return;
  partner_finished_ = true;
  remote_inputs_end(&timing_.partner, finish.number, finish.ms);
  partner_stats_ = finish.stats;
}

void RemoteLink::finish_acknowledged(const char* match) {
  if (is_match(match)) remote_own_finish_acknowledged(&timing_.own);
}

void RemoteLink::describe(RemoteSaid* resume) const {
  put(resume->match, match_);
  resume->number = match_[0] ? timing_.partner.last_batch : 0;
}

// Back in the room: what the server does not have is sent again, in order. The first snapshot after the join says which
// of the loading's messages were lost with the old connection.
void RemoteLink::resumed(const RemoteRoom& room, const RemoteMember* me, uint32_t acknowledged) {
  if (over_ || !me) return;
  if (room.phase == REMOTE_LOADING) {
    if (prepared_.kind && !me->prepared) host_.send(prepared_);
    // A no is said again always: the room does not show whether it had one.
    if (loaded_sent_ && (!me->loaded || !loaded_.ok)) host_.send(loaded_);
  }
  if (room.phase == REMOTE_STARTING && is_match(room.match) && answer_.kind) host_.send(answer_);
  if (!is_match(room.match)) return;
  if (timing_.own.left) {
    if (!me->left_play) send_leave();
    return;
  }
  remote_own_resumed(&timing_.own, acknowledged);
  RemoteBatch batch;
  for (int i = 0; remote_own_again(&timing_.own, i, &batch); ++i) send_batch(batch);
}

// `partner_gone`: it ended because the partner left. `told`: the server said so itself, with everything before it seen: a
// start not agreed by then never will be.
void RemoteLink::end(bool partner_gone, bool told) {
  if (over_) return;
  over_ = true;
  voided_ = told && !agreed_;
  if (!agreed_) abandoned_ = true;
  if (partner_gone) partner_left_ = true;
  partner_away_ = false;  // nothing more will be heard of a partner who was cut off
}
