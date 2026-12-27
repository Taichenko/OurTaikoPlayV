#include "bench_vita.h"

#ifdef OTPV_BENCH

#include <malloc.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/rtc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "don3d.h"
#include "game_parts.h"
#include "grpc_line.h"
#include "multi.h"
#include "plate.h"
#include "remote.h"
#include "remote_outcome.h"
#include "remote_play.h"
#include "room_link.h"
#include "../tests/duel_drum.h"
#include "../tests/duel_player.h"

#define ECHO "/test.v1.Test/Echo"
#define TOKEN "test-session"

X509_STORE* net_trusted(void);  // net.h is C++

static X509_STORE* g_store;
static X509_STORE* own(void) { return g_store; }

static int read_own(void) {
  FILE* file = fopen("ux0:data/ourtaiko/bench_grpc.pem", "r");
  X509* one = file ? PEM_read_X509(file, NULL, NULL, NULL) : NULL;
  g_store = X509_STORE_new();
  const int read = one && X509_STORE_add_cert(g_store, one);
  X509_free(one);
  if (file) fclose(file);
  return read;
}

static int wait_for(GrpcLine* l, GrpcEvent* e) {
  for (const double by = grpc_now() + 20; grpc_now() < by; sceKernelDelayThread(1000))
    if (grpc_take(l, e)) return 1;
  return 0;
}

static int heap(void) { return (int)mallinfo().uordblks; }

static GrpcLineOptions to(const char* host, int port, X509_STORE* (*certificates)(void)) {
  return (GrpcLineOptions){.host = host, .port = port, .certificates = certificates, .user_agent = "OurTaikoPlay/1.0 (PS Vita)",
      .connect_sec = 15, .ping_sec = 20, .ping_wait_sec = 10, .max_receive = 1 << 20, .max_send = 64 * 1024, .inbox_most = 256 * 1024};
}

// One line from nothing to an answer, then `more` messages one after the other.
static void one(const char* name, GrpcLineOptions o, int more) {
  const int before = heap();
  const double from = grpc_now();
  GrpcLine* l = grpc_line_open(&o);
  const int s = l ? grpc_stream_open(l, ECHO, TOKEN) : 0;
  grpc_send(l, s, "hello", 5, 0);
  GrpcEvent e = {0};
  int got = wait_for(l, &e) && !e.ended && e.size == 5;
  const double first = grpc_now() - from, asked = grpc_now();
  const int during = heap();
  for (int i = 0; got && i < more; ++i) {
    grpc_send(l, s, "again", 5, 0);
    got = wait_for(l, &e) && !e.ended;
  }
  const double trips = grpc_now() - asked, closing = grpc_now();
  GrpcLineStats stats;
  grpc_line_stats(l, &stats);
  char why[96];
  snprintf(why, sizeof why, "%s", e.detail);
  grpc_line_close(l);
  sceClibPrintf("OTPV_BENCH line %s: %s %s; first after %d ms, %d more in %d ms, %d turns, closed in %d us; heap %d, %d, %d\n", name, got ? "answered" : why, stats.tls,
                (int)(first * 1000), more, (int)(trips * 1000), stats.turns, (int)((grpc_now() - closing) * 1e6), before, during, heap());
}

static void* nothing(void* user) { return user; }

