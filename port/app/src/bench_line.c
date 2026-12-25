#include "bench_vita.h"

#ifdef OTPV_BENCH

#include <malloc.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>

#include "grpc_line.h"
#include "multi.h"
#include "room_link.h"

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

#endif  // OTPV_BENCH
