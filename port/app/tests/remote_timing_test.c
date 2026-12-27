// Remote two-player play in time (remote_clock.c, remote_drum.c, remote_timing.c), with no game and no line. The cases
// that carry a name of upstream's are theirs: RemoteTimingTests.cs, and of RemotePlayoutTests.cs and RemoteSessionTests.cs
// what needs no chart and no room. remote_playout_test has the rest, judged by the game.
//
// With --ask it answers remote_upstream.py instead, which puts the same script to upstream's own classes.
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../src/remote_timing.h"

static int s_fail, s_checks;
static void check(const char* what, int ok) {
  ++s_checks;
  if (!ok) printf("FAIL %s\n", what), s_fail = 1;
}
static void want(const char* what, double got, double expected, double within) {
  const int ok = got == expected || fabs(got - expected) <= within;
  ++s_checks;
  if (!ok) printf("FAIL %s: %.17g, want %.17g\n", what, got, expected), s_fail = 1;
}

static uint64_t s_seed;
static uint64_t dice(void) {  // splitmix64
  uint64_t z = (s_seed += 0x9E3779B97F4A7C15u);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
  return z ^ (z >> 31);
}
static double chance(void) { return (double)(dice() >> 11) / 9007199254740992.0; }
static int below(int n) { return (int)(dice() % (uint64_t)n); }

static int add(RemoteInputs* in, uint32_t batch, const double* ms, int count, double progress) {
  static uint8_t types[1024];
  memset(types, 1, sizeof types);
  return remote_inputs_add(in, batch, ms, types, count, progress);
}

// ---- RemoteTimingTests ----

// A ping leaving at a local second that takes these ms there and back; the server's clock is 5000 ms ahead.
static void trip(RemoteClock* c, double at, double there_ms, double back_ms) {
  const uint32_t id = remote_clock_next_id(c);
  remote_clock_sent(c, id, at);
  remote_clock_answered(c, id, at * 1000 + there_ms + 5000, at + (there_ms + back_ms) / 1000);
}

static void the_servers_clock_is_read_from_the_fastest_trips(void) {
  RemoteClock c;
  remote_clock_make(&c, REMOTE_TRIPS);
  check("not ready", !remote_clock_ready(&c) && !remote_clock_measured(&c));
  static const double HELD[] = {100, 250, 400};
  for (int i = 0; i < 3; ++i) trip(&c, HELD[i], 20, 20 + HELD[i]);
  check("three are something, not enough", remote_clock_measured(&c) && !remote_clock_ready(&c));
  for (int i = 0; i < 4; ++i) trip(&c, 10 + i, 21, 20);
  check("ready", remote_clock_ready(&c));
  want("offset", remote_clock_offset_ms(&c), 5000.5, 0.01);
  want("round trip", remote_clock_round_trip_ms(&c), 41, 0.01);
  want("to local", remote_clock_to_local(&c, 65000.5), 60, 1e-4);
  remote_clock_sent(&c, 1000, 20);
  remote_clock_forget(&c);
  remote_clock_answered(&c, 1000, 99999, 20.001);
  remote_clock_answered(&c, 1, 99999, 20.001);
  want("an answer nobody waits for", remote_clock_offset_ms(&c), 5000.5, 0.01);
}

static void the_clock_follows_the_recent_trips_only(void) {
  RemoteClock c;
  remote_clock_make(&c, REMOTE_TRIPS);
  for (int i = 0; i < 10; ++i) trip(&c, i, 5, 5);
  for (int i = 0; i < 32; ++i) {
    const uint32_t id = remote_clock_next_id(&c);
    remote_clock_sent(&c, id, 100 + i);
    remote_clock_answered(&c, id, (100 + i) * 1000 + 5003 + 30, 100 + i + 0.06);
  }
  want("offset", remote_clock_offset_ms(&c), 5003, 0.01);
}

static void the_feedback_delay_is_the_lead_ins_and_stays_from_the_start_on(void) {
  RemoteDelay d, next;
  remote_delay_make(&d, NULL, 0);
  want("default", d.chosen_ms, REMOTE_DELAY_LEAST, 0);
  remote_delay_start_trip(&d, 500, 60);
  check("a long agreement", d.chosen_ms >= 280 && d.chosen_ms <= REMOTE_DELAY_MOST);
  for (int i = 0; i < 4; ++i) remote_delay_batch(&d, 290);
  check("four say too little", d.chosen_ms >= 280 && d.chosen_ms <= REMOTE_DELAY_MOST);
  for (int i = 0; i < 20; ++i) remote_delay_batch(&d, 290 + i);
  check("measured", d.chosen_ms >= 308 + 17 && d.chosen_ms <= 309 + 50);
  const double chosen = d.chosen_ms;
  remote_delay_fix(&d);
  for (int i = 0; i < 100; ++i) remote_delay_batch(&d, 350);
  want("fixed", d.chosen_ms, chosen, 0);
  for (int i = 0; i < 8; ++i) remote_delay_strike(&d, 80);
  remote_delay_strike(&d, chosen + 100);
  remote_delay_strike(&d, chosen + 200);
  want("late", remote_delay_late_rate(&d), 0.2, 1e-9);
  want("a strike in time is shown the delay after it", remote_delay_feedback_ms(&d, 0.5), chosen, 0);
  want("a late one when it comes", remote_delay_feedback_ms(&d, 0.95), chosen + 200, 0);
  double earlier[REMOTE_CARRIED];
  const int count = remote_delay_measured(&d, earlier);
  want("carried", count, 124, 0);
  remote_delay_make(&next, earlier, count);
  check("the next song begins with it", next.chosen_ms >= 370 && next.chosen_ms <= REMOTE_DELAY_MOST);
  char told[256];
  remote_delay_told(&d, told, sizeof told);
  check("told", strstr(told, "10 strikes, 20.0% late") != NULL);
  remote_delay_free(&next);
  remote_delay_free(&d);
}

static void the_feedback_delay_keeps_its_bounds(void) {
  RemoteDelay near, far;
  remote_delay_make(&near, NULL, 0);
  remote_delay_make(&far, NULL, 0);
  for (int i = 0; i < 10; ++i) remote_delay_batch(&near, 3), remote_delay_batch(&far, 900);
  want("however good the line is", near.chosen_ms, 250, 0);
  want("most", far.chosen_ms, REMOTE_DELAY_MOST, 0);
  remote_delay_free(&near);
  remote_delay_free(&far);
}

