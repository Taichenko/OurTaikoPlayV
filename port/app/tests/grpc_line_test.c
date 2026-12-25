// The gRPC client (grpc_line.c) against grpc_server.py, a server that shares nothing with nghttp2:
//   grpc_line_test <port> <TLS 1.2 port> <TLS 1.3 port> <TLS port without h2> <ca.pem> <another ca.pem>
// port/scripts/test.sh builds it and starts the servers (grpc_line_test.sh).
#include <arpa/inet.h>
#include <dirent.h>
#include <math.h>
#include <nghttp2/nghttp2.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

// Everything the client, nghttp2 and OpenSSL take, counted; and none of it when a test says so.
static atomic_long g_live, g_asked, g_fail_from, g_fail_to;
#define HEAD 16
static int fails(void) {
  const long n = atomic_fetch_add(&g_asked, 1) + 1;
  return n >= atomic_load(&g_fail_from) && n < atomic_load(&g_fail_to);
}
static void* t_malloc(size_t size) {
  char* p = fails() ? NULL : malloc(HEAD + size);
  if (!p) return NULL;
  *(size_t*)p = size;
  atomic_fetch_add(&g_live, (long)size);
  return p + HEAD;
}
static void* t_calloc(size_t n, size_t size) {
  void* p = t_malloc(n * size);
  return p ? memset(p, 0, n * size) : NULL;
}
static void t_free(void* at) {
  if (!at) return;
  char* p = (char*)at - HEAD;
  atomic_fetch_sub(&g_live, (long)*(size_t*)p);
  free(p);
}
static void* t_realloc(void* at, size_t size) {
  if (!at) return t_malloc(size);
  char* p = (char*)at - HEAD;
  const size_t before = *(size_t*)p;
  if (fails() || !(p = realloc(p, HEAD + size))) return NULL;
  *(size_t*)p = size;
  atomic_fetch_add(&g_live, (long)size - (long)before);
  return p + HEAD;
}
static void* ssl_malloc(size_t size, const char* file, int line) { return (void)file, (void)line, size ? t_malloc(size) : NULL; }
static void* ssl_realloc(void* at, size_t size, const char* file, int line) { return (void)file, (void)line, t_realloc(at, size); }
static void ssl_free(void* at, const char* file, int line) { (void)file, (void)line, t_free(at); }

#define malloc(size) t_malloc(size)
#define calloc(n, size) t_calloc(n, size)
#define realloc(at, size) t_realloc(at, size)
#define free(at) t_free(at)
#include "../src/grpc_line.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

#include "../src/pb.h"

#define CHECK(x) do { if (!(x)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define TEST "/test.v1.Test/"
#define TOKEN "test-session"
#define CLOCK_AHEAD_MS 1234567.0

static int g_ports[3], g_no_h2;  // plain, TLS 1.2, TLS 1.3
static const char* const OVER[] = {"", " over TLS 1.2", " over TLS 1.3"};
static X509_STORE *g_ca, *g_other_ca;
static X509_STORE* ca(void) { return g_ca; }
static X509_STORE* other_ca(void) { return g_other_ca; }
static X509_STORE* no_ca(void) { return NULL; }
static X509_STORE* read_ca(const char* path) {
  X509_STORE* store = X509_STORE_new();
  FILE* file = fopen(path, "r");
  X509* one = file ? PEM_read_X509(file, NULL, NULL, NULL) : NULL;
  CHECK(one && X509_STORE_add_cert(store, one));
  X509_free(one);
  fclose(file);
  return store;
}

