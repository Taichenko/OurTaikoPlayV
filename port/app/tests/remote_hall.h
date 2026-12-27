// Two sessions of remote two-player play (remote_session.cpp) in one room, for remote_session_test: a server that does
// what duo.proto says, lines with a delay that break, and two players who play whole songs, each of whom finds the
// other's drum through a RemotePlayout. One clock of its own; everything follows from the seed.
#ifndef REMOTE_HALL_H
#define REMOTE_HALL_H

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../src/remote_session.h"
#include "remote_rooms.h"

struct HallResult {
  int checks = 0, rounds = 0, cuts = 0, voided = 0, resent = 0;
  std::string wrong;  // the first thing that was
};

struct HallChance {
  uint64_t seed;
  double operator()() { return seed = seed * 6364136223846793005ull + 1442695040888963407ull, (double)(seed >> 33) / 2147483648.0; }
  double in(double least, double most) { return least + (most - least) * (*this)(); }
  int below(int n) { return (int)((*this)() * n); }
};

struct HallLine {
  std::deque<std::pair<Bytes, double>> up, down;  // and when it is there
  bool cut = false, shut = false, known = false;  // cut: nothing goes through; known: the server has heard of it
  int seat = -1;
  double delay = 0;
};

class Hall {
 public:
  explicit Hall(unsigned seed) : chance_{seed * 2654435761ull + 11} {
    for (int i = 0; i < 2; ++i) games_[i].hall = this, games_[i].index = i, seats_[i].id = i ? "ka" : "don";
  }

  HallResult play() {
    open(0, REMOTE_JOIN_PRIVATE, "");
    const double most = now_ + 900;
    bool second = false;
    next_cut_ = now_ + chance_.in(1, 12);
    while (result_.wrong.empty() && !(games_[0].songs == 2 && games_[1].songs == 2)) {
      now_ += chance_.in(0.004, 0.02);
      if (now_ > most) { wrong("it does not come to its end, phase " + std::to_string(phase_) + ", round " + std::to_string(round_)); break; }
      if (!second && games_[0].state.has_room) second = true, open(1, REMOTE_JOIN_CODE, "48213");
      if (second && now_ > next_cut_) {
        next_cut_ = now_ + chance_.in(2, 25);
        cut(chance_.below(2));
      }
      serve();
      for (Game& g : games_)
        if (g.session) frame(g);
    }
    // And both go.
    for (Game& g : games_) {
      if (!g.session || !result_.wrong.empty()) continue;
      g.session->leave();
      for (int i = 0; i < 1000 && g.session->step(); ++i) now_ += 0.01, serve();
      check(g.session->state().status == REMOTE_OUT, "a session does not end");
    }
    result_.rounds = games_[0].songs + games_[1].songs;
    result_.rounds /= 2;
    for (Game& g : games_) g.session.reset();
    return result_;
  }

 private:
  // ---------------------------------------------------------------- the server
  struct Seat {
    std::string id, token, audio, one, two;
    HallLine* line = nullptr;
    bool there = false, ready = false, prepared = false, loaded = false, finished = false, left = false, again = false, answered = false, noticed = false;
    double away_since = 0;
    int lead_ms = 0;
    Bytes setup, stats;
    std::vector<int> flipped;
    std::vector<Bytes> batches;  // as they are passed on
    double final_ms = 0;
    uint32_t last = 0;
    Bytes held;  // a batch that the next one overtakes
  };

  void down(Seat& s, const Bytes& m) {
    if (!s.line || s.line->cut) return;
    s.line->down.emplace_back(m, std::max(now_ + s.line->delay * chance_.in(0.7, 1.5), s.line->down.empty() ? 0 : s.line->down.back().second));
  }
  void tell(Seat& s, const Bytes& m) {
    if (!s.held.empty()) down(s, s.held), s.held.clear();
    down(s, m);
  }
  void pass_on(Seat& to, const Bytes& batch) {
    const bool was_held = !to.held.empty();
    if (!was_held && chance_() < 0.05) return (void)(to.held = batch);
    down(to, batch);
    if (was_held) down(to, to.held), to.held.clear();
    if (chance_() < 0.05) down(to, batch);
  }