static void the_partners_batches_count_once_and_only_without_a_gap(void) {
  RemoteInputs in;
  remote_inputs_make(&in);
  add(&in, 2, (double[]){30, 20}, 2, 100);
  check("a gap", in.last_batch == 0 && in.count == 0 && in.complete_ms == -INFINITY);
  check("taken", add(&in, 1, (double[]){10}, 1, 15) == REMOTE_TAKEN);
  check("known", add(&in, 1, (double[]){10}, 1, 15) == REMOTE_KNOWN);
  check("known", add(&in, 2, (double[]){30, 20}, 2, 100) == REMOTE_KNOWN);
  check("in the order they were judged", in.count == 3 && in.inputs[0].ms == 10 && in.inputs[1].ms == 30 && in.inputs[2].ms == 20);
  check("complete", in.last_batch == 2 && in.complete_ms == 100);
  remote_inputs_end(&in, 4, 500);
  add(&in, 4, NULL, 0, 480);
  check("one is still missing", !remote_inputs_whole(&in) && in.complete_ms == 100);
  add(&in, 3, NULL, 0, 300);
  check("whole", remote_inputs_whole(&in) && in.complete_ms == 500 && in.final_ms == 500);
  remote_inputs_free(&in);
}

// ---- RemoteSessionTests: what of them is time and batches. The session's part, sending, is played here. ----

typedef struct { uint32_t number; double progress_ms, first_ms; int count, type; } Sent;
static Sent s_sent[512];
static int s_sent_count, s_finishes;
static void sent(const RemoteBatch* b) {
  s_sent[s_sent_count++ % 512] = (Sent){b->number, b->progress_ms, b->count ? b->inputs[0].ms : NAN, b->count, b->count ? b->inputs[0].type : -1};
}
static void flush(RemoteTiming* t, double now) {
  RemoteBatch b;
  while (remote_own_batch(&t->own, now, &b)) sent(&b);
  if (remote_own_finish_due(&t->own, now)) ++s_finishes;
}
static void report(RemoteTiming* t, const OnlineInput* drum, int count, double progress_ms, double now) {
  remote_own_report(&t->own, drum, count, progress_ms, now);
  flush(t, now);
}
static int sent_is(int i, uint32_t number, int count, double progress_ms) {
  return i < s_sent_count && s_sent[i].number == number && s_sent[i].count == count && s_sent[i].progress_ms == progress_ms;
}

static void the_own_drum_goes_out_as_it_is_played(void) {
  RemoteTiming t;
  OnlineInput drum[512];
  remote_timing_make(&t, NULL, 0);
  s_sent_count = 0;
  remote_own_report(&t.own, drum, 0, -900, 1);
  flush(&t, 1);
  check("the first", s_sent_count == 1 && sent_is(0, 1, 0, -900));
  drum[0] = (OnlineInput){10, 0}, drum[1] = (OnlineInput){12, 1}, drum[2] = (OnlineInput){12, 2};
  report(&t, drum, 3, 13, 1);
  check("strikes", s_sent_count == 2 && sent_is(1, 2, 3, 13));
  report(&t, drum, 3, 20, 1);
  check("the progress alone waits for a tenth of a second", s_sent_count == 2);
  drum[3] = (OnlineInput){8, 3};
  report(&t, drum, 4, 9, 1.1);
  check("the progress does not go back", s_sent_count == 3 && sent_is(2, 3, 1, 20) && s_sent[2].first_ms == 8);
  for (int i = 0; i < 300; ++i) drum[4 + i] = (OnlineInput){100.0 + i, i % 4};
  report(&t, drum, 304, 500, 1.1);
  check("in two, none promising what the next one brings", s_sent_count == 5 && sent_is(3, 4, 256, 356) && sent_is(4, 5, 44, 500));
  remote_timing_free(&t);
}

static void what_a_loss_held_back_does_not_measure_the_line(void) {
  RemoteTiming t;
  double had[REMOTE_CARRIED];
  remote_timing_make(&t, NULL, 0);
  remote_own_report(&t.own, NULL, 0, 1000, 5);
  uint32_t n = 0;
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 980, 5);
  check("one", remote_delay_measured(&t.delay, had) == 1 && fabs(had[0] - 20) < 1e-6);
  remote_timing_partner_up(&t, 0, 5);
  remote_own_report(&t.own, NULL, 0, 3000, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 1200, 5);
  remote_timing_partner_up(&t, 1, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 2100, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 2900, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 3000, 5);
  check("two", remote_delay_measured(&t.delay, had) == 2 && fabs(had[1]) < 1e-6);
  remote_timing_line_lost(&t);
  remote_own_report(&t.own, NULL, 0, 5000, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 4100, 5);  // what is missing comes before the room
  remote_timing_partner_up(&t, 1, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 4900, 5);
  remote_own_report(&t.own, NULL, 0, 5100, 5);
  remote_timing_batch(&t, ++n, NULL, NULL, 0, 5050, 5);
  check("three", remote_delay_measured(&t.delay, had) == 3 && fabs(had[2] - 50) < 1e-6);
  check("all of it is played all the same", t.partner.last_batch == n);
  remote_timing_free(&t);
}

static void the_end_is_said_until_the_server_has_it(void) {
  RemoteTiming t;
  const OnlineInput drum[2] = {{10, 0}, {5000, 1}};
  remote_timing_make(&t, NULL, 0);
  s_sent_count = s_finishes = 0;
  report(&t, drum, 1, 11, 1);
  remote_own_finish(&t.own, 4000);
  flush(&t, 1);
  report(&t, drum, 2, 6000, 1);
  check("the end is in the last batch, and nothing after it counts", s_sent_count == 2 && sent_is(1, 2, 0, 4000) && s_finishes == 1);
  flush(&t, 2.9);
  check("not yet again", s_finishes == 1);
  flush(&t, 3.5);
  check("again", s_finishes == 2);
  remote_own_finish_acknowledged(&t.own);
  flush(&t, 8.5);
  check("the server has it", s_finishes == 2 && s_sent_count == 2);
  remote_timing_free(&t);
}

static void leaving_the_play_stops_the_drum(void) {
  RemoteTiming t;
  const OnlineInput drum[2] = {{10, 0}, {20, 1}};
  remote_timing_make(&t, NULL, 0);
  s_sent_count = s_finishes = 0;
  report(&t, drum, 1, 11, 1);
  remote_own_leave(&t.own);
  report(&t, drum, 2, 30, 2);
  remote_own_finish(&t.own, 40);
  flush(&t, 5);
  check("left", s_sent_count == 1 && s_finishes == 0);
  remote_timing_free(&t);
}