void bench_line(const char* args) {
  int plain = 0, tls = 0;
  if (sscanf(args, "%d %d", &plain, &tls) != 2) return;
  one("plain", to("127.0.0.1", plain, NULL), 100);
  one("by name", to("localhost", plain, NULL), 0);
  one("no such name", to("nobody.invalid", plain, NULL), 0);
  one("nobody there", to("127.0.0.1", 9, NULL), 0);
  sceClibPrintf("OTPV_BENCH line own certificate: %d\n", read_own());
  one("TLS", to("localhost", tls, own), 100);
  one("TLS again", to("localhost", tls, own), 100);
  one("TLS by the game's certificates", to("localhost", tls, net_trusted), 0);
  // What a thread leaves that does nothing: that much is VitaSDK's.
  const int threads_before = heap();
  for (int i = 0; i < 50; ++i) {
    pthread_t thread;
    if (!pthread_create(&thread, NULL, nothing, NULL)) pthread_join(thread, NULL);
  }
  sceClibPrintf("OTPV_BENCH line 50 bare threads: heap %d, %d\n", threads_before, heap());
  // Closed in the middle of anything, time and again: nothing may be left. What the game itself takes meanwhile is
  // told by as long a rest.
  for (int kind = 0; kind < 5; ++kind) {
    const int before = heap();
    const double began = grpc_now();
    double longest = 0;
    for (int i = 0; kind < 4 && i < 50; ++i) {
      const GrpcLineOptions o = to("localhost", kind & 1 ? tls : plain, kind & 1 ? own : NULL);
      GrpcLine* l = grpc_line_open(&o);
      if (!l) { sceClibPrintf("OTPV_BENCH line: none, at %d\n", i); break; }
      grpc_send(l, grpc_stream_open(l, ECHO, TOKEN), "x", 1, 0);
      sceKernelDelayThread((SceUInt)i * 1500);
      const double from = grpc_now();
      grpc_line_close(l);
      if (grpc_now() - from > longest) longest = grpc_now() - from;
    }
    if (kind == 4) sceKernelDelayThread(5 * 1000 * 1000);
    sceClibPrintf("OTPV_BENCH line %s: %d ms, closed in %d us at most; heap %d, %d\n", kind == 4 ? "rest" : kind & 1 ? "50 times TLS" : "50 times plain",
                  (int)((grpc_now() - began) * 1000), (int)(longest * 1e6), before, heap());
  }
  X509_STORE_free(g_store);
}

// ---- a room of grpc_server.py's (multi.cpp), as the card has no account to join one of the site's ----

static char g_rooms[32];
static const char* room_find(void* u, char* url, size_t size, int* protocol) {
  (void)u;
  snprintf(url, size, "%s", g_rooms);
  *protocol = MULTI_PROTOCOL;
  return "";
}
static const char* room_session(void* u, int renew, char* session, size_t size) { return (void)u, (void)renew, snprintf(session, size, TOKEN), ""; }
static int room_stays(void* u) { return (void)u, !multi_giving_up(); }
static void* room_open(void* u, const char* url, const char* session) {
  return (void)u, room_link_open(url, "/ourtaiko.multiplay.v1.MultiEnso/Connect", session, 64 << 10);
}
static void room_send(void* u, void* link, const void* message, size_t size) { (void)u, room_link_send(link, message, size); }
static int room_take(void* u, void* link, MultiHeard* out) {
  GrpcEvent e;
  (void)u;
  if (!room_link_take(link, &e)) return 0;
  memset(out, 0, sizeof *out);
  out->ended = e.ended, out->data = e.data, out->size = e.size, out->at = e.at;
  if (e.ended) snprintf(out->code, sizeof out->code, "%s", grpc_code_of(e.status, e.detail));
  return 1;
}
static void room_close(void* u, void* link) { (void)u, room_link_close(link); }
static double room_now(void* u) { return (void)u, grpc_now(); }
static void room_log(void* u, const char* line) { (void)u, sceClibPrintf("OTPV_BENCH %s\n", line); }

static const MultiState* room_until(int status, double sec) {
  const MultiState* s = multi_look();
  for (const double by = grpc_now() + sec; s->status != status && grpc_now() < by; s = multi_look()) sceKernelDelayThread(1000);
  return s;
}

// By way of `number`: how long until there is a room, what it takes meanwhile and what is left of it.
static void room_one(const char* number, int then) {
  const int before = heap();
  const double from = grpc_now();
  multi_join(number);
  const int started = (int)((grpc_now() - from) * 1e6);
  const MultiState* s = room_until(MULTI_IN_ROOM, 10);
  const int joined = (int)((grpc_now() - from) * 1000), during = heap(), members = s->room.member_count;
  if (then) {  // the server is lost and found again
    room_until(MULTI_RECONNECTING, 5);
    s = room_until(MULTI_IN_ROOM, 10);
  }
  sceKernelDelayThread(500 * 1000);
  s = multi_look();
  const int phase = s->room.phase, status = s->status;
  double longest = 0, all = 0;
  for (int i = 0; i < 1000; ++i) {
    MultiEvent e;
    const double at = grpc_now();
    multi_look(), multi_take(&e), multi_set_ready(i & 1);
    const double took = grpc_now() - at;
    all += took;
    if (took > longest) longest = took;
    if (!(i & 15)) sceKernelDelayThread(16000);
  }
  const double leaves = grpc_now();
  multi_leave();
  s = room_until(MULTI_OUT, 5);
  const int left = (int)((grpc_now() - leaves) * 1000);
  sceClibPrintf("OTPV_BENCH room %s: status %d, %d members, phase %d; started in %d us, there after %d ms; look, take and tell %d us, at most %d; left in %d ms \"%s\"; heap %d, %d", number, status,
                members, phase, started, joined, (int)(all * 1e3), (int)(longest * 1e6), left, s->code, before, during);
  multi_forget();
  sceClibPrintf(", %d\n", heap());
}

