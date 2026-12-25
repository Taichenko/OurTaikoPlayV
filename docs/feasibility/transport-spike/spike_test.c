// The client against fake_server.py: spike_test <port> <TLS 1.2 port> <TLS 1.3 port> <TLS port without h2> <ca.pem> <another ca.pem>
#include <dirent.h>
#include <math.h>
#include <openssl/sha.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "grpc_line.h"
#include "live.h"
#include "pb.h"

#define CHECK(x) do { if (!(x)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define SPIKE "/spike.v1.Spike/"
#define TOKEN "test-session"
#define CLOCK_AHEAD_MS 1234567.0

static int g_ports[3], g_no_h2;  // plain, TLS 1.2, TLS 1.3
static const char* const OVER[] = {"", " over TLS 1.2", " over TLS 1.3"};
static const char *g_ca, *g_other_ca;

static GrpcLineOptions options(int tls) {
  return (GrpcLineOptions){.host = "localhost", .port = g_ports[tls], .ca_file = tls ? g_ca : NULL,
      .user_agent = "OurTaikoPlay/1.0 (PS Vita)", .connect_sec = 5, .ping_sec = 20, .ping_wait_sec = 10,
      .max_receive = 1 << 20, .inbox_most = 256 * 1024};
}

static GrpcEvent next(GrpcLine* l, double sec) {
  GrpcEvent e;
  for (const double by = grpc_now() + sec; grpc_now() < by; usleep(500))
    if (grpc_take(l, &e)) return e;
  printf("FAILED: nothing came in %.1f s\n", sec);
  exit(1);
}
static GrpcEvent message(GrpcLine* l, int stream) {
  const GrpcEvent e = next(l, 10);
  if (e.ended) printf("ended: %d %s\n", e.status, e.detail);
  CHECK(!e.ended && e.stream == stream);
  return e;
}
static GrpcEvent ending(GrpcLine* l, int stream, int status) {
  const GrpcEvent e = next(l, 10);
  if (!e.ended || e.status != status) printf("ended %d: %d %s\n", e.ended, e.status, e.detail);
  CHECK(e.ended && e.stream == stream && e.status == status);
  return e;
}
static int open_one(GrpcLine* l, const char* path, const void* first, size_t size, int last) {
  const int s = grpc_stream_open(l, path, TOKEN);
  grpc_send(l, s, first, size, last);
  return s;
}
static void put32(uint8_t* to, uint32_t v) { for (int i = 0; i < 4; ++i) to[i] = (uint8_t)(v >> (8 * i)); }
static uint32_t get32(const uint8_t* from) { return from[0] | from[1] << 8 | from[2] << 16 | (uint32_t)from[3] << 24; }
static uint8_t pattern(size_t i, size_t size) { return (uint8_t)((uint32_t)i * (uint32_t)i * 31 + (uint32_t)i * 7 + (uint32_t)size); }

static void test_unary(int tls) {
  const GrpcLineOptions o = options(tls);
  const double began = grpc_now();
  GrpcLine* l = grpc_line_open(&o);
  int s = open_one(l, SPIKE "Unary", "abc", 3, 1);
  GrpcEvent e = message(l, s);
  CHECK(e.size == 3 && !memcmp(e.data, "cba", 3));
  const double first = grpc_now() - began;
  ending(l, s, GRPC_OK);
  s = open_one(l, SPIKE "Unary", "", 0, 1);  // an empty message is one too; the headers come from the table now
  CHECK(message(l, s).size == 0);
  ending(l, s, GRPC_OK);
  GrpcLineStats stats;
  grpc_line_stats(l, &stats);
  grpc_line_close(l);
  printf("ok unary%s: %.1f ms from nothing to the answer%s%s\n", OVER[tls], first * 1000, tls ? ", " : "", stats.tls);
}

