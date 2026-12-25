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

#endif  // OTPV_BENCH