  Bytes room() {
    DuoRoom r;
    r.phase = phase_, r.round = round_, r.chooser = chooser_ + 1, r.completed = completed_, r.match = phase_ >= REMOTE_STARTING ? match_ : "";
    r.stage_seed = phase_ >= REMOTE_LOADING ? 1000 + round_ : 0;
    if (phase_ >= REMOTE_SETUP) r.source = "fanmade", r.chart = "chart";
    r.members.clear();
    for (int i = 0; i < 2; ++i) {
      const Seat& s = seats_[i];
      if (!s.there) continue;
      DuoMember m;
      m.seat = i + 1, m.id = s.id, m.name = s.id, m.connected = s.line != nullptr, m.ready = s.ready, m.prepared = s.prepared, m.loaded = s.loaded, m.finished = s.finished;
      m.left_play = s.left, m.again = s.again, m.setup = s.setup, m.has_setup = !s.setup.empty(), m.flipped = s.flipped;
      r.members.push_back(m);
    }
    return r.bytes();
  }
  void show() {
    const Bytes r = room();
    for (Seat& s : seats_) tell(s, r);
  }
  void back_to_setup(const char* code, int seat) {
    ++round_, phase_ = REMOTE_SETUP, match_.clear();
    result_.voided += !strcmp(code, "START_VOIDED");
    for (Seat& s : seats_) s.ready = false, tell(s, duo_notice(code, seat + 1));
    clear();
    show();
  }
  void clear() {
    for (Seat& s : seats_) s.prepared = s.loaded = s.finished = s.left = s.again = s.answered = false, s.flipped.clear(), s.batches.clear(), s.last = 0, s.held.clear();
  }

  void join(HallLine* line, const Fields& j) {
    int seat = -1;
    uint32_t held = 0, have = 0;
    bool same_match = false;
    if (j.has(2)) seat = 0;
    if (j.has(3)) seat = 1;
    if (j.has(4)) {
      const Fields r = j.part(4);
      for (int i = 0; i < 2; ++i)
        if (seats_[i].there && seats_[i].token == r.text(1)) seat = i;
      if (seat < 0) return closed(line, "RESUME_REFUSED");
      same_match = !match_.empty() && r.text(2) == match_;
      have = (uint32_t)r.whole(3);
    }
    Seat& s = seats_[seat];
    if (s.line && s.line != line) s.line->seat = -1, closed(s.line, "REPLACED");
    s.line = line, s.there = true, s.token = "token-" + std::to_string(seat), s.held.clear();
    line->seat = seat, line->known = true;
    if (same_match) held = (uint32_t)s.batches.size();
    down(s, duo_welcome(seat + 1, s.token, held, s.id));
    if (phase_ == REMOTE_STARTING) down(s, duo_start(round_, match_, start_ms_));
    if (phase_ >= REMOTE_PLAYING) {
      const Seat& other = seats_[1 - seat];
      if (!same_match) down(s, duo_start(round_, match_, start_ms_)), have = 0;
      for (size_t i = have; i < other.batches.size(); ++i) down(s, other.batches[i]);
      if (other.finished) down(s, duo_partner_finish(match_, other.last, other.final_ms, other.stats));
    }
    if (phase_ == REMOTE_WAITING_ROOM && seat == 1) phase_ = REMOTE_SELECT;
    show();
  }
  void closed(HallLine* line, const char* code) {
    if (!line->cut) line->down.emplace_back(duo_closed(code), now_ + line->delay);
  }

