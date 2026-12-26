#include "second_demo.h"

#if defined OTPV_BENCH || !defined __vita__

#include <stdlib.h>
#include <string.h>

#include "game_parts.h"
#include "ghost_select.h"
#include "remote_drum.h"
#include "replay.h"
#include "second_seat.h"

#define NETWORK_MS 150.0
#define DELAY_SEC 0.25
#define BATCH 8

static struct {
  SecondSeat seat;
  Replay* record;
  ReplayFeed feed;
  RemoteInputs inputs;
  RemotePlayout playout;
  uint32_t batch;
  int sent;
} s;

static int by_time(const void* a, const void* b) {
  const double x = ((const OnlineInput*)a)->ms, y = ((const OnlineInput*)b)->ms;
  return (x > y) - (x < y);
}

// Most notes well, some late, a few not at all; rolls and balloons evenly.
static Replay* make_record(const OtpvLoadedChart* c) {
  enum { MOST = 20000 };
  OnlineInput* const in = (OnlineInput*)malloc(sizeof *in * (MOST + 2));
  if (!in) return NULL;
  int n = 0, right = 0;
  for (int i = 0; i < c->note_count && n < MOST; ++i) {
    const OtpvNote* const note = &c->notes[i];
    const double at = note->time_ms - c->offset_ms;
    if (note->kind == OTPV_NOTE_MINE || !branch_on_route(c, note->branch, note->route, OTPV_ROUTE_MASTER)) continue;
    if (note->kind == OTPV_NOTE_ROLL || note->kind == OTPV_NOTE_BIG_ROLL || note->kind == OTPV_NOTE_BALLOON || note->kind == OTPV_NOTE_KUSUDAMA) {
      for (double t = at + 20; t < note->end_ms - c->offset_ms && n < MOST; t += 70) in[n++] = (OnlineInput){t, 1 + (right ^= 1)};
      continue;
    }
    if (i % 23 == 22) continue;
    const double late = i % 7 == 6 ? 45 : i % 5 * 4 - 8;
    const int ka = note->kind == OTPV_NOTE_KA || note->kind == OTPV_NOTE_BIG_KA;
    right ^= 1;
    in[n++] = (OnlineInput){at + late, ka ? right * 3 : 1 + right};
    if (note->kind == OTPV_NOTE_KADON) in[n++] = (OnlineInput){at + late + 5, right ? 0 : 3};
  }
  qsort(in, (size_t)n, sizeof *in, by_time);
  const OnlinePlay play = {.inputs = in, .input_count = n, .speed = 15};
  char* const text = replay_write(&play, 0);
  Replay* const out = text ? replay_parse(text, strlen(text)) : NULL;
  free(text);
  free(in);
  return out;
}

static void forget(void) {
  replay_free(s.record);
  s.record = NULL;
  remote_inputs_free(&s.inputs);
}

static int prepare(void* of, OtpvSeat* seat, int second) {
  (void)of;
  seat->opt_inverse = seat->opt_display = seat->opt_random = 0;
  if (second) {
    seat->opt_speed = 15;
    seat->opt_neiro = NEIRO_MUTE;
  }
  return 0;
}

static void begin(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  (void)g;
  forget();
  s.record = make_record(&seat->chart);
  if (!s.record) return;
  s.feed = replay_feed(s.record, &seat->chart);
  s.sent = 0;
  s.batch = 0;
  if (!remote_inputs_make(&s.inputs)) return;
  remote_playout_make(&s.playout, &s.inputs, DELAY_SEC, seat->chart.offset_ms);
}

static void play_ghost(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  double at;
  int is_ka, is_right;
  while (s.record && replay_take(&s.feed, g->song_ms, &at, &is_ka, &is_right)) strike_at(g, seat, at, is_ka, is_right, 0);
  advance_to(g, seat, g->song_ms, 0);
}

// What would have come by now, had it been played there at the same time.
static void receive(const OtpvSeat* seat, double music_ms) {
  const double now = music_ms - NETWORK_MS, last = seat->chart.duration_ms - seat->chart.offset_ms + 1000;
  if (s.inputs.ended || (now >= DEMO_LOST_FROM_MS && now < DEMO_LOST_TO_MS)) return;
  double times[BATCH];
  uint8_t types[BATCH];
  int n;
  do {
    for (n = 0; n < BATCH && s.sent < s.record->input_count && s.record->inputs[s.sent].ms <= now; ++n, ++s.sent) {
      times[n] = s.record->inputs[s.sent].ms;
      types[n] = (uint8_t)s.record->inputs[s.sent].type;
    }
    remote_inputs_add(&s.inputs, ++s.batch, times, types, n, n == BATCH ? times[n - 1] : now);
  } while (n == BATCH);
  if (now >= last) remote_inputs_end(&s.inputs, s.batch, now);
}

static void play_remote(void* of, OtpvGame* g, OtpvSeat* seat) {
  (void)of;
  if (!s.record) return;
  receive(seat, g->song_ms - seat->chart.offset_ms);
  RemotePlayout* const p = &s.playout;
  double at;
  int is_ka, is_right;
  remote_playout_frame(p, g->song_ms);
  while (remote_playout_take(p, &at, &is_ka, &is_right)) strike_at(g, seat, at, is_ka, is_right, p->silent);
  if (p->advances) advance_to(g, seat, p->advance_ms, p->restored);
}

static int ends_remote(void* of, const OtpvGame* g, const OtpvSeat* seat) {
  (void)of;
  double good, ok, bad;
  play_windows(g, seat, &good, &ok, &bad);
  return remote_playout_reached(&s.playout, seat->chart.duration_ms + bad);
}

static void leave(void* of) {
  (void)of;
  forget();
}

void second_demo(OtpvGame* g, SecondDemo kind, int own_below, int course) {
  play_with(g, NULL);
  s.seat = (SecondSeat){.name = kind == SECOND_GHOST ? "Ghost" : "Partner", .own_below = own_below,
                        .course = course < 0 ? g->seats[0].sel_course : course, .side = -1, .own_side = -1,
                        .back = OTPV_SCREEN_SELECT, .prepare = prepare, .begin = begin, .leave = leave};
  if (kind == SECOND_GHOST) {
    s.seat.shares = s.seat.timing = s.seat.both = 1;
    s.seat.play = play_ghost;
  } else {
    s.seat.muted = s.seat.behind = s.seat.stays = 1;
    s.seat.fade = 140;
    s.seat.play = play_remote;
    s.seat.ends = ends_remote;
  }
  play_with(g, &s.seat);
}

int battle_demo(OtpvGame* g) {
  OtpvLoadedChart chart;
  if (g->screen != OTPV_SCREEN_GHOST_SELECT || !g->song_count || !g->songs[0].num_courses) return 0;
  const int slot = g->songs[0].num_courses - 1;
  GhostMatch* const match = (GhostMatch*)calloc(1, sizeof *match);
  if (!match || !songlib_load_chart(&g->songs[0], slot, &chart)) {
    free(match);
    return 0;
  }
  *match = (GhostMatch){.record = make_record(&chart), .song = g->songs[0], .course = chart.course_id, .side = -1, .nickname = "Ghost"};
  songlib_free_chart(&chart);
  if (ghost_battle_begin(g, match)) return 1;
  ghost_match_free(match);
  return 0;
}

#endif
