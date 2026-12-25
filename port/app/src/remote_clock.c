#include "remote_clock.h"

#include <math.h>
#include <string.h>

// Products stand in statements of their own: a compiler may fuse one with the sum it is in, which rounds otherwise than
// upstream does.

#define FASTEST 4  // RemoteClock.cs:16
#define ENOUGH 5   // :18
#define TICK_SEC 0.1       // LiveConnection.cs:39
#define FAST_PING_SEC 0.2  // :17

static void tell(double* to, double value) { __atomic_store(to, &value, __ATOMIC_RELEASE); }
static double told(const double* from) {
  double value;
  __atomic_load(from, &value, __ATOMIC_ACQUIRE);
  return value;
}

void remote_clock_make(RemoteClock* c, int kept) {
  memset(c, 0, sizeof *c);
  c->kept = kept < 1 ? 1 : kept > REMOTE_TRIPS ? REMOTE_TRIPS : kept;
}

uint32_t remote_clock_next_id(RemoteClock* c) { return ++c->last_id; }

void remote_clock_sent(RemoteClock* c, uint32_t id, double now) {
  c->sent[id % REMOTE_WAITING].id = id;
  c->sent[id % REMOTE_WAITING].at = now;
}

void remote_clock_forget(RemoteClock* c) { memset(c->sent, 0, sizeof c->sent); }

void remote_clock_answered(RemoteClock* c, uint32_t id, double server_ms, double now) {
  const uint32_t slot = id % REMOTE_WAITING;
  if (!id || c->sent[slot].id != id) return;
  c->sent[slot].id = 0;
  if (!isfinite(server_ms)) return;
  const double at = c->sent[slot].at, middle_ms = (at + now) * 500;
  const int count = c->count + 1, kept = count < c->kept ? count : c->kept;
  c->round_trips[c->count % c->kept] = (now - at) * 1000;
  c->offsets[c->count % c->kept] = server_ms - middle_ms;

  uint32_t taken = 0;
  double sum = 0, shortest = 0;
  int used = 0;
  for (; used < FASTEST && used < kept; ++used) {
    int best = -1;
    for (int k = 0; k < kept; ++k) {  // from the oldest on, which goes first among equals, as OrderBy has it
      const int i = (count - kept + k) % c->kept;
      if (!(taken >> i & 1) && (best < 0 || c->round_trips[i] < c->round_trips[best])) best = i;
    }
    taken |= 1u << best;
    sum += c->offsets[best];
    if (!used) shortest = c->round_trips[best];
  }
  tell(&c->offset_ms, sum / used);
  tell(&c->round_trip_ms, shortest);
  __atomic_store_n(&c->count, count, __ATOMIC_RELEASE);  // last: who sees it ready sees a difference
}

int remote_clock_measured(const RemoteClock* c) { return __atomic_load_n(&c->count, __ATOMIC_ACQUIRE) > 0; }
int remote_clock_ready(const RemoteClock* c) { return __atomic_load_n(&c->count, __ATOMIC_ACQUIRE) >= ENOUGH; }
double remote_clock_offset_ms(const RemoteClock* c) { return told(&c->offset_ms); }
double remote_clock_round_trip_ms(const RemoteClock* c) { return told(&c->round_trip_ms); }
double remote_clock_to_local(const RemoteClock* c, double server_ms) { return (server_ms - told(&c->offset_ms)) / 1000; }

void remote_pings_make(RemotePings* p, double ping_sec, int fast_pings, double silence_sec, int after_first_answer, double now) {
  memset(p, 0, sizeof *p);
  p->ping_sec = ping_sec;
  p->fast_pings = fast_pings;
  p->silence_sec = silence_sec;
  p->answered = !after_first_answer;
  p->last = now;
  p->since_ping = INFINITY;
}

void remote_pings_heard(RemotePings* p) {
  p->answered = 1;
  ++p->heard;
}

int remote_pings_work(RemotePings* p, double now) {
  const double passed = now - p->last;
  int due = 0;
  if (passed < 0) p->last = now;  // upstream's clock cannot
  if (passed < TICK_SEC) return 0;
  p->last = now;
  if (!p->answered) return 0;
  p->since_ping += passed;
  if (p->since_ping >= (p->pings < p->fast_pings ? FAST_PING_SEC : p->ping_sec)) {
    p->since_ping = 0;
    ++p->pings;
    due |= REMOTE_ASK;
  }
  // A tick that took long was the whole console standing still, not the line.
  p->silent = p->heard != p->heard_before ? 0 : p->silent + fmin(passed, TICK_SEC * 5);
  p->heard_before = p->heard;
  if (p->silent >= p->silence_sec) due |= REMOTE_SILENT;
  return due;
}
