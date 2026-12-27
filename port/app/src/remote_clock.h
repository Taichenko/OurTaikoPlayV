// The server's clock against this machine's, and when it is asked: upstream's RemoteClock.cs and the timing of
// LiveConnection.PingAsync, without its threads. Local times are seconds of one monotonic clock (grpc_now), the
// server's are ms.
//
// The line's thread alone writes, from grpc_line's `work`, `leaving` and `arrived`; any thread reads, without a lock.
// A session keeps its clock over its connections, so the next line opens only once the last one has ended, with
// remote_clock_forget and remote_pings_make between the two.
#ifndef OTPV_REMOTE_CLOCK_H
#define OTPV_REMOTE_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define REMOTE_TRIPS 32    // RemoteClock's `kept` of the duo; a hall keeps 12
#define REMOTE_WAITING 64  // pings without an answer yet; upstream forgets none, but a silent line is over after 6 s

typedef struct {
  int kept;
  double round_trips[REMOTE_TRIPS], offsets[REMOTE_TRIPS];
  struct { uint32_t id; double at; } sent[REMOTE_WAITING];
  uint32_t last_id;
  // Read by any thread.
  int count;
  double offset_ms, round_trip_ms;
} RemoteClock;

void remote_clock_make(RemoteClock* c, int kept);
uint32_t remote_clock_next_id(RemoteClock* c);  // never the same twice, over all connections of a session
void remote_clock_sent(RemoteClock* c, uint32_t id, double now);
void remote_clock_answered(RemoteClock* c, uint32_t id, double server_ms, double now);
void remote_clock_forget(RemoteClock* c);  // a connection ended: its pings are not answered any more

int remote_clock_measured(const RemoteClock* c);          // one trip at least: right by half of it
int remote_clock_ready(const RemoteClock* c);             // five: the difference is used
double remote_clock_offset_ms(const RemoteClock* c);      // the server's clock minus this one
double remote_clock_round_trip_ms(const RemoteClock* c);  // the shortest of the recent ones
double remote_clock_to_local(const RemoteClock* c, double server_ms);  // seconds of this machine's clock

// ---- when to ask, and when a line is dead ----
// RemoteMessages.cs: every second, the first 8 times every 0.2 s; 6 s without a message end the line.
#define REMOTE_PING_SEC 1.0
#define REMOTE_FAST_PINGS 8
#define REMOTE_SILENCE_SEC 6.0

typedef struct {
  double ping_sec, silence_sec;
  int fast_pings;
  int answered;  // the server takes nothing before its answer to the first message
  double last, since_ping, silent;
  int pings, heard, heard_before;
} RemotePings;

// `after_first_answer`: PingsAfterFirstAnswer, which the duo has.
void remote_pings_make(RemotePings* p, double ping_sec, int fast_pings, double silence_sec, int after_first_answer, double now);
void remote_pings_heard(RemotePings* p);  // any message came, an answer to a ping too

enum { REMOTE_ASK = 1, REMOTE_SILENT = 2 };
// Call it as often as there is a chance: it looks every 0.1 s. REMOTE_ASK: send ClockPing{remote_clock_next_id}.
// REMOTE_SILENT: the line is lost. Both may come at once.
int remote_pings_work(RemotePings* p, double now);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_CLOCK_H