  void heard(HallLine* line, const Bytes& m) {
    const int kind = kind_of(m);
    const Fields f = Fields(m).part((uint32_t)kind);
    if (kind == REMOTE_SAY_JOIN) return join(line, f);
    if (line->seat < 0 || seats_[line->seat].line != line) return;
    const int seat = line->seat;
    Seat &s = seats_[seat], &other = seats_[1 - seat];
    const bool of_round = f.whole(1) == round_, of_match = !match_.empty() && f.text(1) == match_;
    switch (kind) {
      case REMOTE_SAY_CLOCK: return down(s, duo_pong((uint32_t)f.whole(1), now_ * 1000 + AHEAD_MS));
      case REMOTE_SAY_LEAVE:
        closed(line, "LEFT");
        s.there = false, s.line = nullptr;
        if (other.there && other.line) closed(other.line, "PARTNER_LEFT"), other.line = nullptr;
        return;
      case REMOTE_SAY_PICK_SONG:
        if (phase_ != REMOTE_SELECT || seat != chooser_ || !of_round) return;
        ++round_, phase_ = REMOTE_SETUP;
        clear();
        return show();
      case REMOTE_SAY_SET_SETUP:
        if (phase_ != REMOTE_SETUP || !of_round) return;
        s.setup = f.text(2), s.ready = f.whole(3) != 0;
        if (s.ready && other.ready) phase_ = REMOTE_LOADING, clear();
        return show();
      case REMOTE_SAY_PREPARED:
        if (phase_ != REMOTE_LOADING || !of_round) return;
        check(!s.prepared, "prepared twice");
        if (!f.whole(2)) return back_to_setup("LOAD_FAILED", seat);
        s.prepared = true, s.audio = f.text(4);
        {
          const Bytes flipped = f.text(5);
          PbIn in = pb_in(flipped.data(), flipped.size());
          s.flipped.clear();
          while (in.at < in.end) s.flipped.push_back((int)pb_varint_of(&in));
        }
        if (other.prepared && other.audio != s.audio) return back_to_setup("AUDIO_MISMATCH", -1);
        return show();
      case REMOTE_SAY_LOADED:
        if (phase_ != REMOTE_LOADING || !of_round) return;
        check(s.prepared && other.prepared, "loaded before both were prepared");
        if (!f.whole(2)) return back_to_setup("LOAD_FAILED", seat);
        s.loaded = true, s.one = f.text(4), s.two = f.text(5), s.lead_ms = (int)f.whole(6);
        if (!other.loaded) return show();
        if (s.one != other.one || s.two != other.two) return back_to_setup("CHART_MISMATCH", -1);
        phase_ = REMOTE_STARTING, answer_by_ = now_ + 3;
        match_ = std::string(24, 'a') + std::to_string(10000000 + ++matches_);
        start_ms_ = (now_ + std::max(3.5, std::max(s.lead_ms, other.lead_ms) / 1000.0)) * 1000 + AHEAD_MS;
        for (Seat& each : seats_) tell(each, duo_start(round_, match_, start_ms_));
        return show();
      case REMOTE_SAY_START_ANSWER:
        if (phase_ != REMOTE_STARTING || !of_round || f.text(2) != match_) return;
        if (!f.whole(3)) return back_to_setup("START_VOIDED", seat);
        s.answered = true;
        if (other.answered) phase_ = REMOTE_PLAYING, show();
        return;
      case REMOTE_SAY_INPUTS: {
        if (!of_match || phase_ < REMOTE_PLAYING) return;
        const uint32_t number = (uint32_t)f.whole(2);
        if (number == s.batches.size() + 1) {
          check(!s.finished, "a batch after the end");
          s.batches.push_back(field(4, *f.data));
          pass_on(other, s.batches.back());
        }
        return tell(s, duo_ack(match_, (uint32_t)s.batches.size()));
      }
      case REMOTE_SAY_FINISH:
        if (!of_match || f.whole(2) > (int64_t)s.batches.size()) return;
        tell(s, duo_finish_ack(match_));
        if (s.finished) return;
        s.finished = true, s.last = (uint32_t)f.whole(2), s.final_ms = f.real(3), s.stats = f.text(4);
        tell(other, duo_partner_finish(match_, s.last, s.final_ms, s.stats));
        return over();
      case REMOTE_SAY_ABANDON:
        if (!of_match || phase_ != REMOTE_PLAYING) return;
        s.left = true;
        return over();
      case REMOTE_SAY_AGAIN:
        if (phase_ != REMOTE_RESULT || !of_round) return;
        s.again = f.whole(2) != 0;
        if (s.again && other.again) phase_ = REMOTE_SELECT, chooser_ = 1 - chooser_, match_.clear(), clear();
        return show();
      default: return wrong("the server heard a kind " + std::to_string(kind));
    }
  }
  void over() {
    if (phase_ == REMOTE_PLAYING && (seats_[0].finished || seats_[0].left) && (seats_[1].finished || seats_[1].left)) phase_ = REMOTE_RESULT, ++completed_;
    show();
  }

  void serve() {
    for (const auto& line : lines_) {
      while (!line->up.empty() && line->up.front().second <= now_) {
        const Bytes m = line->up.front().first;
        line->up.pop_front();
        if (!line->cut) heard(line.get(), m);
      }
    }
    for (Seat& s : seats_)
      if (s.line && s.line->cut && s.line->known && now_ >= s.away_since) s.line = nullptr, show();
    if (phase_ == REMOTE_STARTING && now_ >= answer_by_) back_to_setup("START_VOIDED", -1);
  }