static int room_signed_in(void) { return 1; }
static const MultiServices SERVICES = {room_find, room_session, room_stays, room_open, room_send, room_take, room_close, room_now, room_log, NULL, room_signed_in};

void bench_rooms(const char* args) {
  int port = 0;
  if (sscanf(args, "%d", &port) != 1 || !port) { multi_use(NULL); return; }
  snprintf(g_rooms, sizeof g_rooms, "http://127.0.0.1:%d", port);
  multi_use(&SERVICES);
}

void bench_room(const char* args) {
  int port = 0;
  if (sscanf(args, "%d", &port) != 1) return;
  snprintf(g_rooms, sizeof g_rooms, "http://127.0.0.1:%d", port);
  multi_use(&SERVICES);
  // How much of a join is the thread's birth.
  int births[5];
  for (int i = 0; i < 5; ++i) {
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    const double from = grpc_now();
    if (!pthread_create(&thread, &attr, nothing, NULL)) pthread_join(thread, NULL);
    births[i] = (int)((grpc_now() - from) * 1e6);
    pthread_attr_destroy(&attr);
  }
  sceClibPrintf("OTPV_BENCH room: a thread of 512 KB that does nothing, started and joined in %d, %d, %d, %d, %d us\n", births[0], births[1], births[2], births[3], births[4]);
  sceClibPrintf("OTPV_BENCH room: a state is %d bytes\n", (int)sizeof(MultiState));
  room_one("48213", 0);
  room_one("10007", 0);
  room_one("10006", 1);
  room_one("10012", 0);
  room_one("48213", 0);
  const int before = heap();
  double longest = 0;
  for (int i = 0; i < 50; ++i) {  // ended at any moment
    multi_create_private();
    sceKernelDelayThread((SceUInt)i * 1500);
    const double from = grpc_now();
    multi_stop();
    if (grpc_now() - from > longest) longest = grpc_now() - from;
  }
  sceClibPrintf("OTPV_BENCH room 50 times: ended in %d us at most; heap %d, %d\n", (int)(longest * 1e6), before, heap());
  multi_use(NULL);
}

// ---- a room of two there (remote.cpp), whose partner is app/tests/remote_server_test on the same machine ----

static const char* duel_find(void* u, char* url, size_t size, int* protocol) {
  (void)u;
  snprintf(url, size, "%s", g_rooms);
  *protocol = REMOTE_PROTOCOL;
  return "";
}
static int duel_stays(void* u) { return (void)u, !remote_giving_up(); }

// What a frame costs the game: everything that it calls of the session.
static double g_longest, g_all;
static int g_frames;
static double g_from;
static void frame_begins(void) { g_from = grpc_now(); }
static void frame_ends(void) {
  const double took = grpc_now() - g_from;
  g_all += took, ++g_frames;
  if (took > g_longest) g_longest = took;
}