static void a_lost_connection_is_made_again_and_both_sides_catch_up(void) {
  RemoteTiming t;
  RemoteBatch b;
  OnlineInput drum[512] = {{10, 0}, {20, 1}, {30, 1}};
  remote_timing_make(&t, NULL, 0);
  s_sent_count = 0;
  report(&t, drum, 1, 11, 1);
  report(&t, drum, 2, 21, 1);
  report(&t, drum, 3, 31, 1);
  remote_own_acknowledged(&t.own, 1);
  for (int i = 0; i < 300; ++i) drum[3 + i] = (OnlineInput){40.0 + i, i % 4};
  remote_own_report(&t.own, drum, 303, 400, 1.5);  // the line is down: nothing is asked for
  s_sent_count = 0;
  remote_own_resumed(&t.own, 2);  // the server got one more than it could say
  for (int i = 0; remote_own_again(&t.own, i, &b); ++i) sent(&b);
  flush(&t, 4);
  check("from the first the server lacks, in order",
        s_sent_count == 3 && sent_is(0, 3, 1, 31) && s_sent[0].first_ms == 30 && s_sent[1].number == 4 && s_sent[1].count == 256 && sent_is(2, 5, 44, 400));
  remote_timing_free(&t);
}

static void the_start_is_on_the_own_clock(void) {
  RemoteClock c;
  RemoteTiming t;
  remote_clock_make(&c, REMOTE_TRIPS);
  remote_timing_make(&t, NULL, 0);
  for (int i = 0; i < 6; ++i) trip(&c, i, 10, 10);
  want("lead", remote_lead_ms(1.2345), 1235, 0);
  want("no lead", remote_lead_ms(-1), 0, 0);
  check("not agreed", isnan(t.zero_at));
  check("told", remote_timing_start(&t, &c, 14000 + 5000, 10));
  want("song time 0", t.zero_at, 14, 1e-9);
  trip(&c, 7, 1, 1);
  check("once", !remote_timing_start(&t, &c, 99000, 11) && fabs(t.zero_at - 14) < 1e-9);
  want("the chart's clock", remote_timing_song_ms(&t, 12, -1500), -3500, 1e-9);
  check("in time", remote_timing_in_time(&t, 11, 4));
  check("a second late", remote_timing_in_time(&t, 11, 3.999) && !remote_timing_in_time(&t, 11.1, 4));
  remote_timing_agreed(&t, &c, 10.8);
  want("the agreement took 800 ms", t.delay.chosen_ms, 400, 0);
  remote_timing_free(&t);
}

// A strike of the lead-in decides the delay; from song time 0 on nothing does, whether a batch comes or a frame asks.
static void the_delay_is_fixed_at_song_time_0(void) {
  for (int by_batch = 0; by_batch < 2; ++by_batch) {
    RemoteClock c;
    RemoteTiming t;
    remote_clock_make(&c, REMOTE_TRIPS);
    remote_timing_make(&t, NULL, 0);
    for (int i = 0; i < 6; ++i) trip(&c, i, 0, 0);
    remote_timing_start(&t, &c, 15000, 6);
    RemotePlayout p;
    remote_playout_make(&p, &t.partner, remote_timing_delay_sec(&t, 7), 0);
    uint32_t n = 0;
    for (double now = 7; now < 9.95; now += 0.1) {
      remote_own_report(&t.own, NULL, 0, (now - 10) * 1000, now);
      remote_timing_batch(&t, ++n, NULL, NULL, 0, (now - 10) * 1000 - 266, now);
      remote_timing_follow(&t, &p, now);
    }
    want("measured", t.delay.chosen_ms, 300, 1e-6);
    want("followed", p.delay_sec, 0.3, 1e-9);
    if (!by_batch) remote_timing_follow(&t, &p, 10);
    for (int i = 0; i < 300; ++i) {
      remote_own_report(&t.own, NULL, 0, i * 100.0, 10 + i * 0.1);
      remote_timing_batch(&t, ++n, NULL, NULL, 0, i * 100.0 - 390, 10 + i * 0.1);
      remote_timing_follow(&t, &p, 10 + i * 0.1);
    }
    want("fixed", t.delay.chosen_ms, 300, 1e-6);
    want("and the playout's", p.delay_sec, 0.3, 1e-9);
    remote_timing_free(&t);
  }
}

// ---- LiveConnection.PingAsync ----

static void a_silent_line_is_a_lost_one(void) {
  RemotePings p;
  remote_pings_make(&p, REMOTE_PING_SEC, REMOTE_FAST_PINGS, REMOTE_SILENCE_SEC, 1, 100);
  int asked = 0;
  for (double now = 100; now < 103; now += 0.005) asked += remote_pings_work(&p, now);
  check("nothing before the first answer", !asked);
  double at[32];
  remote_pings_heard(&p);
  for (int k = 0; k < 1000; ++k) {
    const double now = 103 + k * 0.005;
    remote_pings_heard(&p);
    const int due = remote_pings_work(&p, now);
    check("not silent", !(due & REMOTE_SILENT));
    if (due & REMOTE_ASK && asked < 32) at[asked++] = now;
  }
  check("8 at once, then every second", asked >= 11 && at[7] - at[0] < 1.6 && at[9] - at[8] > 0.99 && at[9] - at[8] < 1.11);
  double lost = 0;
  for (double now = 108; now < 120 && !lost; now += 0.005)
    if (remote_pings_work(&p, now) & REMOTE_SILENT) lost = now;
  check("6 s of silence", lost > 113.8 && lost < 114.2);
  // The console stood still for a minute: half a second of that counts.
  remote_pings_make(&p, REMOTE_PING_SEC, REMOTE_FAST_PINGS, REMOTE_SILENCE_SEC, 0, 0);
  for (double now = 0; now < 3; now += 0.1) remote_pings_work(&p, now);
  check("standing still is no silence", !(remote_pings_work(&p, 63) & REMOTE_SILENT));
  check("nor is a clock that goes back", !remote_pings_work(&p, 10) && remote_pings_work(&p, 11.2) == REMOTE_ASK);
}

// ---- more of the clock ----