static void test_refusals(void) {
  const GrpcLineOptions o = options(0);
  GrpcLine* l = grpc_line_open(&o);
  int s = grpc_stream_open(l, SPIKE "Echo", "another");
  GrpcEvent e = ending(l, s, GRPC_UNAUTHENTICATED);
  CHECK(!strcmp(e.detail, "AUTH_REQUIRED") && !strcmp(grpc_code_of(e.status, e.detail), "AUTH_REQUIRED"));
  e = ending(l, grpc_stream_open(l, SPIKE "Deny", TOKEN), GRPC_UNAVAILABLE);
  CHECK(!strcmp(grpc_code_of(e.status, e.detail), "AUTH_UNAVAILABLE"));
  e = ending(l, grpc_stream_open(l, "/none.v1.None/Connect", TOKEN), GRPC_UNIMPLEMENTED);
  CHECK(!strcmp(e.detail, "unknown service: /none.v1.None/Connect"));  // percent-encoded on the way
  e = ending(l, open_one(l, "/ourtaiko.duo.v1.Duo/Connect", "\x12\0", 2, 0), GRPC_FAILED_PRECONDITION);
  grpc_line_close(l);
  printf("ok refusals: UNAUTHENTICATED, UNAVAILABLE, UNIMPLEMENTED, FAILED_PRECONDITION with their details\n");
}

static void test_framing(void) {
  const GrpcLineOptions o = options(0);
  GrpcLine* l = grpc_line_open(&o);
  uint8_t ask[4];
  put32(ask, 5000);
  int s = open_one(l, SPIKE "Many", ask, 4, 0);
  for (int i = 0; i < 5000; ++i) {
    char want[16];
    const GrpcEvent e = message(l, s);
    CHECK(e.size == (size_t)snprintf(want, sizeof want, "%d", i) && !memcmp(e.data, want, e.size));
  }
  ending(l, s, GRPC_OK);
  grpc_line_close(l);
  printf("ok framing: 5000 messages in frames of 101 bytes, HEADERS cut by CONTINUATION\n");
}

static void test_flow(int tls) {
  GrpcLineOptions o = options(tls);
  GrpcLine* l = grpc_line_open(&o);
  const size_t size = (1 << 20) - 17;  // MaxReceiveMessageSize is 1 MB
  uint8_t ask[8];
  put32(ask, (uint32_t)size);
  double began = grpc_now();
  int s = open_one(l, SPIKE "Big", ask, 4, 0);
  GrpcEvent e = message(l, s);
  CHECK(e.size == size);
  for (size_t i = 0; i < size; ++i) CHECK(e.data[i] == pattern(i, size));
  ending(l, s, GRPC_OK);
  const double down = grpc_now() - began;

  // RemoteTransport.MaxSendBytes, to a server that opens its window by 3000 bytes at a time.
  const size_t up = 512 * 1024;
  uint8_t* data = malloc(up);
  uint8_t digest[32];
  for (size_t i = 0; i < up; ++i) data[i] = pattern(i, up);
  SHA256(data, up, digest);
  began = grpc_now();
  s = open_one(l, SPIKE "Upload", data, up, 0);
  e = message(l, s);
  CHECK(e.size == 32 && !memcmp(e.data, digest, 32));
  ending(l, s, GRPC_OK);
  free(data);
  const double sent = grpc_now() - began;

  put32(ask, 2 << 20);
  for (int i = 0; i < 8; ++i) {  // often enough to use the connection's window up, were what is dropped not given back
    s = open_one(l, SPIKE "Big", ask, 4, 0);
    ending(l, s, GRPC_RESOURCE_EXHAUSTED);
  }
  s = open_one(l, SPIKE "Unary", "x", 1, 1);  // and the line is as good as before
  CHECK(message(l, s).size == 1);
  ending(l, s, GRPC_OK);
  GrpcLineStats stats;
  grpc_line_stats(l, &stats);
  grpc_line_close(l);
  printf("ok flow control%s: 1 MB down in %.0f ms, 512 KB up through windows of 3000 in %.0f ms, 2 MB refused 8 times; nghttp2 held %zu KB at most\n",
         OVER[tls], down * 1000, sent * 1000, stats.h2_most / 1024);
}