// One song with the partner, whose drum has to be theirs strike by strike.
static int duel_song(int* asked) {
  static DuelDrum own, theirs;
  static OnlineInput played[512];
  static const int FLIPPED[] = {1, 5, 9};
  RemotePlayout playout;
  int round = 0, ready = 0, prepared = 0, loaded = 0, answered = 0, finished = 0, drums = 0, count = 0, struck = 0, wrong = 0, most = 0;
  g_longest = g_all = 0, g_frames = 0;
  for (const double by = grpc_now() + 60; grpc_now() < by; sceKernelDelayThread(16000)) {
    frame_begins();
    const RemoteState* s = remote_look();
    const double now = grpc_now();
    RemoteEvent e;
    while (remote_take(&e)) {}
    if (s->status == REMOTE_OUT) return sceClibPrintf("OTPV_BENCH duel: out, %s\n", s->code), 0;
    if (s->has_match && !round) round = s->play.round, remote_playout_make(&playout, &s->play.partner, 0.25, 0);
    if (s->room.phase == REMOTE_SELECT && remote_is_chooser(s) && !s->picking && *asked != s->room.round) {
      static OtpvSongEntry song;
      song.server = 1;
      snprintf(song.online_id, sizeof song.online_id, "%032d", 7);
      if (remote_pick_song(&song)) *asked = s->room.round;
    }
    if (s->room.phase == REMOTE_SETUP && ready != s->room.round) {
      const OnlineBlock blocks[] = {{3, 0, 5, 12, "h"}, {3, 1, 5, 13, "h1"}, {3, 2, 5, 14, "h2"}};
      RemoteSetup setup;
      if (remote_setup_for(s, blocks, 3, 3, 10, 0, 0, 0, &setup) && remote_set_setup(&setup, 1)) ready = s->room.round;
    }
    if (round && s->play.round == round) {
      int flipped[3];
      memcpy(flipped, FLIPPED, sizeof flipped), flipped[2] += s->seat;
      if (!prepared) prepared = remote_prepared("audio", flipped, 3);
      if (prepared && !loaded && s->play.flipped_known) loaded = remote_loaded("one", "two", 1.5);
      if (s->play.has_start && !answered) answered = remote_answer_start(remote_in_time(s, now, 1.5));
      if (answered && s->play.match[0]) {
        if (!drums) drums = 1, duel_drum(&own, s->play.match, s->seat), duel_drum(&theirs, s->play.match, 1 - s->seat);
        const double song_ms = remote_song_ms(s, now, 0);
        for (; count < own.count && own.all[count].ms <= song_ms; ++count) played[count] = own.all[count];
        if (!finished) {
          const RemoteStats stats = {.score = own.count, .gauge = own.final_ms};
          remote_report(played, count, song_ms < own.final_ms ? song_ms : own.final_ms);
          if (song_ms >= own.final_ms) finished = remote_finish(&stats, own.final_ms);
        }
        remote_follow(s, round, &playout, now);
        remote_playout_frame(&playout, song_ms);
        double at;
        int is_ka, is_right;
        while (remote_playout_take(&playout, &at, &is_ka, &is_right)) wrong += !duel_same(&theirs, struck++, at, is_ka, is_right);
      }
    }
    frame_ends();
    const int used = heap();
    if (used > most) most = used;
    if (s->status == REMOTE_CONNECTED && finished && s->room.phase == REMOTE_RESULT && s->play.finish_known && remote_inputs_whole(&s->play.partner) && remote_playout_reached(&playout, theirs.final_ms)) {
      sceClibPrintf("OTPV_BENCH duel round %d: %d of %d strikes, %d wrong, delay %d ms; %d frames, all calls %d us a frame, at most %d; heap at most %d\n", round, struck, theirs.count, wrong,
                    (int)(s->play.delay_sec * 1000), g_frames, (int)(g_all / g_frames * 1e6), (int)(g_longest * 1e6), most);
      return remote_again(1), round;
    }
  }
  return sceClibPrintf("OTPV_BENCH duel: the song does not end\n"), 0;
}

void bench_duel(const char* args) {
  int port = 0;
  char number[16] = "";
  if (sscanf(args, "%d %15s", &port, number) != 2) return;
  static const RoomServices SITE = {.find = duel_find, .session = room_session, .stays = duel_stays};
  snprintf(g_rooms, sizeof g_rooms, "http://127.0.0.1:%d", port);
  remote_use(&SITE);
  const int before = heap();
  int asked = -1;
  double from = grpc_now();
  remote_join(number);
  const int started = (int)((grpc_now() - from) * 1e6);
  while (remote_look()->status == REMOTE_CONNECTING && grpc_now() < from + 10) sceKernelDelayThread(1000);
  sceClibPrintf("OTPV_BENCH duel: status %d after %d ms, started in %d us; a state is %d bytes; heap %d, %d\n", remote_look()->status, (int)((grpc_now() - from) * 1000), started,
                (int)sizeof(RemoteState), before, heap());
  for (int i = 0; i < 3; ++i) {
    const int round = duel_song(&asked);
    if (!round) break;
    for (const double by = grpc_now() + 20; remote_look()->room.phase == REMOTE_RESULT && remote_look()->room.round == round && grpc_now() < by;) sceKernelDelayThread(1000);
  }
  from = grpc_now();
  remote_leave();
  while (remote_look()->status != REMOTE_OUT && grpc_now() < from + 5) sceKernelDelayThread(1000);
  sceClibPrintf("OTPV_BENCH duel: left in %d ms \"%s\"", (int)((grpc_now() - from) * 1000), remote_look()->code);
  remote_forget();
  sceClibPrintf("; heap %d\n", heap());
  remote_use(NULL);
}