static void a_drifting_clock(void) {
  double worst = 0;
  for (int far = -1; far <= 1; ++far)
    for (int seed = 1; seed <= 20; ++seed) {
      s_seed = (uint64_t)seed;
      RemoteClock c;
      remote_clock_make(&c, REMOTE_TRIPS);
      const double rate = 1 + far * 100e-6;  // 100 ppm apart, more than two crystals are
      for (int i = 0; i < 1800; ++i) {       // half an hour
        const double at = 1000 + i, there = 0.02 + 0.06 * chance() * chance(), back = 0.02 + 0.06 * chance() * chance();
        const uint32_t id = remote_clock_next_id(&c);
        remote_clock_sent(&c, id, at);
        if (below(10)) remote_clock_answered(&c, id, (at + there) * rate * 1000, at + there + back);  // one in ten is lost
        if (i < 40) continue;
        const double now = at + 0.5;
        worst = fmax(worst, fabs(remote_clock_to_local(&c, now * rate * 1000) - now) * 1000);
      }
    }
  // 36 s of 100 ppm, and what four of the fastest of 32 trips are apart both ways.
  printf("     clocks 100 ppm apart, 20-80 ms each way: %.2f ms wrong at most\n", worst);
  check("the difference follows", worst < 12);
}

static void a_clock_that_goes_back(void) {
  RemoteClock c;
  remote_clock_make(&c, REMOTE_TRIPS);
  for (int i = 0; i < 10; ++i) trip(&c, 1000 + i, 5, 5);
  // The server was replaced: its clock begins again. The trips of the old one are gone after 32.
  for (int i = 0; i < 32; ++i) {
    const uint32_t id = remote_clock_next_id(&c);
    remote_clock_sent(&c, id, 1010 + i);
    remote_clock_answered(&c, id, i * 1000 + 6, 1010 + i + 0.012);
  }
  want("the server's", remote_clock_to_local(&c, 0), 1010, 1e-9);
  static const double NOT[] = {NAN, INFINITY, -INFINITY};
  for (int i = 0; i < 3; ++i) {
    const uint32_t id = remote_clock_next_id(&c);
    remote_clock_sent(&c, id, 2000);
    remote_clock_answered(&c, id, NOT[i], 2000);
  }
  want("no time at all", remote_clock_to_local(&c, 0), 1010, 1e-9);
}

static void pings_out_of_order(void) {
  RemoteClock c;
  remote_clock_make(&c, REMOTE_TRIPS);
  for (int i = 0; i < 8; ++i) remote_clock_sent(&c, remote_clock_next_id(&c), i);
  for (int i = 7; i >= 0; --i) remote_clock_answered(&c, (uint32_t)i + 1, i * 1000 + 5010, i + 0.02);
  for (int i = 0; i < 8; ++i) remote_clock_answered(&c, (uint32_t)i + 1, 1, 1);
  want("each once", c.count, 8, 0);
  want("offset", remote_clock_offset_ms(&c), 5000, 1e-9);
  remote_clock_answered(&c, 0, 1, 1);  // proto3's default
  want("and none without a number", c.count, 8, 0);
}

// The line's thread writes while the game's reads. The server's clock is 5000 ms ahead all along.
static void* a_line(void* user) {
  for (int i = 0; i < 20000; ++i) trip(user, i, i % 7, i % 7);
  return NULL;
}
static void the_clock_is_read_while_it_is_written(void) {
  static RemoteClock c;
  pthread_t line;
  remote_clock_make(&c, REMOTE_TRIPS);
  if (pthread_create(&line, NULL, a_line, &c)) { check("a thread", 0); return; }
  int seen = 0, before = 0, wrong = 0;
  while (before < 20000) {
    const int ready = remote_clock_ready(&c), measured = remote_clock_measured(&c);
    if (ready) ++seen, wrong += !measured || fabs(remote_clock_offset_ms(&c) - 5000) > 1e-6 || remote_clock_round_trip_ms(&c) > 13;
    before = __atomic_load_n(&c.count, __ATOMIC_ACQUIRE);
  }
  pthread_join(line, NULL);
  check("ready is never seen without a difference", seen && !wrong);
}

// ---- the playout alone ----

typedef struct { double ms; int type; } Shown;
typedef struct { Shown* shown; int count; double advanced_ms; } Heard;

// A frame as a seat sees it: strikes and how far to judge, in turn, never back.
static int frame(RemotePlayout* p, double song_ms, Heard* h) {
  double at;
  int ka, right, count = 0;
  const double before = p->judged_sec;
  remote_playout_frame(p, song_ms);
  const int silent = p->silent;
  while (remote_playout_take(p, &at, &ka, &right)) {
    if (h) h->shown[h->count++] = (Shown){at, ka ? (right ? 3 : 0) : (right ? 2 : 1)};
    ++count;
  }
  check("no further than what is drawn less the delay, and what has come",
        p->judged_sec == before || p->judged_sec <= fmin((song_ms - p->offset_ms) / 1000 - p->delay_sec, p->of->complete_ms / 1000));
  check("never back", p->judged_sec >= before);
  check("no more than a frame's strikes", !silent || count <= 256);
  if (p->advances && h) h->advanced_ms = p->advance_ms;
  return count;
}

static void what_has_not_arrived_is_waited_for(void) {
  RemoteInputs in;
  RemotePlayout p;
  remote_inputs_make(&in);
  remote_playout_make(&p, &in, 0.2, 0);
  add(&in, 1, NULL, 0, 100);
  add(&in, 3, NULL, 0, 9000);
  for (double ms = -1000; ms < 5000; ms += 1000 / 60.0) frame(&p, ms, NULL);
  want("batch 2 is missing", p.judged_sec, 0.1, 1e-9);
  check("starved", p.starved);
  add(&in, 2, NULL, 0, 200);
  frame(&p, 5000, NULL);
  check("seconds late: brought level at once", p.restored && !p.silent);
  want("level", p.judged_sec, 4.8, 1e-9);
  remote_inputs_free(&in);
}