// Nobody takes what arrives: the server is held back by the window, and the memory with it.
static void test_backpressure(void) {
  const GrpcLineOptions o = options(0);
  GrpcLine* l = grpc_line_open(&o);
  enum { COUNT = 1000, SIZE = 4096 };
  uint8_t ask[8];
  put32(ask, COUNT);
  put32(ask + 4, SIZE);
  const int s = open_one(l, SPIKE "Flood", ask, 8, 0);
  usleep(1300000);
  GrpcLineStats stats;
  grpc_line_stats(l, &stats);
  CHECK(stats.inbox_bytes < o.inbox_most + 256 * 1024 + SIZE);
  for (uint32_t i = 0; i < COUNT; ++i) {
    const GrpcEvent e = message(l, s);
    CHECK(e.size == SIZE && get32(e.data) == i && e.data[SIZE - 1] == pattern(SIZE - 1, SIZE));
  }
  const GrpcEvent e = message(l, s);
  const uint32_t left = get32(e.data), starved = get32(e.data + 4);
  CHECK(left < 600 * 1024 && starved > 0);
  ending(l, s, GRPC_OK);
  grpc_line_close(l);
  printf("ok held back: of %d KB the server got %u KB out while nobody took any; %zu KB waited here\n", COUNT * SIZE / 1024, left / 1024, stats.inbox_bytes / 1024);
}

static void test_endings(void) {
  GrpcLineOptions o = options(0);
  GrpcLine* l = grpc_line_open(&o);
  // One stream is reset, the other on the same connection goes on (GrpcLine is shared in world mode).
  const int a = open_one(l, SPIKE "Echo", "a", 1, 0);
  CHECK(message(l, a).size == 1);
  const int b = open_one(l, SPIKE "Reset", "b", 1, 0);
  CHECK(message(l, b).size == 1);
  GrpcEvent e = ending(l, b, GRPC_RESOURCE_EXHAUSTED);
  printf("ok RST_STREAM: %s\n", e.detail);
  grpc_send(l, a, "more", 4, 0);
  CHECK(message(l, a).size == 4);
  grpc_stream_close(l, a);  // our own RST_STREAM
  ending(l, a, GRPC_CANCELLED);

  // GOAWAY that lets this stream finish; no other one begins.
  const int c = open_one(l, SPIKE "GoAway", "c", 1, 0);
  CHECK(message(l, c).size == 1);
  CHECK(message(l, c).size == 7);
  const int d = grpc_stream_open(l, SPIKE "Echo", TOKEN);
  e = ending(l, d, GRPC_UNAVAILABLE);
  printf("ok GOAWAY: a new stream: %s; ", e.detail);
  CHECK(message(l, c).size == 7);
  CHECK(message(l, c).size == 7);
  ending(l, c, GRPC_OK);
  e = ending(l, grpc_stream_open(l, SPIKE "Echo", TOKEN), GRPC_UNAVAILABLE);
  printf("the one before it ended by itself, then: %s\n", e.detail);
  grpc_line_close(l);

  l = grpc_line_open(&o);
  e = ending(l, open_one(l, SPIKE "GoAwayLost", "x", 1, 0), GRPC_UNAVAILABLE);
  printf("ok GOAWAY past this stream: %s\n", e.detail);
  grpc_line_close(l);

  l = grpc_line_open(&o);
  const int f = open_one(l, SPIKE "Cut", "x", 1, 0);
  const double from = message(l, f).at;
  e = ending(l, f, GRPC_UNAVAILABLE);
  CHECK(!strcmp(grpc_code_of(e.status, e.detail), "CONNECTION_LOST"));
  printf("ok cut: %s, %.0f ms after the server did it\n", e.detail, (e.at - from) * 1000 - 50);
  ending(l, grpc_stream_open(l, SPIKE "Echo", TOKEN), GRPC_UNAVAILABLE);  // told at once, not left waiting
  grpc_line_close(l);

  o.ping_sec = 0.3;
  o.ping_wait_sec = 0.5;
  l = grpc_line_open(&o);
  const int g = open_one(l, SPIKE "Echo", "x", 1, 0);
  CHECK(message(l, g).size == 1);
  usleep(1500000);  // pings that are answered keep it
  grpc_send(l, g, "still", 5, 0);
  CHECK(message(l, g).size == 5);
  const int h = open_one(l, SPIKE "Mute", "x", 1, 0);
  const double silent = message(l, h).at;
  e = next(l, 3);
  CHECK(e.ended && e.status == GRPC_UNAVAILABLE);
  printf("ok silence: %s, %.2f s after (ping every 0.3 s, 0.5 s to answer)\n", e.detail, e.at - silent);
  grpc_line_close(l);
}

