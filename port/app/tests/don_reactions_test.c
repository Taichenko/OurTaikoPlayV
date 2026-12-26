// How the Don takes what the play brings, frame by frame: the motion, its frame and the face are those of upstream's
// rules, which are written out here a second time, from upstream's source alone, and told only what became of the notes.
//   (objects of the game) don_reactions_test <empty folder> <skin>
// Upstream: Chara/DonLaneDriver.cs (OnJudged, BalloonHit, KusudamaHit, Update, UpdateBalloon), Chara/Chara3D.cs (SetAnim,
// Update), and Tests' DonFlowTests.cs, Chara3DTests.cs.
#include "../src/don3d.c"
#include "play_test.h"

#include "../src/second_demo.h"

#define FRAME (1.0f / 60)

// ---------------------------------------------------------------- Chara3D
typedef struct {
  int anim, prev, looping, frame, face;
  double last_ms, bpm, beat;
  int advanced;
} Chara;
static int frames_of(int anim) { return g_mot[slot_of(anim)].frames; }
static void show_face(Chara* c) { c->face = g_mot[slot_of(c->anim)].faces[c->frame]; }
static void set(Chara* c, int anim) {
  static const int LOOPS[] = {DON_ANIM_NORMAL, DON_ANIM_SABI, DON_ANIM_BALLOON_NOBEAT, DON_ANIM_MISS6, DON_ANIM_KUSU_NOBEAT, DON_ANIM_NORM_LOOP, DON_ANIM_BALLOON_LOOP};
  int loops = 0;
  for (unsigned i = 0; i < sizeof LOOPS / sizeof *LOOPS; ++i) loops |= anim == LOOPS[i];
  if (!loops && c->looping) c->prev = c->anim;
  c->looping = loops;
  c->anim = anim;
  c->frame = 0;
  c->last_ms = -1e15;  // upstream's 0, with a clock that began long ago
  show_face(c);
}
static void step(Chara* c, double now) {
  double beats = 1;
  if (c->anim == DON_ANIM_NORMAL) beats = 4;
  if (c->anim == DON_ANIM_NORM_LOOP) beats = 2;
  if (c->anim == DON_ANIM_SABI) beats = 8;
  if (c->anim == DON_ANIM_BALLOON_LOOP) beats = 0.5;
  const int kf = frames_of(c->anim), loop = kf - 1, by_beat = c->anim < 52 || kf <= 2;
  const double ms = by_beat ? beats * 60000 / c->bpm : loop * 1000.0 / 60;
  if (c->looping && by_beat && c->advanced) {
    double phase = fmod(c->beat, beats);
    if (phase < 0) phase += beats;
    const int frame = (int)fmin((int)(phase / beats * loop), loop - 1);
    c->last_ms = now;
    if (frame != c->frame) c->frame = frame, show_face(c);
    return;
  }
  const double each = ms / loop, passed = (now - c->last_ms) / each;
  int steps = passed > loop * 2 + 1 ? loop * 2 + 1 : (int)passed;
  if (steps > loop * 2) {
    steps = 1;
    c->last_ms = now - each;
  }
  for (int i = 0; i < steps; ++i) {
    c->last_ms += each;
    c->frame = (c->frame + 1) % loop;
    if (!c->looping && c->frame == loop - 1) {
      set(c, c->prev);
      c->looping = 1;
      break;
    }
  }
  if (steps) show_face(c);
}

// ---------------------------------------------------------------- DonLaneDriver
typedef struct {
  Chara c;
  int gogo, clear, full, dark, streak, combo;
  int balloon, waits, gone, kusudama;
  double struck_ms;
  signed char state[4096];
  int hits[4096];
} Driver;
static Driver s_up[2];