static void a_late_batch_is_shown_in_order_and_a_long_one_is_caught_up_in_parts(void) {
  RemoteInputs in;
  RemotePlayout p;
  double ms[1000];
  remote_inputs_make(&in);
  remote_playout_make(&p, &in, 0.1, 0);
  for (int i = 0; i < 70; ++i) frame(&p, -1000 + i * 1000 / 60.0, NULL);
  frame(&p, 200, NULL);
  for (int i = 0; i < 10; ++i) ms[i] = i * 10.0;
  add(&in, 1, ms, 10, 100);
  add(&in, 2, NULL, 0, 60000);
  frame(&p, 200 + 1000 / 60.0, NULL);
  want("nothing was judged before the first batch: that is a catch-up", p.judged_sec, 0.1 + 1 / 60.0, 1e-9);
  remote_inputs_free(&in);

  remote_inputs_make(&in);
  add(&in, 1, NULL, 0, 1000);
  remote_playout_make(&p, &in, 0, 0);
  frame(&p, 1000, NULL);
  for (int i = 0; i < 1000; ++i) ms[i] = 1000.0 + i;
  add(&in, 2, ms, 1000, 2000);
  int struck = 0, frames = 0;
  do {
    struck += frame(&p, 2000, NULL);
    ++frames;
    check("restored", p.restored);
    check("the windows wait for the last strike", p.advances == !p.silent);
  } while (p.silent);
  want("struck", struck, 1000, 0);
  want("frames", frames, 4, 0);
  remote_inputs_free(&in);
}

static void a_jitter_of_a_few_frames_runs_on_faster_not_at_once(void) {
  const double step = 1000 / 60.0;
  RemoteInputs in;
  RemotePlayout p;
  remote_inputs_make(&in);
  remote_playout_make(&p, &in, 0.1, 0);
  add(&in, 1, NULL, 0, 1000);
  double ms = 500;
  for (; ms < 1200; ms += step) frame(&p, ms, NULL);
  want("waits", p.judged_sec, 1, 1e-9);
  add(&in, 2, NULL, 0, 9000);
  for (int i = 0; i < 20 && p.judged_sec < (ms - 100 - step) / 1000 - 1e-9; ++i, ms += step) {
    const double from = p.judged_sec;
    frame(&p, ms, NULL);
    check("shown", !p.restored);
    check("twice as fast at most", p.judged_sec - from <= 2 * step / 1000 + 1e-9);
  }
  want("level", p.judged_sec, (ms - step - 100) / 1000, 1e-9);
  remote_inputs_free(&in);
}

static void the_delay_follows_the_lead_in_and_stays_from_the_songs_start(void) {
  RemoteInputs in;
  RemotePlayout p;
  remote_inputs_make(&in);
  add(&in, 1, NULL, 0, 60000);
  remote_playout_make(&p, &in, 0.25, 0);
#define FRAME(sec, delay) (remote_playout_follow(&p, delay, sec), frame(&p, (sec) * 1000, NULL))
  FRAME(-1, 0.25);
  want("at once", p.judged_sec, -1.25, 1e-9);
  FRAME(-0.95, 0.4);
  want("a longer delay waits; it does not go back", p.judged_sec, -1.25, 1e-9);
  FRAME(-0.9, 0.4);
  want("still", p.judged_sec, -1.25, 1e-9);
  for (double at = -0.8; at < -0.01; at += 0.05) FRAME(at, 0.4);
  want("followed", p.delay_sec, 0.4, 0);
  FRAME(0, 0.1);
  for (double at = 0.02; at < 3; at += 0.02) FRAME(at, 0.3);
  want("the value at song time 0 holds", p.delay_sec, 0.1, 0);
  want("level", p.judged_sec, 2.98 - 0.1, 1e-6);
#undef FRAME
  remote_inputs_free(&in);
}

// ---- made-up drums over made-up lines ----

typedef struct { double at; uint32_t number; int first, count; double progress; } Arrival;
static int sooner(const void* a, const void* b) {
  const Arrival *x = a, *y = b;
  return x->at != y->at ? (x->at > y->at) - (x->at < y->at) : (x->number > y->number) - (x->number < y->number);
}

// Everything a line can do at once; whatever it does, the strikes come out as they were made.
static int any_line(uint64_t seed, double frame_ms, double offset_ms, Shown* out) {
  enum { MOST = 3000 };
  static double ms[MOST];
  static uint8_t types[MOST];
  static Arrival line[8 * MOST];
  s_seed = seed;
  const double base = (below(3) - 1) * 80000000.0 * (below(4) == 0);  // near PlayRecord's day at times
  const int strikes = below(MOST);
  double t = base;
  for (int i = 0; i < strikes; ++i) {
    t += below(5) ? chance() * 60 : chance() * 900;
    ms[i] = below(50) ? round(t * 8) / 8 : t - 30 * chance();  // a resync leaves an earlier one after a later one
    types[i] = (uint8_t)below(4);
  }
  const double end = t + 500, latency = chance() * 300, jitter = chance() * 400, delay = 0.25 + chance() * 0.15;
  const double stall = base + chance() * (end - base), stalled = below(3) ? 0 : chance() * 9000;
  int batches = 0, arrivals = 0;
  for (int taken = 0; taken < strikes || !batches;) {
    const int count = below(4) ? below(6) : below(257), first = taken;
    taken = taken + count < strikes ? taken + count : strikes;
    double progress = taken < strikes ? ms[taken] : end;
    for (int i = taken; i < strikes; ++i) progress = fmin(progress, ms[i]);
    const double sent = (taken ? ms[taken - 1] : base) + chance() * 100;
    ++batches;
    for (int k = 0; k == 0 || !below(4); ++k) {
      double at = sent + latency + chance() * jitter + (below(10) ? 0 : 250);
      if (at >= stall && at < stall + stalled) at = stall + stalled;
      if (arrivals < 8 * MOST) line[arrivals++] = (Arrival){at, (uint32_t)batches, first, taken - first, progress};
    }
  }
  qsort(line, (size_t)arrivals, sizeof *line, sooner);

  RemoteInputs in;
  RemotePlayout p;
  Heard h = {out, 0, -INFINITY};
  remote_inputs_make(&in);
  remote_playout_make(&p, &in, delay, offset_ms);
  int next = 0;
  double song = base - 1000 - chance() * frame_ms;
  for (int k = 0; k < 2000000 && !(remote_inputs_whole(&in) && remote_playout_reached(&p, end + offset_ms)); ++k) {
    song += frame_ms > 0 ? frame_ms : chance() * 150;
    if (frame_ms <= 0 && !below(200)) song += (chance() - 0.3) * 2000;  // a frame that took long, or a clock set back
    for (; next < arrivals && line[next].at <= song; ++next)
      remote_inputs_add(&in, line[next].number, ms + line[next].first, types + line[next].first, line[next].count, line[next].progress);
    if (next == arrivals) remote_inputs_end(&in, (uint32_t)batches, end);
    const int had = h.count;
    frame(&p, song + offset_ms, &h);
    // Not before its time: the chart as it is drawn has passed it by the delay.
    for (int i = had; i < h.count; ++i)
      check("not before its time", h.shown[i].ms - offset_ms <= song - delay * 1000 + 1e-6);
  }
  check("all of it", h.count == strikes && in.last_batch == (uint32_t)batches && !in.waiting);
  int same = 1;
  for (int i = 0; i < h.count && i < strikes; ++i) {
    same &= h.shown[i].type == types[i] && h.shown[i].ms == ms[i] + offset_ms;
    out[i].ms = h.shown[i].ms;
  }
  check("each strike once, in the order they were made", same);
  want("judged to the end", h.advanced_ms, end + offset_ms, 1e-6);
  remote_inputs_free(&in);
  return h.count;
}