// ---- the game itself in such a room, against app/tests/remote_play_server_test partner ----

static struct {
  int on, told, round;
  int by_script;  // through the screens
  char song[40];
  DuelPlayer player;
  // How far apart three clocks were over a song, in ms: the lane's and the music's from where the session has the song.
  double lane_least, lane_most, music_least, music_most;
  int frames;
  double drawn_at;  // told_sec of the frame before, which the lane's clock is of: this runs ahead of game_update
} s_remote;

void bench_remote(const char* args) {
  int port = 0, course = 0;
  char number[16] = "";
  if (sscanf(args, "%d %15s %d %39s", &port, number, &course, s_remote.song) != 4) return;
  static const RoomServices SITE = {.find = duel_find, .session = room_session, .stays = duel_stays};
  snprintf(g_rooms, sizeof g_rooms, "http://127.0.0.1:%d", port);
  remote_use(&SITE);
  s_remote.on = remote_join(number);
  s_remote.player = (DuelPlayer){.song = s_remote.song, .course = course, .speed = 10, .asked = -1, .ready = -1};
}

// The time of day. The emulator's may be off by up to a second, but by the same all through a run: its log has the time of
// the machine beside each line, which the time in the line is to be taken from.
static double wall_sec(void) {
  SceRtcTick tick;
  sceRtcGetCurrentTick(&tick);
  return (double)(int64_t)(tick.tick - 62135596800000000ull) / 1e6;
}

static void remote_clocks(const OtpvGame* g) {
  const RemoteState* const s = remote_play_now();
  if (!s || !s->play.round || !g->song_running || g->ending_active) return;
  const RemoteRound* const r = &s->play;
  const double offset = g->seats[0].chart.offset_ms;
  if (s_remote.round != r->round) {
    s_remote.round = r->round;
    s_remote.frames = 0;
    s_remote.lane_least = s_remote.music_least = INFINITY, s_remote.lane_most = s_remote.music_most = -INFINITY;
    const long long zero_us = llrint((wall_sec() + r->zero_at - grpc_now()) * 1e6);
    const long long now_us = llrint(wall_sec() * 1e6);
    sceClibPrintf("OTPV_BENCH zero %d %d.%06d, now %d.%06d\n", r->round, (int)(zero_us / 1000000), (int)(zero_us % 1000000), (int)(now_us / 1000000), (int)(now_us % 1000000));
  }
  const double lane = g->song_ms + game_audio_offset_ms(g) - remote_zero_song_ms(r->zero_at, s_remote.drawn_at, offset);
  const double music = audio_song_time_ms() - remote_zero_song_ms(r->zero_at, grpc_now(), offset);
  if (++s_remote.frames < 3) return;  // the lane's clock is the frame's before
  s_remote.lane_least = fmin(s_remote.lane_least, lane), s_remote.lane_most = fmax(s_remote.lane_most, lane);
  s_remote.music_least = fmin(s_remote.music_least, music), s_remote.music_most = fmax(s_remote.music_most, music);
  if (s_remote.frames % 300 == 0)
    sceClibPrintf("OTPV_BENCH remote at %d ms: lane %d us off, music %d us; so far lane %d to %d, music %d to %d; partner's delay %d ms\n", (int)g->song_ms, (int)(lane * 1000),
                  (int)(music * 1000), (int)(s_remote.lane_least * 1000), (int)(s_remote.lane_most * 1000), (int)(s_remote.music_least * 1000), (int)(s_remote.music_most * 1000),
                  (int)(r->delay_sec * 1000));
}

void bench_duo(OtpvGame* g, const char* args) {
  int port = 0;
  char way[8] = "";
  if (sscanf(args, "%d %7s", &port, way) < 1) return;
  static const RoomServices SITE = {.find = duel_find, .session = room_session, .stays = duel_stays, .signed_in = room_signed_in};
  snprintf(g_rooms, sizeof g_rooms, "http://127.0.0.1:%d", port);
  remote_use(&SITE);
  s_remote.by_script = 1;
  if (strcmp(way, "board")) game_open_remote(g);
}

