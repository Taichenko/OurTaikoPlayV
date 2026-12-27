// Remote two-player play over real connections: remote.cpp with everything it has on the console but the site, against
// the rooms of grpc_server.py on this machine. Two of these processes play whole songs against each other, frame by
// frame as the game will, and each finds the other's drum strike by strike.
//   remote_server_test <who> <server> <ca.pem> <empty folder> <file for the room's number>     (remote_server_test.sh does)
//   remote_server_test partner <server> <ca.pem> <empty folder> <number>     plays in that room until it ends: for the bench
#include <openssl/pem.h>
#include <openssl/x509.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../src/remote.h"
#include "../src/room_link.h"
#include "duel_drum.h"
#include "room_site.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static X509_STORE* store;
static bool status_is(int status, int ms = 9000) {
  return wait_until([=] { return remote_look()->status == status; }, ms);
}
static bool ends(const char* code) {
  const bool ended = status_is(REMOTE_OUT, 25000) && !strcmp(remote_look()->code, code);
  if (!ended) printf("status %d, code \"%s\", not \"%s\"\n", remote_look()->status, remote_look()->code, code);
  return ended;
}
static void server_at(const std::string& url, int protocol = 1) {
  remote_forget();
  site_answers(200, "{\"url\":\"" + url + "\",\"protocol\":" + std::to_string(protocol) + "}");
}
static size_t logged(const char* line) {
  std::lock_guard<std::mutex> lock(site_mutex);
  size_t n = 0;
  for (size_t at = 0; (at = site_logged.find(line, at)) != std::string::npos; ++at) ++n;
  return n;
}
static int threads() {
#ifdef __APPLE__
  thread_act_array_t all;
  mach_msg_type_number_t count = 0;
  if (task_threads(mach_task_self(), &all, &count)) return -1;
  for (unsigned i = 0; i < count; ++i) mach_port_deallocate(mach_task_self(), all[i]);
  vm_deallocate(mach_task_self(), (vm_address_t)all, count * sizeof *all);
  return (int)count;
#else
  int count = -1;
  char line[256];
  FILE* f = fopen("/proc/self/status", "r");
  while (f && fgets(line, sizeof line, f)) sscanf(line, "Threads: %d", &count);
  if (f) fclose(f);
  return count;
#endif
}

// ---------------------------------------------------------------- by itself