static GrpcLineOptions options(int tls) {
  return (GrpcLineOptions){.host = "localhost", .port = g_ports[tls], .certificates = tls ? ca : NULL,
      .user_agent = "OurTaikoPlay/1.0 (PS Vita)", .connect_sec = 5, .ping_sec = 20, .ping_wait_sec = 10,
      .max_receive = 1 << 20, .max_send = 512 * 1024, .inbox_most = 256 * 1024};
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

// ---- LiveConnection.cs with duo.proto's messages and RemoteClock.cs, as much as a room needs: the line's own thread
// asks for the clock, and stamps what leaves and what arrives whatever the game's thread is busy with ----

#define LIVE_TRIPS 32
#define LIVE_WAITING 64  // pings that were not answered yet: 6 s of silence end the line long before

typedef struct {
  // Set before the line opens.
  int stream;               // grpc_stream_open gives 1 first
  double silence_sec;       // 6
  // The line's thread alone.
  double trips[LIVE_TRIPS], offsets[LIVE_TRIPS];
  struct { uint32_t id; double at; } sent[LIVE_WAITING];
  int count, pings, answered, heard, heard_before;
  uint32_t last_id;
  double looked, asked, silent;
  // For any thread to read.
  atomic_int measured;      // trips so far; from 5 on the difference is used
  _Atomic(double) offset_ms, round_trip_ms;
} Live;

#define PING_SEC 1.0  // RemoteMessages.PingSeconds, FastPings, LiveMessages.FastPingSeconds
#define FAST_PINGS 8
#define FAST_PING_SEC 0.2
#define TICK_SEC 0.1  // LiveConnection.TickMs
#define FASTEST 4     // RemoteClock.Fastest

enum { CLIENT_CLOCK = 13, SERVER_CLOCK = 8 };  // the numbers in the two oneofs

static void live_make(Live* l, double silence_sec) {
  memset(l, 0, sizeof *l);
  l->stream = 1;
  l->silence_sec = silence_sec;
}

// LiveConnection.PingAsync
static void live_work(void* user, GrpcLine* line, double now) {
  Live* l = (Live*)user;
  if (!l->looked) l->looked = now, l->asked = -INFINITY;
  const double passed = now - l->looked;
  if (passed < TICK_SEC) return;
  l->looked = now;
  if (!l->answered) return;
  if (now - l->asked >= (l->pings < FAST_PINGS ? FAST_PING_SEC : PING_SEC)) {
    uint8_t data[24];
    PbOut o = {data, 0, sizeof data, 0};
    l->asked = now;
    ++l->pings;
    const size_t at = pb_begin(&o, CLIENT_CLOCK);
    pb_int(&o, 1, ++l->last_id);
    pb_end(&o, at);
    grpc_send_here(line, l->stream, data, o.size);
  }
  // A tick that took long was the whole console standing still, not the line.
  l->silent = l->heard != l->heard_before ? 0 : l->silent + fmin(passed, TICK_SEC * 5);
  l->heard_before = l->heard;
  if (l->silent >= l->silence_sec) grpc_lose_here(line, "nothing was heard");
}

static int clock_message(const uint8_t* message, size_t size, uint32_t kind, uint32_t* id, double* server_ms) {
  PbIn in = pb_in(message, size);
  PbField f, g;
  if (!pb_next(&in, &f) || f.field != kind || f.wire != 2) return 0;
  *id = 0;
  *server_ms = 0;
  while (pb_next(&f.bytes, &g)) {
    if (g.field == 1 && g.wire == 0) *id = (uint32_t)g.number;
    if (g.field == 2 && g.wire == 1) *server_ms = pb_as_double(g.number);
  }
  return !f.bytes.bad;
}

static void live_leaving(void* user, int stream, const uint8_t* message, size_t size, double now) {
  Live* l = (Live*)user;
  uint32_t id;
  double unused;
  if (stream != l->stream || !clock_message(message, size, CLIENT_CLOCK, &id, &unused)) return;
  l->sent[id % LIVE_WAITING].id = id;
  l->sent[id % LIVE_WAITING].at = now;
}

// RemoteClock.Answered: the mean of the fastest trips' differences, and the shortest trip.
static void clock_answered(Live* l, uint32_t id, double server_ms, double now) {
  const int slot = (int)(id % LIVE_WAITING);
  if (!id || l->sent[slot].id != id || !isfinite(server_ms)) return;
  l->sent[slot].id = 0;
  const double at = l->sent[slot].at;
  l->trips[l->count % LIVE_TRIPS] = (now - at) * 1000;
  l->offsets[l->count % LIVE_TRIPS] = server_ms - (at + now) * 500;
  const int kept = ++l->count < LIVE_TRIPS ? l->count : LIVE_TRIPS;
  double sum = 0, shortest = INFINITY;
  int used = 0;
  uint32_t taken = 0;
  for (; used < FASTEST && used < kept; ++used) {
    int best = -1;
    // Of equal trips the older first, as OrderBy keeps them.
    for (int k = 0; k < kept; ++k) {
      const int i = (l->count - kept + k) % LIVE_TRIPS;
      if (!(taken >> i & 1) && (best < 0 || l->trips[i] < l->trips[best])) best = i;
    }
    taken |= 1u << best;
    sum += l->offsets[best];
    shortest = fmin(shortest, l->trips[best]);
  }
  atomic_store(&l->offset_ms, sum / used);
  atomic_store(&l->round_trip_ms, shortest);
  atomic_store(&l->measured, l->count);
}

static int live_arrived(void* user, int stream, const uint8_t* message, size_t size, double now) {
  Live* l = (Live*)user;
  uint32_t id;
  double server_ms;
  if (stream != l->stream) return 0;
  l->answered = 1;
  ++l->heard;
  if (!clock_message(message, size, SERVER_CLOCK, &id, &server_ms)) return 0;
  clock_answered(l, id, server_ms, now);
  return 1;
}

// ---- the tests ----

static void test_unary(int tls) {
  const GrpcLineOptions o = options(tls);
  const double began = grpc_now();
  GrpcLine* l = grpc_line_open(&o);
  int s = open_one(l, TEST "Unary", "abc", 3, 1);
  GrpcEvent e = message(l, s);
  CHECK(e.size == 3 && !memcmp(e.data, "cba", 3));
  const double first = grpc_now() - began;
  ending(l, s, GRPC_OK);
  s = open_one(l, TEST "Unary", "", 0, 1);  // an empty message is one too; the headers come from the table now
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
  int s = grpc_stream_open(l, TEST "Echo", "another");
  GrpcEvent e = ending(l, s, GRPC_UNAUTHENTICATED);
  CHECK(!strcmp(e.detail, "AUTH_REQUIRED") && !strcmp(grpc_code_of(e.status, e.detail), "AUTH_REQUIRED"));
  e = ending(l, grpc_stream_open(l, TEST "Deny", TOKEN), GRPC_UNAVAILABLE);
  CHECK(!strcmp(grpc_code_of(e.status, e.detail), "AUTH_UNAVAILABLE"));
  e = ending(l, grpc_stream_open(l, "/none.v1.None/Connect", TOKEN), GRPC_UNIMPLEMENTED);
  CHECK(!strcmp(e.detail, "unknown service: /none.v1.None/Connect"));  // percent-encoded on the way
  e = ending(l, open_one(l, "/ourtaiko.duo.v1.Duo/Connect", "\x12\0", 2, 0), GRPC_FAILED_PRECONDITION);
  grpc_line_close(l);
  // A message over the limit, and more streams than a line has.
  GrpcLineOptions small = o;
  small.max_send = 64 * 1024;
  l = grpc_line_open(&small);
  static uint8_t much[64 * 1024 + 1];
  s = open_one(l, TEST "Echo", much, sizeof much - 1, 0);
  CHECK(message(l, s).size == sizeof much - 1);
  grpc_send(l, s, much, sizeof much, 0);
  e = ending(l, s, GRPC_RESOURCE_EXHAUSTED);
  CHECK(!strcmp(grpc_code_of(e.status, e.detail), "TOO_MANY_MESSAGES"));
  for (int i = 0; i < GRPC_STREAMS; ++i) CHECK(message(l, open_one(l, TEST "Echo", "x", 1, 0)).size == 1);
  e = ending(l, grpc_stream_open(l, TEST "Echo", TOKEN), GRPC_UNAVAILABLE);
  CHECK(!strcmp(e.detail, "too many streams"));
  grpc_send(l, 0, "x", 1, 0);  // to a stream there was no memory for
  grpc_line_close(l);
  CHECK(!strcmp(grpc_code_of(GRPC_PERMISSION_DENIED, ""), "BANNED") && !strcmp(grpc_code_of(GRPC_UNIMPLEMENTED, ""), "NOT_AVAILABLE") &&
        !strcmp(grpc_code_of(GRPC_UNAVAILABLE, ""), "CONNECTION_LOST") && !strcmp(grpc_code_of(GRPC_INTERNAL, ""), "CONNECTION_LOST"));
  printf("ok refusals: UNAUTHENTICATED, UNAVAILABLE, UNIMPLEMENTED, FAILED_PRECONDITION with their details\n");
}

static void test_framing(void) {
  const GrpcLineOptions o = options(0);
  GrpcLine* l = grpc_line_open(&o);
  uint8_t ask[4];
  put32(ask, 5000);
  int s = open_one(l, TEST "Many", ask, 4, 0);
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
  int s = open_one(l, TEST "Big", ask, 4, 0);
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
  s = open_one(l, TEST "Upload", data, up, 0);
  e = message(l, s);
  CHECK(e.size == 32 && !memcmp(e.data, digest, 32));
  ending(l, s, GRPC_OK);
  free(data);
  const double sent = grpc_now() - began;

  put32(ask, 2 << 20);
  for (int i = 0; i < 8; ++i) {  // often enough to use the connection's window up, were what is dropped not given back
    s = open_one(l, TEST "Big", ask, 4, 0);
    ending(l, s, GRPC_RESOURCE_EXHAUSTED);
  }
  s = open_one(l, TEST "Unary", "x", 1, 1);  // and the line is as good as before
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
  enum { MESSAGES = 1000, SIZE = 4096 };
  uint8_t ask[8];
  put32(ask, MESSAGES);
  put32(ask + 4, SIZE);
  const int s = open_one(l, TEST "Flood", ask, 8, 0);
  usleep(1300000);
  GrpcLineStats stats;
  grpc_line_stats(l, &stats);
  CHECK(stats.inbox_bytes < o.inbox_most + 256 * 1024 + SIZE);
  for (uint32_t i = 0; i < MESSAGES; ++i) {
    const GrpcEvent e = message(l, s);
    CHECK(e.size == SIZE && get32(e.data) == i && e.data[SIZE - 1] == pattern(SIZE - 1, SIZE));
  }
  const GrpcEvent e = message(l, s);
  const uint32_t left = get32(e.data), starved = get32(e.data + 4);
  CHECK(left < 600 * 1024 && starved > 0);
  ending(l, s, GRPC_OK);
  grpc_line_close(l);
  printf("ok held back: of %d KB the server got %u KB out while nobody took any; %zu KB waited here\n", MESSAGES * SIZE / 1024, left / 1024, stats.inbox_bytes / 1024);
}

static void test_endings(void) {
  GrpcLineOptions o = options(0);
  GrpcLine* l = grpc_line_open(&o);
  // One stream is reset, the other on the same connection goes on (GrpcLine is shared in world mode).
  const int a = open_one(l, TEST "Echo", "a", 1, 0);
  CHECK(message(l, a).size == 1);
  const int b = open_one(l, TEST "Reset", "b", 1, 0);
  CHECK(message(l, b).size == 1);
  GrpcEvent e = ending(l, b, GRPC_RESOURCE_EXHAUSTED);
  printf("ok RST_STREAM: %s\n", e.detail);
  grpc_send(l, a, "more", 4, 0);
  CHECK(message(l, a).size == 4);
  grpc_stream_close(l, a);  // our own RST_STREAM
  ending(l, a, GRPC_CANCELLED);

  // GOAWAY that lets this stream finish; no other one begins.
  const int c = open_one(l, TEST "GoAway", "c", 1, 0);
  CHECK(message(l, c).size == 1);
  CHECK(message(l, c).size == 7);
  const int d = grpc_stream_open(l, TEST "Echo", TOKEN);
  e = ending(l, d, GRPC_UNAVAILABLE);
  printf("ok GOAWAY: a new stream: %s; ", e.detail);
  CHECK(message(l, c).size == 7);
  CHECK(message(l, c).size == 7);
  ending(l, c, GRPC_OK);
  e = ending(l, grpc_stream_open(l, TEST "Echo", TOKEN), GRPC_UNAVAILABLE);
  printf("the one before it ended by itself, then: %s\n", e.detail);
  grpc_line_close(l);

  l = grpc_line_open(&o);
  e = ending(l, open_one(l, TEST "GoAwayLost", "x", 1, 0), GRPC_UNAVAILABLE);
  printf("ok GOAWAY past this stream: %s\n", e.detail);
  grpc_line_close(l);

  l = grpc_line_open(&o);
  const int f = open_one(l, TEST "Cut", "x", 1, 0);
  const double from = message(l, f).at;
  e = ending(l, f, GRPC_UNAVAILABLE);
  CHECK(!strcmp(grpc_code_of(e.status, e.detail), "CONNECTION_LOST"));
  printf("ok cut: %s, %.0f ms after the server did it\n", e.detail, (e.at - from) * 1000 - 50);
  ending(l, grpc_stream_open(l, TEST "Echo", TOKEN), GRPC_UNAVAILABLE);  // told at once, not left waiting
  grpc_line_close(l);

  o.ping_sec = 0.3;
  o.ping_wait_sec = 0.5;
  l = grpc_line_open(&o);
  const int g = open_one(l, TEST "Echo", "x", 1, 0);
  CHECK(message(l, g).size == 1);
  usleep(1500000);  // pings that are answered keep it
  grpc_send(l, g, "still", 5, 0);
  CHECK(message(l, g).size == 5);
  const int h = open_one(l, TEST "Mute", "x", 1, 0);
  const double silent = message(l, h).at;
  e = next(l, 3);
  CHECK(e.ended && e.status == GRPC_UNAVAILABLE);
  printf("ok silence: %s, %.2f s after (ping every 0.3 s, 0.5 s to answer)\n", e.detail, e.at - silent);
  grpc_line_close(l);
}

static void test_trust(void) {
  static const struct { const char* what; X509_STORE* (*ca)(void); int old; const char *host, *why; } CASES[] = {
      {"another authority", other_ca, 0, "localhost", "TLS: "}, {"another name", ca, 0, "127.0.0.1", "TLS: "},
      {"no h2", ca, 1, "localhost", "the server does not speak HTTP/2 here"}, {"no certificates", no_ca, 0, "localhost", "TLS: no certificates"}};
  for (int i = 0; i < 4; ++i) {
    GrpcLineOptions o = options(1);
    o.certificates = CASES[i].ca;
    if (CASES[i].old) o.port = g_no_h2;
    o.host = CASES[i].host;
    GrpcLine* l = grpc_line_open(&o);
    const GrpcEvent e = ending(l, open_one(l, TEST "Unary", "x", 1, 1), GRPC_UNAVAILABLE);
    CHECK(!strncmp(e.detail, CASES[i].why, strlen(CASES[i].why)));
    printf("ok refused, %s: %s\n", CASES[i].what, e.detail);
    grpc_line_close(l);
  }
  GrpcLineOptions o = options(0);
  o.port = 9;  // nobody listens there
  GrpcLine* l = grpc_line_open(&o);
  ending(l, open_one(l, TEST "Unary", "x", 1, 1), GRPC_UNAVAILABLE);
  grpc_line_close(l);
}

// A server that takes the connection and says nothing: the time runs out, or whoever opened it has no patience.
static void test_waiting(void) {
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t size = sizeof at;
  const int listener = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(!bind(listener, (struct sockaddr*)&at, size) && !listen(listener, 4) && !getsockname(listener, (struct sockaddr*)&at, &size));
  GrpcLineOptions o = options(1);
  o.port = ntohs(at.sin_port);
  o.connect_sec = 0.4;
  double from = grpc_now();
  GrpcLine* l = grpc_line_open(&o);
  const GrpcEvent e = ending(l, open_one(l, TEST "Unary", "x", 1, 1), GRPC_UNAVAILABLE);
  CHECK(!strcmp(e.detail, "TLS: no answer") && e.at - from > 0.39 && e.at - from < 1.5);
  grpc_line_close(l);
  o.connect_sec = 30;
  l = grpc_line_open(&o);
  const int s = open_one(l, TEST "Unary", "x", 1, 1);
  usleep(100000);
  from = grpc_now();
  grpc_line_end(l);  // and the game goes on meanwhile
  while (!grpc_line_ended(l)) usleep(200);
  const double took = grpc_now() - from;
  CHECK(took < 0.5);
  ending(l, s, GRPC_UNAVAILABLE);
  grpc_line_close(l);
  close(listener);
  printf("ok waiting: a handshake nobody answers ends after its 0.4 s, or %.1f ms after it is given up\n", took * 1000);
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

static int threads(void) {
#ifdef __APPLE__
  thread_act_array_t list;
  mach_msg_type_number_t n = 0;
  CHECK(task_threads(mach_task_self(), &list, &n) == KERN_SUCCESS);
  for (unsigned i = 0; i < n; ++i) mach_port_deallocate(mach_task_self(), list[i]);
  vm_deallocate(mach_task_self(), (vm_address_t)list, n * sizeof *list);
  return (int)n;
#else
  int n = 0;
  DIR* d = opendir("/proc/self/task");
  for (const struct dirent* e; (e = readdir(d));) n += e->d_name[0] != '.';
  closedir(d);
  return n;
#endif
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
    const int s = open_one(l, TEST "Echo", "x", 1, 0);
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

// A thread that was joined is still counted for a moment, where the machine is busy.
static int threads_left(void) {
  int least = threads();
  for (int i = 0; i < 20; ++i) {
    usleep(10000);
    const int n = threads();
    if (n < least) least = n;
  }
  return least;
}

// Used and closed 50 times, three lines at once: as many threads, files and bytes as before.
static void test_again(void) {
  int threads_before = 0, files = 0, most_threads = 0;
  long bytes = 0, most = 0;
  for (int round = -2; round < 50; ++round) {
    if (!round) threads_before = threads_left(), files = files_open(), bytes = atomic_load(&g_live);  // what OpenSSL keeps once it is used is there now
    GrpcLine* l[3];
    int s[3];
    for (int i = 0; i < 3; ++i) {
      const GrpcLineOptions o = options(i);
      CHECK((l[i] = grpc_line_open(&o)));
      s[i] = open_one(l[i], TEST "Echo", "hello", 5, 0);
    }
    for (int i = 0; i < 3; ++i) CHECK(message(l[i], s[i]).size == 5);
    if (threads() > most_threads) most_threads = threads();
    if (atomic_load(&g_live) > most) most = atomic_load(&g_live);
    for (int i = 0; i < 3; ++i) grpc_line_close(l[i]);
  }
  const int threads_after = threads_left();
  printf("50 times: threads %d, %d, %d after; files %d, %d after; bytes %ld, %ld at most, %ld after\n", threads_before, most_threads, threads_after, files, files_open(),
         bytes, most, atomic_load(&g_live));
  CHECK(files_open() == files && atomic_load(&g_live) == bytes);
  CHECK(threads_after == threads_before);
  printf("ok again: 50 times three lines at once, nothing of them left\n");
}

// Memory that is not there, once or from then on: the line may be lost, but every stream comes to its end, and nothing
// is left of it.
static void test_no_memory(int tls) {
  GrpcLineOptions o = options(tls);
  o.connect_sec = 2;
  int tried = 0, lost = 0, none = 0;
  const long before = atomic_load(&g_live);
  for (int on = 0; on < 2; ++on)
    for (long n = 1, over = 0; !over; n += tls ? 1 + n / 12 : 1 + n / 200) {
      atomic_store(&g_asked, 0);
      atomic_store(&g_fail_to, on ? 1L << 40 : n + 1);
      atomic_store(&g_fail_from, n);
      ++tried;
      GrpcLine* l = grpc_line_open(&o);
      const int s = l ? open_one(l, TEST "Unary", "abc", 3, 1) : 0;
      if (!s) ++none;
      else {
        GrpcEvent e = next(l, 10);
        if (!e.ended) { CHECK(e.size == 3); e = next(l, 10); }
        CHECK(e.ended && e.stream == s);
        if (e.status != GRPC_OK) ++lost;
      }
      grpc_line_close(l);
      over = atomic_load(&g_asked) < n;
      atomic_store(&g_fail_from, 1L << 40);
    }
  const GrpcLineOptions good = options(tls);
  GrpcLine* l = grpc_line_open(&good);
  CHECK(message(l, open_one(l, TEST "Unary", "abc", 3, 1)).size == 3);
  grpc_line_close(l);
  printf("ok no memory%s: %d runs, of them %d without a line or a stream, %d lost; %ld bytes left\n", OVER[tls], tried, none, lost, atomic_load(&g_live) - before);
  CHECK(atomic_load(&g_live) == before);
}

int main(int argc, char** argv) {
  CHECK(argc == 7);
  atomic_store(&g_fail_from, 1L << 40);
  CHECK(CRYPTO_set_mem_functions(ssl_malloc, ssl_realloc, ssl_free));
  for (int i = 0; i < 3; ++i) g_ports[i] = atoi(argv[1 + i]);
  g_no_h2 = atoi(argv[4]);
  g_ca = read_ca(argv[5]);
  g_other_ca = read_ca(argv[6]);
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
  test_waiting();
  test_closing();
  test_again();
  test_no_memory(0);
  test_no_memory(1);
  X509_STORE_free(g_ca);
  X509_STORE_free(g_other_ca);
  printf("all passed\n");
  return 0;
}