static void whatever_the_line_does(void) {
  static Shown first[3000], other[3000];
  static const double FRAMES[] = {16.7, 33, 100, 1000 / 60.0, 310, 0};
  int strikes = 0;
  for (uint64_t seed = 1; seed <= 400; ++seed) {
    const double offset = seed % 3 ? 0 : -1234.5678;
    const int count = any_line(seed, FRAMES[0], offset, first);
    strikes += count;
    for (int k = 1; k < 6; ++k) {
      const int also = any_line(seed, FRAMES[k], offset, other);
      check("the same at any frame rate", also == count && !memcmp(first, other, sizeof *first * (size_t)count));
    }
  }
  printf("     400 drums of %d strikes together, each at 6 frame rates\n", strikes);
}

static void a_day_later(void) {
  // The console's clock after 30 days, a chart 23 hours long: a double still tells microseconds there.
  const double base = 30 * 86400.0;
  RemoteClock c;
  remote_clock_make(&c, REMOTE_TRIPS);
  for (int i = 0; i < 40; ++i) {
    const uint32_t id = remote_clock_next_id(&c);
    remote_clock_sent(&c, id, base + i);
    remote_clock_answered(&c, id, (base + i + 0.01) * 1000 + 7e12, base + i + 0.02);
  }
  want("to local, in ms", (remote_clock_to_local(&c, (base + 50) * 1000 + 7e12) - (base + 50)) * 1000, 0, 0.005);
  RemoteInputs in;
  RemotePlayout p;
  remote_inputs_make(&in);
  remote_playout_make(&p, &in, 0.25, 0);
  double worst = 0;
  int struck = 0;
  uint32_t batch = 0;
  for (int k = 0; k < 23 * 3600 * 10; ++k) {  // ten frames a second
    const double song = k * 100.0;
    if (k % 10 == 0) add(&in, ++batch, &song, k % 600 == 0, song + 1000);
    double at;
    int ka, right;
    remote_playout_frame(&p, song);
    while (remote_playout_take(&p, &at, &ka, &right)) ++struck, worst = fmax(worst, fabs(at - round(at)));
    if (k > 10) worst = fmax(worst, fabs(p.advance_ms - (song - 250)));
  }
  want("strikes", struck, 23 * 60, 0);
  check("a millionth of a millisecond", worst < 1e-6);
  remote_inputs_free(&in);
}

static void what_no_client_sends(void) {
  RemoteInputs in;
  const double ms[2] = {1, NAN}, far[1] = {INFINITY};
  const uint8_t good[2] = {0, 3}, bad[2] = {0, 4};
  remote_inputs_make(&in);
  check("a time that is none", remote_inputs_add(&in, 1, ms, good, 2, 5) == REMOTE_NOT_A_BATCH);
  check("infinitely late", remote_inputs_add(&in, 1, far, good, 1, 5) == REMOTE_NOT_A_BATCH);
  check("a fifth drum", remote_inputs_add(&in, 1, far, bad + 1, 1, 5) == REMOTE_NOT_A_BATCH);
  check("no progress", remote_inputs_add(&in, 1, ms, good, 1, NAN) == REMOTE_NOT_A_BATCH);
  check("batch 0", remote_inputs_add(&in, 0, ms, good, 1, 5) == REMOTE_KNOWN);
  check("too far ahead", remote_inputs_add(&in, 4097, ms, good, 1, 5) == REMOTE_KNOWN);
  check("not quite", remote_inputs_add(&in, 4096, ms, good, 1, 5) == REMOTE_TAKEN);
  check("nothing came of it", !in.count && !in.last_batch);
  check("the first", remote_inputs_add(&in, 1, ms, good, 1, -1e300) == REMOTE_TAKEN);
  // As many as the protocol allows, and one more.
  static double many[256];
  static uint8_t kinds[256];
  uint32_t n = 1;
  int count = in.count + in.waiting_inputs;
  for (; count + 256 <= REMOTE_MAX_INPUTS; count += 256) remote_inputs_add(&in, ++n, many, kinds, 256, 5);
  check("too many", remote_inputs_add(&in, n + 1, many, kinds, 256, 5) == REMOTE_NOT_A_BATCH);
  check("the rest", remote_inputs_add(&in, n + 1, many, kinds, REMOTE_MAX_INPUTS - count, 5) == REMOTE_TAKEN);
  // The end before the beginning, twice, and infinitely far.
  remote_inputs_end(&in, 2, INFINITY);
  remote_inputs_end(&in, 9999, 7);
  check("whole", remote_inputs_whole(&in) && in.complete_ms == INFINITY);
  RemotePlayout p;
  remote_playout_make(&p, &in, NAN, 0);
  want("no delay", p.delay_sec, 0, 0);
  int struck = 0, frames = 0;
  do struck += frame(&p, 1e12, NULL), ++frames; while (p.silent && frames < 1000);
  check("256 a frame until all are judged", struck == in.count && frames == (in.count + 255) / 256);
  frame(&p, NAN, NULL);
  frame(&p, -INFINITY, NULL);
  check("a frame without a time", p.judged_sec == 1e12 / 1000);
  remote_inputs_free(&in);

  RemoteOwn own;
  remote_own_make(&own);
  RemoteBatch b;
  uint32_t sent_to = 0;
  for (int i = 0; i < 3000; ++i) {  // the server says nothing for a long time
    remote_own_report(&own, NULL, 0, i, i);
    while (remote_own_batch(&own, i, &b)) sent_to = b.number;
  }
  check("the drum waits for the server's word", sent_to == REMOTE_UNSURE);
  remote_own_acknowledged(&own, 1000);
  check("and goes on", remote_own_batch(&own, 3000, &b) && b.number == REMOTE_UNSURE + 1 && b.progress_ms == 2999);
  remote_own_acknowledged(&own, UINT32_MAX);
  check("nothing is unsure", !remote_own_again(&own, 0, &b) && !remote_own_batch(&own, 3000, &b));
  remote_own_free(&own);
}