  // ---------------------------------------------------------------- the lines
  void cut(int i) {
    HallLine* line = games_[i].line;
    if (!line || line->cut) return;
    line->cut = true;
    line->up.clear(), line->down.clear();  // what was under way in both directions
    if (line->seat >= 0) seats_[line->seat].away_since = now_ + (chance_() < 0.5 ? 0 : 60);  // or the server does not notice
    games_[i].blocked_until = now_ + (chance_() < 0.4 ? 0 : chance_.in(0, 5));
    ++result_.cuts;
  }

  // ---------------------------------------------------------------- the players
  struct Game {
    Hall* hall = nullptr;
    int index = 0;
    std::unique_ptr<RemoteSession> session;
    HallLine* line = nullptr;
    double blocked_until = 0;
    Bytes taken;
    RemoteState state = {};  // as the game has it from remote_look
    int songs = 0;
    // the song
    int round = 0, set_up_round = 0, again_round = 0;
    double ready_at = 0;
    bool prepared = false, loaded = false, answered = false, finished = false, done = false;
    std::vector<OnlineInput> drum;
    double final_ms = 0;
    std::vector<int> flipped;
    int struck = 0;
    std::map<std::string, uint32_t> newest;  // of a match, the last batch it sent
    RemotePlayout playout;
  };

  void open(int i, int target, const char* text) {
    Game& g = games_[i];
    RoomServices s = {
        [](void*, char* url, size_t size, int* protocol) { return snprintf(url, size, "http://duo.test"), *protocol = 1, ""; },
        [](void*, int, char* session, size_t size) { return snprintf(session, size, "s"), ""; },
        [](void*) { return 1; },
        [](void* u, const char*, const char*) -> void* {
          Game& g = *(Game*)u;
          g.hall->check(!g.line, "two lines at once");
          g.hall->lines_.emplace_back(new HallLine);
          g.line = g.hall->lines_.back().get();
          g.line->delay = g.hall->chance_.in(0.01, 0.08);
          g.line->cut = g.hall->now_ < g.blocked_until;
          return g.line;
        },
        [](void* u, void* l, const void* message, size_t size) {
          Hall& h = *((Game*)u)->hall;
          HallLine& line = *(HallLine*)l;
          h.check(!line.shut, "sent into a closed line");
          if (size && ((const uint8_t*)message)[0] == (REMOTE_SAY_INPUTS << 3 | 2)) {
            const Fields f = Fields(Bytes((const char*)message, size)).part(REMOTE_SAY_INPUTS);
            uint32_t& newest = ((Game*)u)->newest[f.text(1)];
            if (f.whole(2) <= newest) ++h.result_.resent;
            else h.check(f.whole(2) == newest + 1, "a batch was left out"), newest = (uint32_t)f.whole(2);
          }
          if (line.cut) return;
          const double at = h.now_ + line.delay * h.chance_.in(0.7, 1.5);
          line.up.emplace_back(Bytes((const char*)message, size), std::max(at, line.up.empty() ? 0 : line.up.back().second));
        },
        [](void* u, void* l, RoomHeard* out) {
          Game& g = *(Game*)u;
          HallLine& line = *(HallLine*)l;
          *out = {};
          out->at = g.hall->now_;
          if (line.cut) return out->ended = 1, snprintf(out->code, sizeof out->code, "CONNECTION_LOST"), 1;
          while (!line.down.empty() && line.down.front().second <= g.hall->now_) {
            g.taken = line.down.front().first, out->at = line.down.front().second;
            line.down.pop_front();
            if (g.session && g.session->watch().arrived((const uint8_t*)g.taken.data(), g.taken.size(), out->at)) continue;
            out->data = (const uint8_t*)g.taken.data(), out->size = g.taken.size();
            return 1;
          }
          return 0;
        },
        [](void* u, void* l) { ((HallLine*)l)->shut = ((HallLine*)l)->cut = true, ((Game*)u)->line = nullptr; },
        [](void* u) { return ((Game*)u)->hall->now_; },
        [](void*, const char*) {},
        &g};
    RemoteSaid join = {};
    join.target = target;
    snprintf(join.text, sizeof join.text, "%s", text);
    g.session.reset(new RemoteSession(s, join, [this, &g](const RemoteEvent& e) {
      if (e.kind == REMOTE_LOAD) begin(g, g.session->state());
    }));
  }