static int rest_of(const Driver* d) { return d->gogo ? DON_ANIM_SABI : d->clear ? DON_ANIM_NORM_LOOP : DON_ANIM_NORMAL; }
static void call(Driver* d, int anim) { if (d->balloon < 0 && d->kusudama < 0) set(&d->c, anim); }
static void begins(Driver* d, const OtpvSeat* seat) {
  *d = (Driver){.balloon = -1, .gone = -1, .kusudama = -1, .c = {.anim = DON_ANIM_NORMAL, .prev = DON_ANIM_NORMAL, .looping = 1, .beat = -INFINITY}};
  set(&d->c, DON_ANIM_NORMAL);
  for (int i = 0; i < seat->chart.note_count; ++i) d->state[i] = (signed char)seat->chart.notes[i].state, d->hits[i] = seat->chart.notes[i].roll_hits;
}
static void ends_kusudama(Driver* d) {
  d->kusudama = -1;
  set(&d->c, rest_of(d));
  set(&d->c, DON_ANIM_KUSU_FAILURE);
}
static void judged(Driver* d, int bad) {
  if (bad) {
    ++d->streak;
    d->combo = 0;
    if (!d->gogo && d->streak <= 6) call(d, d->streak == 6 ? DON_ANIM_MISS6 : DON_ANIM_MISS);
    return;
  }
  d->streak = 0;
  if (++d->combo % 10 == 0 && !d->gogo) call(d, DON_ANIM_COMBO);
}
static void rolled(Driver* d, const OtpvNote* n, int i, double now) {
  if (n->kind == OTPV_NOTE_BALLOON && i != d->gone) {
    if (d->balloon != i) d->balloon = i, d->waits = 1;
    if (d->waits) set(&d->c, DON_ANIM_BALLOON_LOOP);
    d->waits = 0;
    d->struck_ms = now;
    if (d->hits[i] < n->balloon_hits) return;
    d->gone = i;
    d->balloon = -1;
    set(&d->c, rest_of(d));
    set(&d->c, DON_ANIM_BALLOON_SUCCESS);
  } else if (n->kind == OTPV_NOTE_KUSUDAMA) {
    if (d->kusudama != i) set(&d->c, DON_ANIM_KUSU_NOBEAT), set(&d->c, DON_ANIM_KUSU_IN);
    else set(&d->c, DON_ANIM_KUSU_LOOP);
    d->kusudama = i;
    if (d->hits[i] >= n->balloon_hits) ends_kusudama(d);
  }
}
static void drives(Driver* d, const OtpvSeat* seat) {
  const double at = g.song_ms, now = g.real_ms;
  d->c.bpm = fabs(branch_bpm_at(&seat->chart, at));
  const double beat = branch_beat_at(&seat->chart, at);
  d->c.advanced = beat > d->c.beat;
  d->c.beat = beat;
  const int gogo = branch_gogo_at(&seat->chart, at, NULL), full = seat->gauge >= 10000, dark = d->streak >= 6;
  if (gogo != d->gogo) {
    d->gogo = gogo;
    call(d, rest_of(d));
    if (gogo) call(d, DON_ANIM_SABI_START);
    else if (d->streak) call(d, dark ? DON_ANIM_MISS6 : DON_ANIM_MISS);
  }
  if (full && !d->full) call(d, DON_ANIM_FULL_GAGE);
  d->full = full;
  if (d->dark && !dark) call(d, rest_of(d));
  d->dark = dark;
  const int clear = seat->gauge >= clear_cells(&g, seat) * 200.0;
  if (clear != d->clear) {
    d->clear = clear;
    if (!gogo) call(d, rest_of(d)), call(d, clear ? DON_ANIM_NORM_UP : DON_ANIM_NORM_DOWN);
  }
  if (d->balloon >= 0) {
    if (at > seat->chart.notes[d->balloon].end_ms) {
      d->gone = d->balloon;
      d->balloon = -1;
      set(&d->c, rest_of(d));
      set(&d->c, DON_ANIM_BALLOON_FAILURE);
    } else if (!d->waits && now - d->struck_ms > 400) {
      d->waits = 1;
      set(&d->c, DON_ANIM_BALLOON_NOBEAT);
    }
  }
  if (d->kusudama >= 0 && at > seat->chart.notes[d->kusudama].end_ms) ends_kusudama(d);
  step(&d->c, now);
}
// What the frame made of the notes: a press comes before what the frame's time passed.
static void follows(Driver* d, const OtpvSeat* seat) {
  for (int late = 0; late < 2; ++late)
    for (int i = 0; i < seat->chart.note_count; ++i) {
      const OtpvNote* n = &seat->chart.notes[i];
      while (late && d->hits[i] < n->roll_hits) ++d->hits[i], rolled(d, n, i, g.real_ms);
      if (n->state == d->state[i] || n->missed != late) continue;
      d->state[i] = (signed char)n->state;
      if (n->state >= 1 && n->state <= 3) judged(d, n->state == 3);
    }
  drives(d, seat);
}