static void alone(const std::string& url) {
  int before = threads();
  for (int i = 0; i < 100; ++i, usleep(10000)) before = std::min(before, threads());  // signing in has some for a moment
  CHECK(remote_look()->status == REMOTE_OUT && !remote_look()->code[0] && !remote_join("") == !remote_signed_in());
  remote_stop();
  server_at(url);
  CHECK(remote_join("20001") && ends("SERVER_FULL"));
  CHECK(remote_join("20002") && ends("ROOM_NOT_FOUND"));
  CHECK(remote_join("20003") && ends("UPDATE_REQUIRED"));
  CHECK(remote_join("99999") && ends("ROOM_NOT_FOUND") && !remote_look()->has_room);
  server_at(url, 2);  // a site with a newer protocol alone
  CHECK(remote_create_private() && ends("UPDATE_REQUIRED"));
  server_at("http://room.example");
  CHECK(remote_create_private() && ends("CONNECTION_LOST"));
  server_at("http://127.0.0.1:1");
  CHECK(remote_join("12345") && ends("CONNECTION_LOST") && logged("trying it again") == 1);
  server_at(url);
  // The session was refused by the server, and by the site.
  trades_answer(200, "0");
  CHECK(sign_in("don"));
  trades_answer(200, "1");
  CHECK(remote_create_private() && status_is(REMOTE_CONNECTED));
  remote_stop();
  trades_answer(200, "2");
  CHECK(sign_in("don") && remote_create_private() && ends("AUTH_REQUIRED"));
  trades_answer(200, "1");
  CHECK(sign_in("don"));
  // In a room alone: nothing but the player's going comes through.
  CHECK(remote_create_private() && !remote_create_private() && status_is(REMOTE_CONNECTED));
  const RemoteState* s = remote_look();
  CHECK(strlen(s->room.code) == 5 && s->room.phase == REMOTE_WAITING_ROOM && s->seat == 0 && remote_me(s) && !remote_partner(s) && s->me == std::string(32, 'd'));
  CHECK(remote_left_ms(s, grpc_now()) > 55000 && remote_left_ms(s, grpc_now()) <= 60000 && !s->has_match);
  RemoteStats none = {};
  CHECK(!remote_unpick_song() && !remote_again(1) && !remote_prepared("", nullptr, 0) && !remote_loaded("", "", 1) && !remote_answer_start(1) && !remote_finish(&none, 0) && !remote_leave_play());
  remote_report(nullptr, 0, 5);
  if (before > 0) CHECK(threads() >= before + 2);  // the room's and the line's
  remote_leave();
  CHECK(ends("LEFT") && remote_look()->has_room);
  // The server says nothing: whoever wants out is out at once by remote_stop, and after two seconds by themselves.
  CHECK(remote_join("20004"));
  usleep(300000);
  double from = grpc_now();
  remote_stop();
  CHECK(grpc_now() - from < 0.5 && remote_look()->status == REMOTE_OUT);
  // At any moment of the way in.
  double longest = 0;
  for (int i = 0; i < 40; ++i) {
    CHECK(remote_create_private());
    usleep((useconds_t)i * 1500);
    from = grpc_now();
    if (i & 1) remote_leave();
    else remote_stop();
    CHECK(status_is(REMOTE_OUT));
    longest = fmax(longest, grpc_now() - from);
  }
  CHECK(longest < 0.5);
  // Signed out in the room.
  CHECK(remote_create_private() && status_is(REMOTE_CONNECTED));
  online_use_guest();
  CHECK(ends("LEFT") && !remote_signed_in());
  CHECK(remote_create_private() && ends("SIGN_IN_REQUIRED"));
  remote_forget();
  CHECK(sign_in("don"));
  if (before > 0) CHECK(wait_until([=] { return threads() <= before; }, 3000));
  // The game ends in a room.
  CHECK(remote_create_private() && status_is(REMOTE_CONNECTED));
  online_stop();
  CHECK(remote_look()->status == REMOTE_OUT && !remote_look()->has_room);
  if (before > 0) CHECK(threads() <= before);
}

// ---------------------------------------------------------------- two of them

static double longest_call;  // of everything the game calls in a frame
template <class F>
static auto timed(F f) -> decltype(f()) {
  const double from = grpc_now();
  const auto out = f();
  longest_call = fmax(longest_call, grpc_now() - from);
  return out;
}

struct Song { bool whole = false, left = false; int round = 0, seen = 0; double latest = 0; };