  // The song's loading begins: the player's own drum of it, made up in advance.
  void begin(Game& g, const RemoteState& s) {
    g.round = s.play.round;
    g.prepared = g.loaded = g.answered = g.finished = g.done = false;
    g.struck = 0;
    g.ready_at = now_ + chance_.in(0, 2);
    g.drum.clear(), g.flipped.clear();
    const double length = chance_.in(8000, 25000);
    double last = -1;
    for (double ms = chance_.in(0, 1000); ms < length; ms += chance_() < 0.1 ? chance_.in(0, 3) : chance_.in(20, 400)) {
      // now and then one judged out of its order, or at the same time
      const double at = chance_() < 0.03 && last > 0 ? last - chance_.in(0, 5) : ms;
      g.drum.push_back({at, chance_.below(4)}), last = at;
    }
    g.final_ms = length + chance_.in(0, 1500);
    for (int i = 0, at = 0; i < chance_.below(80); ++i) g.flipped.push_back(at += 1 + chance_.below(200));
    remote_playout_make(&g.playout, &s.play.partner, 0.25, 0);
  }

  void frame(Game& g) {
    if (g.line) {
      uint8_t ping[RemoteWatch::PING_MOST];
      bool silent;
      const size_t size = g.session->watch().work(now_, ping, &silent);
      if (size && !g.line->cut) {
        g.session->watch().leaving(ping, size, now_);
        g.line->up.emplace_back(Bytes((char*)ping, size), std::max(now_ + g.line->delay, g.line->up.empty() ? 0 : g.line->up.back().second));
      }
    }
    if (!g.session->step()) return wrong(std::string("a session ended: ") + g.session->state().code);
    g.state = g.session->state();
    g.session->seen(g.state.arrays);
    const RemoteState& s = g.state;
    if (s.status != REMOTE_CONNECTED) return play_on(g);
    if (s.room.phase == REMOTE_SELECT && remote_is_chooser(&s) && !s.picking && (!g.round || g.done || s.play.over)) {
      RemoteSaid said = {};
      said.kind = REMOTE_SAY_PICK_SONG, said.round = s.room.round;
      strcpy(said.text, "fanmade"), strcpy(said.match, "chart");
      g.session->say(said);
    }
    if (s.room.phase == REMOTE_SETUP && g.set_up_round != s.room.round) {
      g.set_up_round = s.room.round;
      RemoteSaid said = {};
      said.kind = REMOTE_SAY_SET_SETUP, said.round = s.room.round, said.ok = 1;
      said.setup = {3, g.index + 1, 3, "hash", 8, 10, 0, 0, 0};
      g.session->say(said);
    }
    if (s.room.phase == REMOTE_RESULT && g.done && g.again_round != s.room.round) {
      g.again_round = s.room.round;
      RemoteSaid said = {};
      said.kind = REMOTE_SAY_AGAIN, said.round = s.room.round, said.ok = 1;
      g.session->say(said);
    }
    play_on(g);
  }

  RemoteSaid of_play(const Game& g, int kind) {
    RemoteSaid said = {};
    said.kind = kind, said.round = g.round;
    return said;
  }