static void test_trust(void) {
  static const struct { const char* what; int other_ca, old; const char* host; } CASES[] = {
      {"another authority", 1, 0, "localhost"}, {"another name", 0, 0, "127.0.0.1"}, {"no h2", 0, 1, "localhost"}};
  for (int i = 0; i < 3; ++i) {
    GrpcLineOptions o = options(1);
    if (CASES[i].other_ca) o.ca_file = g_other_ca;
    if (CASES[i].old) o.port = g_no_h2;
    o.host = CASES[i].host;
    GrpcLine* l = grpc_line_open(&o);
    const GrpcEvent e = ending(l, open_one(l, SPIKE "Unary", "x", 1, 1), GRPC_UNAVAILABLE);
    printf("ok refused, %s: %s\n", CASES[i].what, e.detail);
    grpc_line_close(l);
  }
  GrpcLineOptions o = options(0);
  o.port = 9;  // nobody listens there
  GrpcLine* l = grpc_line_open(&o);
  ending(l, open_one(l, SPIKE "Unary", "x", 1, 1), GRPC_UNAVAILABLE);
  grpc_line_close(l);
}

static int by_size(const void* a, const void* b) { return (*(const double*)a > *(const double*)b) - (*(const double*)a < *(const double*)b); }

// A room of remote play as one player sees it: 60 frames a second, batches as RemoteLink sends them.
static void test_duo(int tls, double seconds) {
  static Live live;
  live_make(&live, 6);
  GrpcLineOptions o = options(tls);
  o.work = live_work;
  o.leaving = live_leaving;
  o.arrived = live_arrived;
  o.user = &live;
  struct rusage before, after;
  getrusage(RUSAGE_SELF, &before);
  const double began = grpc_now();
  GrpcLine* l = grpc_line_open(&o);
  uint8_t data[4096];
  PbOut m = {data, 0, sizeof data, 0};
  size_t at = pb_begin(&m, 1);       // join
  pb_end(&m, pb_begin(&m, 2));       // create_private
  pb_int(&m, 5, 1);
  pb_int(&m, 6, 1);
  pb_end(&m, at);
  const int s = open_one(l, "/ourtaiko.duo.v1.Duo/Connect", data, m.size, 0);
  int welcome = 0, room = 0, acked = 0, batch = 0;
  double ready = 0, worst = 0;
  static double sent_at[4096], took[4096];
  for (int frame = 0; grpc_now() - began < seconds; ++frame) {
    GrpcEvent e;
    while (grpc_take(l, &e)) {
      CHECK(!e.ended);
      PbIn in = pb_in(e.data, e.size);
      PbField f, g;
      CHECK(pb_next(&in, &f));
      if (f.field == 1) ++welcome;
      if (f.field == 2) ++room;
      if (f.field == 5)
        while (pb_next(&f.bytes, &g))
          if (g.field == 2) {
            CHECK((int)g.number == ++acked);
            took[acked - 1] = (e.at - sent_at[acked]) * 1000;
          }
      CHECK(!in.bad);
    }
    if (atomic_load(&live.measured) >= 5) {
      if (!ready) ready = grpc_now() - began;
      worst = fmax(worst, fabs(atomic_load(&live.offset_ms) - CLOCK_AHEAD_MS));
    }
    if (room && (frame % 6 == 0 || frame % 7 == 0)) {  // progress alone, or a strike
      m.size = 0;
      at = pb_begin(&m, 9);
      pb_text(&m, 1, "0123456789abcdef0123456789abcdef");
      pb_int(&m, 2, ++batch);
      if (frame % 7 == 0) {
        const size_t times = pb_begin(&m, 3);
        pb_fixed(&m, frame * 16.625);
        pb_end(&m, times);
        pb_bytes(&m, 4, "\1", 1);
      }
      pb_double(&m, 5, frame * 1000.0 / 60);
      pb_end(&m, at);
      CHECK(!m.full && batch < 4096);
      sent_at[batch] = grpc_now();
      grpc_send(l, s, data, m.size, 0);
    }
    usleep(frame == 100 ? 1000000 : 16000);  // once the game's thread stands still, as in a loading
  }
  GrpcLineStats stats;
  grpc_line_stats(l, &stats);
  getrusage(RUSAGE_SELF, &after);
  const int trips = atomic_load(&live.measured);
  m.size = 0;
  pb_end(&m, pb_begin(&m, 2));  // leave
  grpc_send(l, s, data, m.size, 0);
  GrpcEvent e;
  do e = next(l, 3); while (!e.ended);
  CHECK(e.status == GRPC_OK && welcome == 1 && room == 1 && acked > 0 && trips >= 8);
  grpc_line_close(l);
  const double used = (double)(after.ru_utime.tv_sec - before.ru_utime.tv_sec + after.ru_stime.tv_sec - before.ru_stime.tv_sec) * 1000 +
                      (double)(after.ru_utime.tv_usec - before.ru_utime.tv_usec + after.ru_stime.tv_usec - before.ru_stime.tv_usec) / 1000;
  qsort(took, (size_t)acked, sizeof *took, by_size);
  printf("ok duo%s: %d batches in %.0f s, answered after %.1f ms (median), %.1f (95%%), %.1f at most; the clock ready at %.2f s, %d trips, shortest %.2f ms, never "
         "more than %.3f ms wrong; %d turns, %.0f ms of processor, nghttp2 held %zu KB at most\n",
         OVER[tls], acked, seconds, took[acked / 2], took[acked * 95 / 100], took[acked - 1], ready, trips, atomic_load(&live.round_trip_ms), worst, stats.turns, used, stats.h2_most / 1024);
  CHECK(worst < 5);
}