// One song, from the room's choosing on. `wrong`: what the player does amiss, once.
enum { NOTHING, FAILS_TO_LOAD, OTHER_CHART, LATE_FOR_THE_START, LEAVES_THE_PLAY };
static Song play(int wrong) {
  Song out;
  int round = 0, asked = -1, ready = 0;
  bool prepared = false, loaded = false, answered = false, finished = false;
  static DuelDrum own, theirs;
  own.count = theirs.count = 0;
  std::vector<OnlineInput> played;
  RemotePlayout playout;
  const int flipped[] = {1, 5, 9 + remote_look()->seat};
  for (const double by = grpc_now() + 60; grpc_now() < by; usleep(8000)) {
    const RemoteState* s = timed([] { return remote_look(); });
    const double now = grpc_now();
    RemoteEvent e;
    while (timed([&] { return remote_take(&e); }))
      if (e.kind == REMOTE_NOTICE) printf("notice %s, seat %d\n", e.code, e.seat);
    if (s->status == REMOTE_OUT) return printf("out: %s\n", s->code), out;
    if (s->has_match && s->play.round != round) {
      round = s->play.round;
      prepared = loaded = answered = finished = false;
      out.seen = 0;
      played.clear();
      remote_playout_make(&playout, &s->play.partner, 0.25, 0);
    }
    if (s->status == REMOTE_CONNECTED && s->room.phase == REMOTE_SELECT && remote_is_chooser(s) && !s->picking && asked != s->room.round) {
      static OtpvSongEntry song;
      song.server = 1;
      snprintf(song.online_id, sizeof song.online_id, "%s", std::string(32, 'c').c_str());
      if (remote_pick_song(&song)) asked = s->room.round;
    }
    if (s->status == REMOTE_CONNECTED && s->room.phase == REMOTE_SETUP && ready != s->room.round) {
      const OnlineBlock blocks[] = {{3, 0, 5, 12, "h"}, {3, 1, 5, 13, "h1"}, {3, 2, 5, 14, "h2"}};
      RemoteSetup setup;
      CHECK(remote_setup_for(s, blocks, 3, 3, 10, 0, 0, 0, &setup));
      if (remote_set_setup(&setup, 1)) ready = s->room.round;
    }
    if (!round || s->play.round != round || s->play.voided) continue;
    if (!prepared) {
      if (wrong == FAILS_TO_LOAD) prepared = remote_load_failed("NETWORK_ERROR") != 0, wrong = NOTHING;
      else prepared = remote_prepared("audio", flipped, 3) != 0;
    }
    if (prepared && !loaded && s->play.flipped_known) {
      CHECK(s->play.flipped_count == 3 && s->play.flipped[1] == 5 && s->play.flipped[2] == 10 - s->seat);
      loaded = remote_loaded("one", wrong == OTHER_CHART ? "another" : "two", 1.5) != 0;
      if (loaded && wrong == OTHER_CHART) wrong = NOTHING;
    }
    if (s->play.has_start && !answered) {
      const int in_time = remote_in_time(s, now, 1.5) && wrong != LATE_FOR_THE_START;
      if (wrong == LATE_FOR_THE_START) wrong = NOTHING;
      answered = remote_answer_start(in_time) != 0;
    }
    if (!answered || !s->play.match[0] || s->play.abandoned) continue;
    if (!own.count || (played.empty() && !finished)) duel_drum(&own, s->play.match, s->seat), duel_drum(&theirs, s->play.match, 1 - s->seat);
    const double song_ms = remote_song_ms(s, now, 0);
    if (!finished) {
      while ((int)played.size() < own.count && own.all[played.size()].ms <= song_ms) played.push_back(own.all[played.size()]);
      if (wrong == LEAVES_THE_PLAY && song_ms > 2000) {
        if (remote_leave_play()) finished = true, out.left = true;
      } else {
        timed([&] { return remote_report(played.data(), (int)played.size(), fmin(song_ms, own.final_ms)), 0; });
        RemoteStats stats = {};
        stats.score = own.count, stats.gauge = own.final_ms;
        if (song_ms >= own.final_ms) finished = timed([&] { return remote_finish(&stats, own.final_ms); }) != 0;
      }
    }
    CHECK(timed([&] { return remote_follow(s, round, &playout, now); }));
    remote_playout_frame(&playout, song_ms);
    double at;
    int is_ka, is_right;
    while (remote_playout_take(&playout, &at, &is_ka, &is_right)) {
      if (!duel_same(&theirs, out.seen, at, is_ka, is_right)) ++failures, printf("strike %d of the partner's is not theirs\n", out.seen);
      ++checks, ++out.seen;
    }
    out.latest = s->play.delay_sec;
    out.round = round;
    const bool partner_over = s->play.partner_state == REMOTE_PARTNER_FINISHED && remote_inputs_whole(&s->play.partner) && remote_playout_reached(&playout, theirs.final_ms);
    if (finished && s->room.phase == REMOTE_RESULT && (out.left || s->play.finish_known) && (partner_over || s->play.partner_state == REMOTE_PARTNER_LEFT)) {
      out.whole = partner_over && out.seen == theirs.count;
      if (partner_over) CHECK(out.whole && s->play.stats.score == theirs.count && s->play.stats.gauge == theirs.final_ms);
      return out;
    }
  }
  CHECK(!"the song does not end");
  return out;
}