  void play_on(Game& g) {
    const RemoteState& s = g.state;
    if (!g.round || s.play.round != g.round || g.done) return;
    const bool over = s.play.over;
    if (!over && !g.prepared && now_ >= g.ready_at) {
      RemoteSaid said = of_play(g, REMOTE_SAY_PREPARED);
      said.ok = 1, strcpy(said.hash[0], "audio");
      int* own = g.flipped.empty() ? nullptr : (int*)malloc(sizeof(int) * g.flipped.size());
      if (own) memcpy(own, g.flipped.data(), sizeof(int) * g.flipped.size());
      said.flipped = own, said.count = (int)g.flipped.size();
      g.session->say(said);
      g.prepared = true, g.ready_at = now_ + chance_.in(0, 1.5);
    }
    if (!over && g.prepared && !g.loaded && s.play.flipped_known && now_ >= g.ready_at) {
      const Game& other = games_[1 - g.index];
      check(other.round != g.round || std::vector<int>(s.play.flipped, s.play.flipped + s.play.flipped_count) == other.flipped, "the partner's notes were turned over otherwise");
      RemoteSaid said = of_play(g, REMOTE_SAY_LOADED);
      said.ok = 1, strcpy(said.hash[0], "one"), strcpy(said.hash[1], "two");
      said.lead_ms = remote_lead_ms(1.5);
      g.session->say(said);
      g.loaded = true;
    }
    if (!over && s.play.has_start && !g.answered) {
      check(fabs(s.play.zero_at - (start_ms_ - AHEAD_MS) / 1000) < 0.08, "the start is at another time");
      RemoteSaid said = of_play(g, REMOTE_SAY_START_ANSWER);
      said.ok = remote_zero_in_time(s.play.zero_at, now_, 1.5);
      g.session->say(said);
      g.answered = true;
    }
    if (over && s.play.abandoned) return;  // the round was voided: the room is at SETUP again
    if (!s.play.has_start || !g.answered) return;
    // The play itself, from its zero on, whatever the line does.
    const double song_ms = (now_ - s.play.zero_at) * 1000;
    if (!g.finished) {
      const int have = g.session->reported(g.round);
      int judged = 0;
      while (judged < (int)g.drum.size() && g.drum[(size_t)judged].ms <= song_ms) ++judged;
      while (judged < (int)g.drum.size() && judged > 0 && g.drum[(size_t)judged].ms <= g.drum[(size_t)judged - 1].ms) ++judged;
      if (have >= 0) check(g.session->report(g.round, g.drum.data() + have, judged - have, std::min(song_ms, g.final_ms), now_), "a report was refused");
      if (judged == (int)g.drum.size() && song_ms >= g.final_ms) {
        RemoteSaid said = of_play(g, REMOTE_SAY_FINISH);
        said.count = judged, said.ms = g.final_ms;
        said.stats.score = 1000 * g.round + g.index, said.stats.gauge = g.final_ms;
        g.session->say(said);
        g.finished = true;
      }
    }
    // The partner's drum, as the game would strike it.
    g.playout.of = &s.play.partner;
    remote_playout_follow(&g.playout, s.play.delay_sec, song_ms / 1000);
    remote_playout_frame(&g.playout, song_ms);
    const Game& other = games_[1 - g.index];
    double at;
    int is_ka, is_right;
    while (remote_playout_take(&g.playout, &at, &is_ka, &is_right)) {
      if (g.struck >= (int)other.drum.size()) return wrong("more strikes than there are");
      const OnlineInput& i = other.drum[(size_t)g.struck++];
      check(at == i.ms && is_ka == (i.type == 0 || i.type == 3) && is_right == (i.type >= 2), "a strike of the partner's is not theirs");
    }
    if (g.finished && s.play.finish_known && s.play.has_stats && remote_inputs_whole(&s.play.partner) && remote_playout_reached(&g.playout, other.final_ms)) {
      check(g.struck == (int)other.drum.size(), "strikes are missing: " + std::to_string(g.struck) + " of " + std::to_string(other.drum.size()));
      check(s.play.stats.score == 1000 * g.round + 1 - g.index && s.play.stats.gauge == other.final_ms, "the partner's result is not theirs");
      check(!s.play.voided && !s.play.abandoned && s.play.match[0], "the match was not one");
      ++g.songs, g.done = true;
    }
  }

  static uint64_t pb_varint_of(PbIn* in) {
    uint64_t v = 0;
    for (int shift = 0; in->at < in->end; shift += 7) {
      const uint8_t b = *in->at++;
      v |= (uint64_t)(b & 127) << shift;
      if (!(b & 128)) break;
    }
    return v;
  }
  void check(bool ok, const std::string& what) {
    ++result_.checks;
    if (!ok) wrong(what);
  }
  void wrong(const std::string& what) {
    if (result_.wrong.empty()) result_.wrong = what + " (at " + std::to_string(now_) + " s)";
  }

  static constexpr double AHEAD_MS = 5000000;
  HallChance chance_;
  HallResult result_;
  double now_ = 50, next_cut_ = 0;
  Seat seats_[2];
  Game games_[2];
  std::vector<std::unique_ptr<HallLine>> lines_;
  int phase_ = REMOTE_WAITING_ROOM, round_ = 1, chooser_ = 0, completed_ = 0, matches_ = 0;
  std::string match_;
  double start_ms_ = 0, answer_by_ = 0;
};

static HallResult play_in_hall(unsigned seed) { return Hall(seed).play(); }

#endif  // REMOTE_HALL_H
