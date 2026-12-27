// The partner's half of remote two-player play, judged by the game's own code: their drum comes in batches, late, out of
// order and with gaps, and is judged behind the chart. However it came, it counts as the whole record does.
//   (objects of the game) remote_playout_test <empty folder>
// The cases are RemotePlayoutTests.cs's; the ones that need no chart are in remote_timing_test too. The partner and the
// line are made up as RemoteTrialPartner.cs and RemoteTrialNetwork.cs make them, by other dice.
#include "play_test.h"

#include "../src/remote_timing.h"

static uint64_t s_seed;
static double chance(void) {
  s_seed = s_seed * 6364136223846793005u + 1442695040888963407u;
  return (double)((s_seed ^ (s_seed >> 29)) >> 11) / 9007199254740992.0;
}
static int below(int n) { return (int)(chance() * n); }

#define BODY                                                                                                        \
  "1212121211221122,\n3003400450000008,\n6000000850000008,\n#SECTION\n#BRANCHSTART p,60,85\n#N\n1111,\n1010,\n#E\n" \
  "12121212,\n7008,\n#M\n1212121212121212,\n1122,\n#BRANCHEND\n#SECTION\n#BRANCHSTART p,60,85\n#N\n1000,\n#E\n"      \
  "1200,\n#M\n1221,\n#BRANCHEND\n1121211270080000,\n9000000000000008,\nA0B0C0F0,\n1000,"
static OtpvSeat* const p2 = &g.seats[1];
static void open_partner(int offset) {
  open_chart(offset ? "BPM:150\nOFFSET:-1.25\nLEVEL:8\nBALLOON:4,6,8\n" : "BPM:150\nLEVEL:8\nBALLOON:4,6,8\n", BODY, 0);
  p2->recorded = 1;
  if (!songlib_load_chart(&g.songs[0], 0, &p2->chart)) puts("FAIL no chart for the partner"), s_fail = 1;
  p2->has_chart = 1;
  take_settings(&g, p2);
  prepare_notes(&g, p2);
  begin_seat(&g, p2, 0);
}

static void judge_to(double ms) { advance_to(&g, p2, ms, 0); }
static void strike(double ms, int is_ka, int is_right) { strike_at(&g, p2, ms, is_ka, is_right, 0); }

static const char* state(void) {
  static char s[8192];
  int n = snprintf(s, sizeof s, "%d %d/%d/%d rolls %d combo %d/%d gauge %.17g mines %d route", p2->score, p2->good, p2->ok, p2->bad, p2->rolls, p2->combo,
                   p2->max_combo, p2->gauge, p2->mines);
  for (int i = 0; i < p2->chart.branch_count; ++i) n += snprintf(s + n, sizeof s - (size_t)n, " %d", p2->chart.branches[i].selected);
  for (int i = 0; i < p2->chart.note_count; ++i)
    n += snprintf(s + n, sizeof s - (size_t)n, " %d%s.%d", p2->chart.notes[i].state, p2->chart.notes[i].missed ? "m" : "", p2->chart.notes[i].roll_hits);
  return s;
}

#define MOST 2048
typedef struct { double ms[MOST]; uint8_t types[MOST]; int count; double final_ms; } Drum;  // of the music, as a record has them

static void hit_at(Drum* d, double chart_ms, int is_ka) {
  int i = d->count++;
  const double ms = round(chart_ms - p2->chart.offset_ms);
  for (; i > 0 && d->ms[i - 1] > ms; --i) d->ms[i] = d->ms[i - 1], d->types[i] = d->types[i - 1];
  d->ms[i] = ms;
  const int right = d->count % 2;
  d->types[i] = (uint8_t)(is_ka ? (right ? 3 : 0) : (right ? 2 : 1));
}

// RemoteTrialPartner.Play
static void make_drum(Drum* d, uint64_t seed) {
  s_seed = seed * 977;
  d->count = 0;
  double last = 0;
  int balloons = 0;
  for (int i = 0; i < p2->chart.note_count; ++i) {
    const OtpvNote* n = &p2->chart.notes[i];
    const int is_long = n->end_ms > n->time_ms, balloon = n->kind == OTPV_NOTE_BALLOON || n->kind == OTPV_NOTE_KUSUDAMA;
    last = fmax(last, is_long ? n->end_ms : n->time_ms);
    if (is_long && !balloon) {
      for (double t = n->time_ms + 30; t < n->end_ms - 20; t += 60 + chance() * 15) hit_at(d, t, 0);
      hit_at(d, n->end_ms - 4, 0);
    } else if (balloon) {
      const int hits = ++balloons % 3 == 0 ? (n->balloon_hits > 1 ? n->balloon_hits / 2 : 1) : n->balloon_hits;
      const double each = (n->end_ms - n->time_ms) * 0.85 / (hits > 1 ? hits : 1);
      for (int k = 0; k < hits; ++k) hit_at(d, n->time_ms + 20 + each * k, 0);
    } else if (n->kind != OTPV_NOTE_MINE) {
      const double luck = chance();
      if (luck >= 0.95) continue;  // left alone
      const double off = luck < 0.72 ? (chance() * 2 - 1) * 18 : luck < 0.9 ? 50 * (below(2) * 2 - 1) + (chance() * 2 - 1) * 10 : 90;
      const int is_ka = n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA;
      hit_at(d, n->time_ms + off, is_ka);
      if (n->kind == OTPV_NOTE_KADON) hit_at(d, n->time_ms + off + 4, 1);
      if (i + 1 < p2->chart.note_count && p2->chart.notes[i + 1].time_ms - n->time_ms > 450 && !below(3)) hit_at(d, n->time_ms + 220, below(2));
    }
  }
  d->final_ms = last + 2000 - p2->chart.offset_ms;
}