// ---------------------------------------------------------------- the two side by side
static const char* name_of(int anim) {
  static const char* const NAMES[] = {[DON_ANIM_BALLOON_FAILURE] = "BalloonFailure", [DON_ANIM_BALLOON_LOOP] = "BalloonLoop", [DON_ANIM_BALLOON_NOBEAT] = "BalloonNoBeat",
    [DON_ANIM_BALLOON_SUCCESS] = "BalloonSuccess", [DON_ANIM_COMBO] = "Combo", [DON_ANIM_FULL_COMBO] = "FullCombo", [DON_ANIM_FULL_GAGE] = "FullGage", [DON_ANIM_MISS] = "Miss", [DON_ANIM_MISS6] = "Miss6",
    [DON_ANIM_NORM_DOWN] = "NormDown", [DON_ANIM_NORM_LOOP] = "NormLoop", [DON_ANIM_NORM_UP] = "NormUp", [DON_ANIM_NORMAL] = "Normal", [DON_ANIM_SABI] = "Sabi", [DON_ANIM_SABI_START] = "SabiStart",
    [DON_ANIM_KUSU_FAILURE] = "KusuFailure", [DON_ANIM_KUSU_IN] = "KusuIn", [DON_ANIM_KUSU_LOOP] = "KusuLoop", [DON_ANIM_KUSU_NOBEAT] = "KusuNoBeat"};
  return anim >= 0 && anim < (int)(sizeof NAMES / sizeof *NAMES) && NAMES[anim] ? NAMES[anim] : "?";
}
static int s_unlike, s_told, s_last, s_frames;
static double s_since;
static void compare(int who, const OtpvSeat* seat) {
  const Driver* const d = &s_up[who];
  const DonState* const is = &s_dons[who].state;
  if (!who && is->cur != s_last) {
    if (s_last >= 0) printf("       %8.0f ms %-14s %4.0f ms\n", s_since, name_of(s_last), g.real_ms - s_since);
    s_last = is->cur;
    s_since = g.real_ms;
  }
  ++s_frames;
  if (is->cur == d->c.anim && is->frame == d->c.frame && is->face == d->c.face) return;
  ++s_unlike;
  if (s_told++ < 6)
    printf("       chart %.0f ms, seat %d: %s frame %d face %d, upstream %s frame %d face %d (streak %d)\n", g.song_ms, who, name_of(is->cur), is->frame, is->face,
           name_of(d->c.anim), d->c.frame, d->c.face, seat->miss_streak);
}
static void meets(int who, const OtpvSeat* seat) {
  Chara* const c = &s_up[who].c;
  begins(&s_up[who], seat);
  c->frame = s_dons[who].state.frame;
  c->face = s_dons[who].state.face;
  c->last_ms = s_dons[who].state.last_ms;
}
// The player's hands. `hits`: '1' a good hit, '.' a miss, for one note after another, the last for all that follow.
static void strikes(const char* hits, int frame) {
  const double to = g.song_ms + FRAME * 1000 * g.song_rate;
  const int most = (int)strlen(hits) - 1;
  for (int k = 0, at = 0; k < p1->chart.note_count; ++k) {
    const OtpvNote* n = &p1->chart.notes[k];
    const int is_long = note_is_long(n), hit = hits[at < most ? at : most] == '1';
    at += !is_long;
    if (n->state || !hit || to < n->time_ms || (is_long && (to > n->end_ms || frame % 6))) continue;
    p1->pad_faces = 1 << (note_is_ka(n) ? KEY_LEFT_KA : KEY_LEFT_DON);
    return;
  }
}
// One frame: the chart's clock by the music's, which is told unevenly, or by the frame's.
static void frame_of(int i, int uneven, uint32_t pressed) {
  const double to = g.song_ms + (g.song_running && !g.paused ? (1000.0 / 60 + (i % 5 - 2) * 0.7) * g.song_rate : 0);
  game_update(&g, FRAME, to + game_audio_offset_ms(&g) * g.song_rate, uneven && g.song_running, pressed);
}
static void starts(void) {
  s_last = -1;
  while (!g.song_running) game_update(&g, FRAME, 0, 0, 0);
  for (int i = 0; i < seat_count(&g); ++i) meets(i, &g.seats[i]);
}
// `stop_ms`: where it is paused for a second, -1: nowhere. Plays to the ending, or until `until_ms`.
static void goes_on(const char* hits, double stop_ms, double until_ms) {
  int still = 0;
  for (int i = 0; i < 60 * 90 && !g.ending_active && g.song_ms < until_ms; ++i) {
    uint32_t pressed = 0;
    if (stop_ms >= 0 && g.song_ms >= stop_ms && !g.paused) pressed = OTPV_BTN_START, stop_ms = -1, still = 60;
    if (g.paused && still && !--still) pressed = OTPV_BTN_START;
    if (!g.paused && !p1->auto_play && !pressed) strikes(hits, i);
    frame_of(i, stop_ms < 0 && until_ms > 1e8, pressed);
    if (g.ending_active) break;
    for (int k = 0; k < seat_count(&g); ++k) {
      follows(&s_up[k], &g.seats[k]);
      compare(k, &g.seats[k]);
    }
  }
}
static void begin_count(const char* what) {
  printf("%s\n", what);
  s_unlike = s_told = s_frames = 0;
}
static void end_count(void) {
  char all[80];
  snprintf(all, sizeof all, "of %d frames, unlike upstream's", s_frames);
  want(all, s_unlike, 0);
}
static void plays(const char* what, const char* headers, const char* body, const char* hits, int automatic) {
  begin_count(what);
  open_chart(headers, body, automatic);
  starts();
  goes_on(hits, -1, 1e9);
  end_count();
}