static void songs(bool quick, bool host) {
  int cuts = 0;
  CHECK(wait_until([] { return remote_look()->room.phase >= REMOTE_SELECT; }, 20000) && remote_look()->has_met);
  // Over lines that break nothing goes wrong but them; by a number, all the rest.
  const int plan[][2] = {{NOTHING, NOTHING}, {FAILS_TO_LOAD, NOTHING}, {OTHER_CHART, NOTHING}, {NOTHING, LATE_FOR_THE_START}, {NOTHING, LEAVES_THE_PLAY}, {NOTHING, NOTHING}};
  for (int i = 0; i < (quick ? 4 : 6); ++i) {
    const Song song = play(quick ? NOTHING : plan[i][!host]);
    const bool should = quick || i != 4;
    if (should) CHECK(song.whole);
    else CHECK(host ? !song.whole : song.left);
    printf("song %d, round %d: %d strikes of the partner's, %s, %.0f ms behind\n", i + 1, song.round, song.seen, song.whole ? "all" : song.left ? "left" : "the partner left", song.latest * 1000);
    if (!song.round) return;
    remote_again(1);
    CHECK(wait_until([&] {
      const RemoteState* s = remote_look();
      if (s->status == REMOTE_CONNECTED && s->room.phase == REMOTE_RESULT && !remote_me(s)->again) remote_again(1);
      return s->room.phase == REMOTE_SELECT || s->room.round > song.round;  // the partner may have chosen by now
    }));
  }
  cuts = (int)logged("the connection was lost");
  if (quick) CHECK(cuts > 1);
  else CHECK(!cuts);
  printf("%d connections lost, %zu times back; the longest call of a frame %.0f us\n", cuts, logged("back in the room"), longest_call * 1e6);
}

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  alarm(!strcmp(argv[1], "partner") ? 590 : 280);
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
  const std::string who = argv[1], url = argv[2];
  store = X509_STORE_new();
  FILE* f = fopen(argv[3], "r");
  X509* ca = f ? PEM_read_X509(f, nullptr, nullptr, nullptr) : nullptr;
  if (!ca || !X509_STORE_add_cert(store, ca) || !online_start(argv[4], "", "", "device secret")) return 2;
  fclose(f);
  room_certificates = [] { return store; };
  trades_answer(200, "1");
  CHECK(sign_in(who == "quick-b" || who == "guest" ? "katsu" : "don"));
  server_at(url);
  if (who == "alone") {
    alone(url);
  } else if (who == "quick-a" || who == "quick-b") {
    CHECK(remote_quick_match());
    songs(true, who == "quick-a");
    remote_leave();
    CHECK(status_is(REMOTE_OUT));  // LEFT, or the partner was sooner
  } else if (who == "host") {
    CHECK(remote_create_private() && status_is(REMOTE_CONNECTED));
    const std::string number = remote_look()->room.code, there = argv[5];
    FILE* out = fopen((there + ".new").c_str(), "w");
    fputs(number.c_str(), out), fclose(out);
    rename((there + ".new").c_str(), there.c_str());
    songs(false, true);
    CHECK(ends("PARTNER_LEFT") && remote_look()->has_room);
    remote_forget();
    CHECK(!remote_look()->has_room && !remote_look()->play.round);
  } else if (who == "partner") {
    CHECK(remote_join(argv[5]) && wait_until([] { return remote_look()->room.phase >= REMOTE_SELECT; }, 200000));
    for (Song song; (song = play(NOTHING)).round;) {
      printf("round %d: %d strikes of the partner's, %s\n", song.round, song.seen, song.whole ? "all" : "not all");
      wait_until([&] {
        const RemoteState* s = remote_look();
        if (s->status == REMOTE_CONNECTED && s->room.phase == REMOTE_RESULT && !remote_me(s)->again) remote_again(1);
        return s->status == REMOTE_OUT || s->room.phase == REMOTE_SELECT || s->room.round > song.round;
      }, 60000);
    }
  } else {
    char number[16] = "";
    CHECK(wait_until([&] {
      FILE* in = fopen(argv[5], "r");
      return in && (fgets(number, sizeof number, in), fclose(in), true);
    }));
    CHECK(remote_join(number));
    songs(false, false);
    remote_leave();
    CHECK(ends("LEFT"));
  }
  online_stop();
  X509_free(ca);
  X509_STORE_free(store);
  for (const char* secret : {"token", "localhost", "127.0.0.1"}) CHECK(!logged(secret));
  printf("%d checks, %d failed\n", checks, failures);
  if (failures) printf("%s", site_logged.c_str());
  return failures != 0;
}