typedef struct {
  const char* name;
  double batch, latency, jitter, stall_at, stall, drop_at, drop, delay;
  int loss, twice;
} Line;
static const Line LINES[] = {
    {"an ordinary one", 50, 80, 30, 0, 0, 0, 0, 250, 0, 0},
    {"a batch for every strike", 1, 0, 0, 0, 0, 0, 0, 250, 0, 0},
    {"seconds in one batch", 7000, 80, 30, 0, 0, 0, 0, 250, 0, 0},
    {"late, lost, doubled and out of order", 50, 300, 400, 0, 0, 0, 0, 250, 30, 30},
    {"a stall across a branch", 50, 80, 30, 3000, 5000, 0, 0, 250, 0, 0},
    {"a reconnection", 50, 80, 30, 0, 0, 4000, 9000, 100, 0, 0},
    {"no delay at all", 50, 0, 60, 0, 0, 0, 0, 0, 0, 0},
};

// RemoteTrialNetwork
typedef struct { double at, progress; uint32_t number; int first, count; } Arrival;
static struct { Arrival all[80000]; int count, next; uint32_t last; double end_at; } s_line;
static int sooner(const void* a, const void* b) {
  const Arrival *x = a, *y = b;
  return x->at != y->at ? (x->at > y->at) - (x->at < y->at) : (x->number > y->number) - (x->number < y->number);
}
static double held(const Line* o, double at) {
  if (at >= o->stall_at && at < o->stall_at + o->stall) at = o->stall_at + o->stall;
  if (at >= o->drop_at && at < o->drop_at + o->drop) at = o->drop_at + o->drop;
  return at;
}
static void make_line(const Line* o, const Drum* d, uint64_t seed) {
  s_seed = seed;
  s_line.count = s_line.next = 0;
  s_line.last = 0;
  s_line.end_at = 0;
  int taken = 0;
  for (double sent = -1000; sent < d->final_ms;) {
    sent = fmin(d->final_ms, sent + o->batch);
    const int first = taken;
    while (taken < d->count && d->ms[taken] <= sent) ++taken;
    double at = held(o, sent + o->latency + chance() * o->jitter);
    if (below(100) < o->loss) at = held(o, at + 250);
    s_line.all[s_line.count++] = (Arrival){at, sent, ++s_line.last, first, taken - first};
    if (below(100) < o->twice) s_line.all[s_line.count++] = (Arrival){at + 40, sent, s_line.last, first, taken - first};
    s_line.end_at = fmax(s_line.end_at, at);
  }
  qsort(s_line.all, (size_t)s_line.count, sizeof *s_line.all, sooner);
}
static void run_line(RemoteInputs* in, const Drum* d, double now) {
  for (; s_line.next < s_line.count && s_line.all[s_line.next].at <= now; ++s_line.next) {
    const Arrival* a = &s_line.all[s_line.next];
    remote_inputs_add(in, a->number, d->ms + a->first, d->types + a->first, a->count, a->progress);
  }
  if (now >= s_line.end_at) remote_inputs_end(in, s_line.last, d->final_ms);
}

// A frame of the partner's seat, as R4 has it.
static int frame(RemotePlayout* p, double song_ms) {
  double at;
  int is_ka, is_right, struck = 0;
  g.song_ms = song_ms;
  remote_playout_frame(p, song_ms);
  while (remote_playout_take(p, &at, &is_ka, &is_right)) strike_at(&g, p2, at, is_ka, is_right, p->silent), ++struck;
  if (p->advances) advance_to(&g, p2, p->advance_ms, p->restored);
  return struck;
}