// ---- what it costs ----

static double seconds(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void cost(void) {
  static RemoteTiming t;
  static RemoteClock c;
  RemotePlayout p;
  OnlineInput* drum = malloc(sizeof *drum * 4096);
  remote_clock_make(&c, REMOTE_TRIPS);
  for (int i = 0; i < 40; ++i) trip(&c, i, 5, 5);
  remote_timing_make(&t, NULL, 0);
  remote_timing_start(&t, &c, 105000, 90);
  remote_playout_make(&p, &t.partner, 0.25, 0);
  const void* had[4] = {t.own.inputs, t.partner.inputs, t.delay.batches.ms, t.delay.strikes.ms};
  // Two minutes at 60 Hz of 20 strikes a second from each; the partner's come as they are struck, the worst there is.
  int count = 0, struck = 0, batches = 0;
  double worst = 0;
  const double began = seconds();
  for (int k = -120; k < 7200; ++k) {
    const double now = 100 + k / 60.0, song = remote_timing_song_ms(&t, now, 0), since = seconds();
    if (k >= 0 && k % 3 == 0) drum[count] = (OnlineInput){song, count % 4}, ++count;
    remote_own_report(&t.own, drum, count, song, now);
    RemoteBatch b;
    while (remote_own_batch(&t.own, now, &b)) {
      double ms[256];
      uint8_t types[256];
      for (int i = 0; i < b.count; ++i) ms[i] = b.inputs[i].ms, types[i] = (uint8_t)b.inputs[i].type;
      remote_timing_batch(&t, b.number, ms, types, b.count, b.progress_ms, now);
      if (b.number > 6) remote_own_acknowledged(&t.own, b.number - 6);
      ++batches;
    }
    remote_timing_follow(&t, &p, now);
    double at;
    int ka, right;
    remote_playout_frame(&p, song);
    while (remote_playout_take(&p, &at, &ka, &right)) ++struck;
    worst = fmax(worst, seconds() - since);
  }
  printf("     a frame of both drums: %.3f us of 7320, %.1f us at worst (%d strikes, %d batches)\n", (seconds() - began) / 7320 * 1e6, worst * 1e6, struck, batches);
  check("no memory is asked for on the way",
        had[0] == t.own.inputs && had[1] == t.partner.inputs && had[2] == t.delay.batches.ms && had[3] == t.delay.strikes.ms);
  const double before = seconds();
  for (int i = 0; i < 100000; ++i) trip(&c, 100 + i, 5, 5 + i % 7);
  printf("     an answer to a ping: %.3f us\n", (seconds() - before) / 100000 * 1e6);
  printf("     RemoteClock %zu, RemotePings %zu, RemoteTiming %zu, RemotePlayout %zu bytes; from malloc %zu a song\n", sizeof c, sizeof(RemotePings),
         sizeof t, sizeof p,
         sizeof *t.own.inputs * (size_t)t.own.room + sizeof *t.own.unsure * REMOTE_UNSURE + sizeof *t.partner.inputs * (size_t)t.partner.room +
             sizeof(double) * (size_t)(t.delay.batches.room + t.delay.strikes.room));
  remote_timing_free(&t);
  free(drum);
}

// ---- remote_upstream.py's questions ----

static double real(void) {
  unsigned long long bits;
  double v;
  if (scanf("%llx", &bits) != 1) exit(2);
  memcpy(&v, &bits, 8);
  return v;
}
static int whole(void) {
  int v;
  if (scanf("%d", &v) != 1) exit(2);
  return v;
}
static void say(double v) {
  uint64_t bits;
  memcpy(&bits, &v, 8);
  printf(" %016llx", (unsigned long long)bits);
}
static int read_strikes(double* ms, uint8_t* types) {
  const int n = whole();
  for (int i = 0; i < n; ++i) ms[i] = real(), types[i] = (uint8_t)whole();
  return n;
}
static void say_measured(const RemoteDelay* d) {
  double had[REMOTE_CARRIED];
  const int n = remote_delay_measured(d, had);
  printf(" %d", n);
  for (int i = 0; i < n; ++i) say(had[i]);
}
static void say_batch(const RemoteBatch* b) {
  printf(" batch %u", b->number);
  say(b->progress_ms);
  printf(" %d", b->count);
  for (int i = 0; i < b->count; ++i) say(b->inputs[i].ms), printf(" %d", b->inputs[i].type);
}

static int answer(void) {
  static double ms[4096], earlier[4096];
  static uint8_t types[4096];
  static OnlineInput drum[REMOTE_MAX_INPUTS];
  static RemoteTiming t;
  RemoteClock c = {0};
  RemoteDelay d = {0};
  RemoteInputs in = {0};
  RemotePlayout p = {0};
  RemotePings pings = {0};
  int struck = 0, agreed = 0, online = 1, given_up = 0;
  char op[8];
  while (scanf("%7s", op) == 1) {
    printf("%s", op);
    double now = NAN;  // set by what flushes, as RemoteLink does
    switch (op[0]) {
      case 'C': remote_clock_make(&c, whole()); break;
      case 'N': printf(" %u", remote_clock_next_id(&c)); break;
      case 'S': { const uint32_t id = (uint32_t)whole(); remote_clock_sent(&c, id, real()); break; }
      case 'F': remote_clock_forget(&c); break;
      case 'A': {
        const uint32_t id = (uint32_t)whole();
        const double server = real();
        remote_clock_answered(&c, id, server, real());
        printf(" %d %d", remote_clock_measured(&c), remote_clock_ready(&c));
        say(remote_clock_offset_ms(&c)), say(remote_clock_round_trip_ms(&c)), say(remote_clock_to_local(&c, server));
        break;
      }
      case 'G': remote_pings_make(&pings, REMOTE_PING_SEC, REMOTE_FAST_PINGS, REMOTE_SILENCE_SEC, 1, real()); given_up = 0; break;
      case 'H': remote_pings_heard(&pings); break;
      case 'W': {
        const double at = real();
        if (given_up) break;  // upstream stops there
        const int due = remote_pings_work(&pings, at);
        printf(" %d %d", !!(due & REMOTE_ASK), given_up = !!(due & REMOTE_SILENT));
        break;
      }
      case 'D': {
        const int n = whole();
        for (int i = 0; i < n; ++i) earlier[i] = real();
        remote_delay_free(&d);
        remote_delay_make(&d, earlier, n);
        say(d.chosen_ms);
        break;
      }
      case 'T': { const double trip_ms = real(); remote_delay_start_trip(&d, trip_ms, real()); say(d.chosen_ms); break; }
      case 'B': remote_delay_batch(&d, real()); say(d.chosen_ms); break;
      case 'I': remote_delay_strike(&d, real()); break;
      case 'X': remote_delay_fix(&d); break;
      case 'Q':
        say(remote_delay_late_rate(&d)), say(remote_delay_feedback_ms(&d, 0.5)), say(remote_delay_feedback_ms(&d, 0.95));
        say_measured(&d);
        break;
      case 'P':
        remote_inputs_free(&in);
        remote_inputs_make(&in);
        remote_playout_make(&p, &in, real(), 0);
        break;
      case 'a': case 'e': {
        const uint32_t batch = (uint32_t)whole();
        const double to = real();
        if (op[0] == 'a') {
          const int n = read_strikes(ms, types);
          remote_inputs_add(&in, batch, ms, types, n, to);
        } else {
          remote_inputs_end(&in, batch, to);
        }
        printf(" %u %d %d", in.last_batch, in.count, remote_inputs_whole(&in));
        say(in.complete_ms);
        break;
      }
      case 'w': { const double delay = real(); remote_playout_follow(&p, delay, real()); say(p.delay_sec); break; }
      case 'h': printf(" %d", remote_playout_reached(&p, real())); break;
      case 'f': {
        double at;
        int ka, right;
        remote_playout_frame(&p, real());
        while (remote_playout_take(&p, &at, &ka, &right)) printf(" %d%d", ka, right), say(at / 1000);
        if (p.advances) printf(" to"), say(p.to_sec);
        printf(" %d %d %d", p.restored, p.silent, p.starved);
        say(p.judged_sec);
        break;
      }
      case 'L': {
        const int n = whole();
        for (int i = 0; i < n; ++i) earlier[i] = real();
        remote_timing_free(&t);
        remote_timing_make(&t, earlier, n);
        struck = agreed = 0;
        online = 1;
        break;
      }
      case 's': { const double server = real(); remote_timing_start(&t, &c, server, real()); say(t.zero_at); break; }
      case 'y': {
        const double at = real();
        if (!agreed) remote_timing_agreed(&t, &c, at);
        agreed = 1;
        remote_timing_partner_up(&t, 1, at);
        now = real();
        break;
      }
      case 'p': { const int up = whole(); remote_timing_partner_up(&t, up, real()); now = real(); break; }
      case 'z': online = 0; remote_timing_line_lost(&t); break;
      case 'r': {
        now = real();
        const double progress = real();
        const int n = read_strikes(ms, types);
        for (int i = 0; i < n; ++i) drum[struck++] = (OnlineInput){ms[i], types[i]};
        remote_own_report(&t.own, drum, struck, progress, now);
        break;
      }
      case 'g': now = real(); break;
      case 'n': now = real(); remote_own_finish(&t.own, real()); break;
      case 'v': remote_own_leave(&t.own); break;
      case 'k': remote_own_acknowledged(&t.own, (uint32_t)whole()); break;
      case 'K': remote_own_finish_acknowledged(&t.own); break;
      case 'u': {
        RemoteBatch b;
        online = 1;
        remote_own_resumed(&t.own, (uint32_t)whole());
        for (int i = 0; remote_own_again(&t.own, i, &b); ++i) say_batch(&b);
        break;
      }
      case 'i': {
        const double at = real();
        const uint32_t batch = (uint32_t)whole();
        const double progress = real();
        const int n = read_strikes(ms, types);
        remote_timing_batch(&t, batch, ms, types, n, progress, at);
        printf(" %u %d", t.partner.last_batch, t.partner.count);
        say(t.partner.complete_ms), say(t.delay.chosen_ms);
        break;
      }
      case 'd': say(remote_timing_delay_sec(&t, real())); break;
      case 'q':
        say_measured(&t.delay);
        say(remote_delay_late_rate(&t.delay)), say(remote_delay_feedback_ms(&t.delay, 0.95));
        break;
      default: return 2;
    }
    if (!isnan(now) && agreed && online) {
      RemoteBatch b;
      while (remote_own_batch(&t.own, now, &b)) say_batch(&b);
      if (remote_own_finish_due(&t.own, now)) printf(" finish %u", t.own.last_batch), say(t.own.final_ms);
    }
    putchar('\n');
  }
  remote_delay_free(&d);
  remote_inputs_free(&in);
  remote_timing_free(&t);
  return 0;
}

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "--ask")) return answer();
#define RUN(test) (puts("     " #test), test())
  RUN(the_servers_clock_is_read_from_the_fastest_trips);
  RUN(the_clock_follows_the_recent_trips_only);
  RUN(the_feedback_delay_is_the_lead_ins_and_stays_from_the_start_on);
  RUN(the_feedback_delay_keeps_its_bounds);
  RUN(the_partners_batches_count_once_and_only_without_a_gap);
  RUN(the_own_drum_goes_out_as_it_is_played);
  RUN(what_a_loss_held_back_does_not_measure_the_line);
  RUN(the_end_is_said_until_the_server_has_it);
  RUN(leaving_the_play_stops_the_drum);
  RUN(a_lost_connection_is_made_again_and_both_sides_catch_up);
  RUN(the_start_is_on_the_own_clock);
  RUN(the_delay_is_fixed_at_song_time_0);
  RUN(a_silent_line_is_a_lost_one);
  RUN(a_drifting_clock);
  RUN(a_clock_that_goes_back);
  RUN(pings_out_of_order);
  RUN(the_clock_is_read_while_it_is_written);
  RUN(what_has_not_arrived_is_waited_for);
  RUN(a_late_batch_is_shown_in_order_and_a_long_one_is_caught_up_in_parts);
  RUN(a_jitter_of_a_few_frames_runs_on_faster_not_at_once);
  RUN(the_delay_follows_the_lead_in_and_stays_from_the_songs_start);
  RUN(whatever_the_line_does);
  RUN(a_day_later);
  RUN(what_no_client_sends);
  RUN(cost);
  printf("%d checks, %s\n", s_checks, s_fail ? "FAILED" : "all ok");
  return s_fail;
}