#define LONG "1111,\n1111,\n1111,\n1111,\n#GOGOSTART\n1111,\n#GOGOEND\n1111,\n7000,\n8000,\n1111,\n1111,\n1111,\n1111,\n1111,\n1111,\n1111,\n1111,\n0,\n"
static void stops_and_starts(void) {
  begin_count("paused in a wince, and left for another try in one");
  open_chart("BALLOON:5\n", LONG, 0);
  starts();
  goes_on("111.1..1", 5700, 14000);
  want("it was paused", g.paused_ms > 900, 1);
  open_chart("BALLOON:5\n", LONG, 0);
  starts();
  goes_on("111.", -1, 3700);
  want("it winces", don3d_anim(), DON_ANIM_MISS);
  restart_play(&g);
  for (int i = 0; i < 600 && g.song_running; ++i) game_update(&g, FRAME, 0, 0, 0);
  want("and is at rest again", don3d_anim(), DON_ANIM_NORMAL);
  starts();
  goes_on("11.", -1, 1e8);
  end_count();
}
static void two(int kind, int below) {
  begin_count(kind == SECOND_GHOST ? "beside a ghost" : "beside a partner");
  printf("     the player %s\n", below ? "below" : "above");
  open_chart("BALLOON:5\n", LONG LONG, 0);
  second_demo(&g, (SecondDemo)kind, below, -1);
  begin();
  starts();
  want("two of them", seat_count(&g), 2);
  goes_on("1111.11..111....11111..1", -1, 1e9);
  want("the other missed some", g.seats[1].bad > 1, 1);
  end_count();
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  s_dir = argv[1];
  skin_set_root(argv[2]);
  don3d_set_root(argv[2]);
  don3d_read();
  if (!don3d_ready()) return 2;
  plays("one miss", "", "1111,\n1111,\n1111,\n1111,\n0,\n", "11111.1", 0);
  plays("one miss, then nothing", "", "1000,\n0,\n0,\n0,\n", ".", 0);
  don3d_tell();
  plays("eight misses", "", "1111,\n1111,\n1111,\n1111,\n0,\n", "11........1", 0);
  // What the log says of them: the five before the sixth, which is another motion, ran to their end.
  const Winces* const w = &s_dons[0].winces;
  want("winces, for the log", w->count * 100 + w->whole, 505);
  want("each most of a beat", w->beat[0] >= 90 && w->beat[1] <= 97, 1);
  plays("a miss answered at once", "BPM:160\n", "1010101010101010,\n1010101010101010,\n0,\n", "111.111.1..1", 0);
  plays("GOGO TIME", "", "1111,\n#GOGOSTART\n1111,\n1111,\n#GOGOEND\n1111,\n1111,\n#GOGOSTART\n1111,\n1111,\n#GOGOEND\n0,\n0,\n", "111......1111111......", 0);
  plays("tempi", "", "1111,\n#BPMCHANGE 60\n1111,\n#BPMCHANGE 240\n1111,\n1111,\n#BPMCHANGE 400\n1111,\n0,\n0,\n", "1.1.1.1.1.1.1.1.", 0);
  plays("balloons", "BALLOON:5,50,5\n", "1111,\n7000,\n8111,\n7000,\n8111,\n1110,\n7008,\n1111,\n0,\n", "111.1111.1..1", 0);
  plays("a kusudama", "BALLOON:8,99\n", "1111,\n9000,\n8111,\n9000,\n8111,\n0,\n", "111.1..1", 0);
  plays("across the clear", "", "1111111111111111,\n1111111111111111,\n1111111111111111,\n1111,\n1111,\n1111,\n1111,\n0,\n", "111111111111111111111111111111111111111111111111.1.1....", 0);
  plays("autoplay", "BALLOON:5\n", "1111,\n1111,\n#GOGOSTART\n1111,\n#GOGOEND\n7000,\n8000,\n1111,\n", "1", 1);
  stops_and_starts();
  for (int i = 0; i < 4; ++i) two(i / 2 ? SECOND_REMOTE : SECOND_GHOST, i % 2);
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