void bench_plate(OtpvGame* g, const char* key) {
  const Plates* const ui = g->screen == OTPV_SCREEN_RESULT ? &g->remote.result : &g->remote.screen.ui;
  const int i = plates_find(ui, key);
  if (i < 0 || !ui->plates[i].enabled) { sceClibPrintf("OTPV_BENCH unexpected: no plate %s to press\n", key); return; }
  game_pointer(g, OTPV_POINTER_DOWN, (int)ui->plates[i].x, (int)ui->plates[i].y);
  game_pointer(g, OTPV_POINTER_UP, (int)ui->plates[i].x, (int)ui->plates[i].y);
}

int bench_partner(void) {
  const RemoteState* const s = remote_play_on() ? remote_play_now() : remote_look();
  return s && remote_partner(s) != NULL;
}

// What of the two is to be seen how long after the partner has come, line by line as it changes.
static void remote_arrives(const OtpvGame* g) {
  static double since;
  static int frames, was;
  const RemoteState* const s = remote_play_on() ? NULL : remote_look();
  const RemoteMember* const partner = s && g->screen == OTPV_SCREEN_REMOTE ? remote_partner(s) : NULL;
  if (!partner) { since = 0; return; }
  if (!since) since = grpc_now(), frames = 0, was = -1;
  if (++frames > 300) return;
  const int is = don3d_there(0) | don3d_there(1) << 1 | plate_there(1, plate_name(partner->name)) << 2 | (g->remote.there & 3) << 3 | g->cover << 5;
  if (is == was) return;
  was = is;
  sceClibPrintf("OTPV_BENCH arrival, frame %d after %d ms%s: own Don %s, partner's %s, plate %s, drawn %s\n", frames, (int)((grpc_now() - since) * 1000), g->cover ? " under the cover" : "",
                is & 1 ? "there" : "MISSING", is & 2 ? "there" : "not itself", is & 4 ? "there" : "not there", (const char* const[]){"nobody", "own", "partner", "both"}[is >> 3 & 3]);
}

static void remote_ended(void) {
  const RemoteOutcome* const o = remote_outcome();
  if (!o) s_remote.told = 0;
  if (!o || s_remote.told || !o->has_partner || !o->has_recounted) return;
  char differs[256];
  const int n = remote_differences(&o->partner, &o->recounted, differs, sizeof differs);
  s_remote.told = 1;
  sceClibPrintf("OTPV_BENCH remote round %d: own %d (%d/%d/%d, %d rolls), partner %d (%d/%d/%d, %d rolls), %d differences %s\n", o->round, o->own.score, o->own.good, o->own.ok, o->own.bad,
                o->own.rolls, o->partner.score, o->partner.good, o->partner.ok, o->partner.bad, o->partner.rolls, n, differs);
}

uint32_t bench_remote_frame(OtpvGame* g) {
  if (s_remote.by_script) {
    remote_ended();
    remote_arrives(g);
    if (g->screen != OTPV_SCREEN_PLAY) return 0;
    remote_clocks(g);
    s_remote.drawn_at = g->told_sec;
    return duel_strikes(g, 1);
  }
  if (!s_remote.on) return 0;
  const int free = g->screen == OTPV_SCREEN_SELECT && !g->cover;
  if (!remote_play_on()) {
    const RemoteState* const s = remote_look();
    RemoteEvent e;
    while (remote_take(&e)) sceClibPrintf("OTPV_BENCH remote: event %d %s\n", e.kind, e.code);
    if (s->status == REMOTE_OUT) return s_remote.on = 0, sceClibPrintf("OTPV_BENCH remote: out, %s\n", s->code), 0;
    if (free && !remote_play_launch(g, s, OTPV_SCREEN_SELECT)) duel_room(&s_remote.player, s);
  } else if (free) {
    remote_play_launch(g, NULL, OTPV_SCREEN_SELECT);
  }
  remote_ended();
  if (g->screen != OTPV_SCREEN_PLAY) return 0;
  remote_clocks(g);
  s_remote.drawn_at = g->told_sec;
  return duel_strikes(g, 1);
}

#endif  // OTPV_BENCH