static int files_open(void) {
  int n = 0;
  DIR* d = opendir("/dev/fd");
  while (readdir(d)) ++n;
  closedir(d);
  return n;
}

// Opened and closed at any moment: the thread ends, the socket goes, nobody waits long.
static void test_closing(void) {
  const int files = files_open();
  double longest = 0;
  for (int i = 0; i < 60; ++i) {
    GrpcLineOptions o = options(i % 3);
    GrpcLine* l = grpc_line_open(&o);
    const int s = open_one(l, SPIKE "Echo", "x", 1, 0);
    usleep((useconds_t)(i * 300));
    if (i % 4 == 0) grpc_stream_close(l, s);
    const double from = grpc_now();
    grpc_line_close(l);
    longest = fmax(longest, grpc_now() - from);
  }
  CHECK(files_open() == files);
  CHECK(longest < 0.5);
  printf("ok closing: 60 lines, in the middle of anything; %.1f ms at most, no file left open\n", longest * 1000);
}

int main(int argc, char** argv) {
  CHECK(argc == 7);
  for (int i = 0; i < 3; ++i) g_ports[i] = atoi(argv[1 + i]);
  g_no_h2 = atoi(argv[4]);
  g_ca = argv[5];
  g_other_ca = argv[6];
  setvbuf(stdout, NULL, _IOLBF, 0);
  for (int tls = 0; tls < 3; ++tls) test_unary(tls);
  test_refusals();
  test_framing();
  for (int tls = 0; tls < 3; ++tls) test_flow(tls);
  test_backpressure();
  test_endings();
  test_trust();
  test_duo(0, 4);
  test_duo(2, 8);
  test_closing();
  printf("all passed\n");
  return 0;
}
