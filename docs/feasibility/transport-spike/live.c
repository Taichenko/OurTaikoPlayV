#include "live.h"

#include <math.h>
#include <string.h>

#include "pb.h"

#define PING_SEC 1.0  // RemoteMessages.PingSeconds, FastPings, LiveMessages.FastPingSeconds
#define FAST_PINGS 8
#define FAST_PING_SEC 0.2
#define TICK_SEC 0.1  // LiveConnection.TickMs
#define FASTEST 4     // RemoteClock.Fastest

enum { CLIENT_CLOCK = 13, SERVER_CLOCK = 8 };  // the numbers in the two oneofs

void live_make(Live* l, double silence_sec) {
  memset(l, 0, sizeof *l);
  l->stream = 1;
  l->silence_sec = silence_sec;
}

double live_to_local(const Live* l, double server_ms) { return (server_ms - atomic_load(&l->offset_ms)) / 1000; }

// LiveConnection.PingAsync
void live_work(void* user, GrpcLine* line, double now) {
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

void live_leaving(void* user, int stream, const uint8_t* message, size_t size, double now) {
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

int live_arrived(void* user, int stream, const uint8_t* message, size_t size, double now) {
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