static void it_counts_as_the_whole_record_does(void) {
  static const double FRAMES[] = {1000 / 144.0, 1000 / 60.0, 1000 / 30.0, 310, 16.7, 33, 100};
  static Drum d;
  static char whole[8192];
  for (int offset = 0; offset < 2; ++offset)
    for (size_t l = 0; l < sizeof LINES / sizeof *LINES; ++l) {
      int same = 1, all = 1, never_early = 1, plays = 0;
      for (uint64_t seed = 1; seed <= 4; ++seed) {
        open_partner(offset);
        make_drum(&d, seed);
        for (int i = 0; i < d.count; ++i) strike(d.ms[i] + p2->chart.offset_ms, d.types[i] == 0 || d.types[i] == 3, d.types[i] >= 2);
        judge_to(d.final_ms + p2->chart.offset_ms);
        snprintf(whole, sizeof whole, "%s", state());
        if (!p2->good || !p2->ok || !p2->bad || !p2->rolls) all = 0;
        for (size_t f = 0; f < sizeof FRAMES / sizeof *FRAMES; ++f) {
          RemoteInputs in;
          RemotePlayout p;
          open_partner(offset);
          make_line(&LINES[l], &d, seed);
          remote_inputs_make(&in);
          remote_playout_make(&p, &in, LINES[l].delay / 1000, p2->chart.offset_ms);
          int struck = 0;
          for (double ms = -1000; ms < 120000; ms += FRAMES[f]) {  // of the music
            const double before = p.judged_sec;
            run_line(&in, &d, ms);
            struck += frame(&p, ms + p2->chart.offset_ms);
            if (p.judged_sec < before || p.judged_sec > fmin((ms - LINES[l].delay) / 1000, in.complete_ms / 1000) + 1e-12) never_early = 0;
            if (remote_inputs_whole(&in) && remote_playout_reached(&p, d.final_ms + p2->chart.offset_ms)) break;
          }
          if (strcmp(state(), whole)) same = 0, printf("     seed %d, frame %g\n     %.300s\n     %.300s\n", (int)seed, FRAMES[f], state(), whole);
          if (struck != d.count) all = 0;
          ++plays;
          remote_inputs_free(&in);
        }
      }
      printf("     %s%s, %d plays\n", LINES[l].name, offset ? ", OFFSET:-1.25" : "", plays);
      want("counts as the whole record", same, 1);
      want("every strike, and something of each kind", all, 1);
      want("never ahead of what has come, or back", never_early, 1);
    }
}

static int add(RemoteInputs* in, uint32_t batch, const double* ms, const uint8_t* types, int count, double progress) {
  static uint8_t dons[1000];
  memset(dons, 1, sizeof dons);
  return remote_inputs_add(in, batch, ms, types ? types : dons, count, progress);
}

static void an_input_judged_out_of_order_keeps_its_place(void) {
  // The sender's music resynced 30 ms back between the two.
  static char whole[8192];
  open_partner(0);
  strike(20, 0, 0), strike(-10, 1, 0), strike(195, 1, 0);
  judge_to(30000);
  snprintf(whole, sizeof whole, "%s", state());
  open_partner(0);
  RemoteInputs in;
  RemotePlayout p;
  remote_inputs_make(&in);
  add(&in, 1, (double[]){20}, NULL, 1, 25);
  add(&in, 2, (double[]){-10, 195}, (uint8_t[]){0, 0}, 2, 30000);
  remote_playout_make(&p, &in, 0.1, 0);
  for (double ms = -1000; ms < 31000; ms += 1000 / 60.0) frame(&p, ms);
  want("an input judged out of order keeps its place", strcmp(state(), whole), 0);
  remote_inputs_free(&in);
}

static void what_has_not_arrived_is_not_a_miss(void) {
  RemoteInputs in;
  RemotePlayout p;
  open_partner(0);
  remote_inputs_make(&in);
  remote_playout_make(&p, &in, 0.2, 0);
  add(&in, 1, NULL, NULL, 0, 100);
  add(&in, 3, NULL, NULL, 0, 9000);
  for (double ms = -1000; ms < 5000; ms += 1000 / 60.0) frame(&p, ms);
  want("batch 2 is missing", p.judged_sec, 0.1);
  want("it waits", p.starved, 1);
  want("what has not arrived is not a miss", p2->bad, 0);
  add(&in, 2, NULL, NULL, 0, 200);
  frame(&p, 5000);
  want("seconds late: brought level at once", p.restored, 1);
  want("level", p.judged_sec, 4.8);
  want("and missed", p2->bad > 10, 1);
  remote_inputs_free(&in);
}

static void a_partner_who_left_stops_where_their_drum_did(void) {
  static Drum d;
  const Line gone = {"gone", 50, 80, 30, 0, 0, 3000, 1e9, 250, 0, 0};
  RemoteInputs in;
  open_partner(0);
  make_drum(&d, 1);
  make_line(&gone, &d, 1);
  remote_inputs_make(&in);
  for (double ms = -1000; ms < 40000; ms += 16) run_line(&in, &d, ms);
  want("a partner who left is not whole", remote_inputs_whole(&in), 0);
  want("and stops where their drum did", in.complete_ms < 3000, 1);
  remote_inputs_free(&in);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  it_counts_as_the_whole_record_does();
  an_input_judged_out_of_order_keeps_its_place();
  what_has_not_arrived_is_not_a_miss();
  a_partner_who_left_stops_where_their_drum_did();
  game_fini(&g);
  puts(s_fail ? "FAILED" : "all ok");
  return s_fail;
}
