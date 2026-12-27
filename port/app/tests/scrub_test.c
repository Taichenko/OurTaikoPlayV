// Practice's lane dragged by a finger (scrub.c), which is the port's own: what is held stays under the finger whatever
// the chart does with its notes, and where the finger lets go practice starts, to the ms, for the music, the notes and
// the judge alike. By the panel's samples, as on the console.
//   scrub_test <empty folder>
#include <time.h>

#include "pictures.h"
#include "play_test.h"
#include "../src/second_seat.h"
#include "../src/touch_panel.h"

#define LANE_Y 386
#define LANE_X 1300

static TouchPanel panel;
static int s_dons, s_kas, s_seeks, s_resumes, s_pauses, s_loads, s_tenths;
static double s_seek_ms;
static int hear(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)s; (void)c; (void)cr; (void)r;
  s_dons += a == OTPV_ACT_SFX_DON;
  s_kas += a == OTPV_ACT_SFX_KA;
  s_resumes += a == OTPV_ACT_RESUME_SONG;
  s_pauses += a == OTPV_ACT_PAUSE_SONG;
  s_loads += a == OTPV_ACT_START_SONG;
  if (a == OTPV_ACT_SEEK_SONG) ++s_seeks, s_seek_ms = f, s_tenths = sc;
  return 0;
}

static void frame(uint32_t pressed) { game_update(&g, 1.f / 60, 0, 0, pressed); }
static void frames(int n) { while (n-- > 0) frame(0); }
static TouchSample one(int id, int x, int y) { return (TouchSample){.count = 1, .finger = {{id, x, y}}}; }
static TouchSample two(int x, int y, int x2, int y2) { return (TouchSample){.count = 2, .finger = {{1, x, y}, {2, x2, y2}}}; }
static void seen(TouchSample s) { touch_panel_read(&panel, &g, &s, 1, 1); }
static void lift(void) { seen((TouchSample){0}); }
static void slide(int x, int y, int to_x, int to_y, int steps) {  // the finger stays
  seen(one(1, x, y));
  frame(0);
  for (int i = 1; i <= steps; ++i) seen(one(1, x + (to_x - x) * i / steps, y + (to_y - y) * i / steps)), frame(0);
}
static void run_until(double ms) { for (int i = 0; i < 60 * 200 && g.song_ms < ms && !g.paused; ++i) frame(0); }
static int focus_row(PauseRow row) {
  for (int i = 0; i < 2 * PAUSE_ROWS && g.pause.focus != (int)row; ++i) frame(OTPV_BTN_UP);
  for (int i = 0; i < 2 * PAUSE_ROWS && g.pause.focus != (int)row; ++i) frame(OTPV_BTN_DOWN);
  return g.pause.focus == (int)row;
}

static void open_play(int practice, const char* headers, const char* body, int automatic) {
  g.practice_mode = 0;
  open_chart(headers, body, automatic);
  memset(&panel, 0, sizeof panel);
  g.cb.on_action = hear;
  g.practice_mode = practice;
  begin();
  g.settings.drum_pad = 1;
  frames(30);
  s_dons = s_kas = s_seeks = s_resumes = s_pauses = s_loads = 0;
}
static void play_from_here(void) {
  frame(OTPV_BTN_START);
  for (int i = 0; i < 120 && g.paused; ++i) frame(0);
}
static int held(void) { return g.practice.dragging; }
static double stands(void) { return g.practice.at.position; }
static void go_to(double ms) {
  practice_pause_at(&g.practice.at, ms, g.real_ms);
  frame(0);
}

// ---- the finger and the chart

// Where the note or bar line `of` is drawn at `ms`.
static double drawn_at(int of, int bar, double ms, double speed) {
  const OtpvLoadedChart* c = &p1->chart;
  const LaneClock k = lane_clock(c, ms, speed);
  double jx, jy;
  float x, y, tx, ty;
  chart_judge_shift(c, ms, &jx, &jy);
  if (bar) {
    const OtpvBar* b = &c->bars[of];
    lane_place(&k, b->scroll_mode, b->scroll, b->scroll_y, b->bpm, 0, b->time_ms, b->clock16, b->time_ms, b->clock16, 0, &x, &y);
  } else note_place(&k, &c->notes[of], &x, &y, &tx, &ty);
  return 618.0 + jx + x;
}

// A finger takes note `of` where it is at `from` and goes `far` px and back: how far the note is off it at most, but
// where it stands; and whether the chart went one way only, came back to where it was, and stayed within the song.
static void follow_note(const char* what, const char* headers, const char* body, int of, double from, int far, int speed, double slack) {
  char text[120];
  open_play(1, headers, body, 1);
  p1->opt_speed = speed;
  remake_practice_chart(&g);
  preview_practice(&g, from);
  frame(0);
  const double x0 = drawn_at(of, 0, from, speed / 10.0), y = LANE_Y;
  seen(one(1, (int)x0, (int)y));
  seen(one(1, (int)x0 + (far < 0 ? -SCRUB_PAUSED_PX : SCRUB_PAUSED_PX), (int)y));
  frame(0);
  if (!held()) { want(what, 0, 1); return; }
  want("it begins where it stood", stands(), from);
  double off = 0, last = from;
  int turned = 0;
  const int way = far < 0 ? -1 : 1, note_way = g.practice.map.way;
  for (int i = 0; i <= abs(far); i += 3) {
    seen(one(1, (int)x0 + way * (SCRUB_PAUSED_PX + i), (int)y));
    frame(0);
    const double now = stands(), at = drawn_at(of, 0, now, speed / 10.0) - way * i;
    if (g.song_ms != now) turned = 1;
    turned |= way * note_way * (now - last) > 0;  // to the right is back, for what comes from there
    off = fmax(off, fabs(at - x0));
    last = now;
  }
  snprintf(text, sizeof text, "%s: under the finger, but for %.3g px", what, slack);
  want(text, off <= slack, 1);
  if (off > slack) printf("     %.2f px off, at %.3f ms\n", off, last);
  want("it went one way, and somewhere", !turned && fabs(last - from) > 1, 1);
  seen(one(1, (int)x0 + way * SCRUB_PAUSED_PX, (int)y));
  frame(0);
  want("and back to the very ms", stands(), from);
  lift();
  frame(0);
}

static void mapping(void) {
  follow_note("a steady tempo", "", "1111,\n1111,\n1111,", 5, 2000, 400, 10, 2);
  follow_note("the same, on", "", "1111,\n1111,\n1111,\n1111,", 5, 1500, -400, 10, 2);
  follow_note("speed 2.3", "", "1111,\n1111,\n1111,", 5, 2100, 500, 23, 2);
  follow_note("a note of twice the tempo ahead", "", "1111,\n#BPMCHANGE 240\n1111,\n1111,", 5, 1800, -300, 10, 2);
  follow_note("#SCROLL 0.5 among others", "", "1111,\n#SCROLL 0.5\n1111,\n#SCROLL 3\n1111,", 5, 1500, 250, 10, 2);
  follow_note("a #SCROLL below 0 comes from the left", "", "1111,\n#SCROLL -1\n1111,\n#SCROLL 1\n1111,", 5, 2380, 80, 10, 2);
  want("where to the right is on", g.practice.map.way, -1);
  follow_note("across a #DELAY and a #MEASURE", "", "1111,\n#DELAY 0.5\n1111,\n#MEASURE 3/4\n111,\n#DELAY 0.25\n1111,", 6, 2700, -500, 10, 2);
  follow_note("#BMSCROLL over two tempos", "", "#BMSCROLL\n1111,\n#BPMCHANGE 240\n1111,\n#BPMCHANGE 60\n1111,", 8, 2300, 700, 10, 2);
  follow_note("#HBSCROLL with #SCROLL 1.5", "", "#HBSCROLL\n1111,\n#BPMCHANGE 200\n#SCROLL 1.5\n1111,\n#BPMCHANGE 100\n1111,", 7, 2400, 900, 10, 2);
  follow_note("a judge that moves on by itself", "", "1111,\n#JPOSSCROLL 1.5 200 1\n1111,\n1111,", 6, 2100, -300, 10, 3);
  follow_note("across a #SUDDEN, from where it moves", "", "1111,\n#SUDDEN 3 1\n1111,\n1111,", 5, 2000, -200, 10, 2);

  // What stands still or nearly so moves the chart at its common pace, and never by a leap.
  static const struct { const char *what, *body; double from; } STILL[] = {
      {"a stop in the scroll clock", "#HBSCROLL\n1111,\n#BPMCHANGE 6\n1,\n#BPMCHANGE 120\n1111,", 1900},
      {"#SCROLL 0", "#SCROLL 0\n1111,\n1111,\n1111,", 2100},
      {"#SCROLL 0.0001", "#SCROLL 0.0001\n1111,\n1111,\n1111,", 2100},
      {"straight down", "#SCROLL 1i\n1111,\n1111,\n1111,", 2100},
      {"#SCROLL 5000", "#SCROLL 5000\n1111,\n1111,\n1111,", 1999},
      {"no note, no line, nothing", "0,\n#BARLINEOFF\n0,\n0,\n0,\n0,\n0,\n0,\n#BARLINEON\n1,", 7000}};
  for (int i = 0; i < (int)(sizeof STILL / sizeof *STILL); ++i) {
    char text[120];
    open_play(1, "", STILL[i].body, 1);
    go_to(STILL[i].from);
    slide(LANE_X, LANE_Y, LANE_X - SCRUB_PAUSED_PX, LANE_Y, 1);
    double last = stands(), most = 0, least = 1e9;
    const double high = fmax(p1->chart.duration_ms, g.practice.at.bars[g.practice.at.count - 1]);
    const int way = g.practice.map.way;
    for (int px = 1; px < 700; ++px) {
      seen(one(1, LANE_X - SCRUB_PAUSED_PX - px, LANE_Y));
      frame(0);
      const double by = way * (stands() - last);
      if (stands() < high && stands() > 0) most = fmax(most, by), least = fmin(least, by);
      last = stands();
    }
    snprintf(text, sizeof text, "%s: each px takes it on, by 10 ms at most", STILL[i].what);
    want(text, isfinite(last) && least > 0 && most <= 1 / SCRUB_SLOWEST + 1e-6, 1);
    lift();
  }

  // The ends of the song, and a finger that comes back from beyond them.
  open_play(1, "", "1111,\n1111,\n1111,", 1);
  slide(700, LANE_Y, 1800, LANE_Y, 20);
  want("no further back than the first measure", stands(), 0);
  seen(one(1, 700, LANE_Y));
  frame(0);
  want("nor then ahead of the finger", stands(), 16 / 0.72);
  lift();
  go_to(3000);
  slide(1800, LANE_Y, 520, LANE_Y, 20);
  lift();
  slide(1800, LANE_Y, 520, LANE_Y, 20);
  lift();
  slide(1800, LANE_Y, 520, LANE_Y, 20);
  want("no further on than the end", stands(), fmax(p1->chart.duration_ms, 4000));
  lift();
  play_from_here();
  frames(60 * 8);
  want("from there it is over at once, and is there again", g.paused && stands() == fmax(p1->chart.duration_ms, 4000), 1);
}

// ---- where it starts

static void exact(int rate, int judge, int audio, int automatic) {
  printf("at %d tenths, judge offset %d, audio offset %d%s\n", rate, judge, audio, automatic ? ", AUTO" : "");
  open_play(1, "OFFSET:-0.7\n", "1111,\n1111,\n1111,\n1111,", automatic);
  p1->played.judge_offset_ms = judge;
  p1->played.audio_offset_ms = audio;
  g.practice.at.speed = rate;
  go_to(3000);
  slide(LANE_X, LANE_Y, LANE_X + 97, LANE_Y, 7);
  lift();
  frame(0);
  const double start = 3000 - 81 / 0.72;  // 2887.5: on no beat, no sixteenth, no whole ms
  want("let go at an uneven ms", g.practice.at.target, start);
  want("in the second measure", g.practice.at.measure, 1);
  want("still paused, the menu there, no sound", g.paused && g.pause.open && !s_resumes && !s_dons && !s_kas, 1);
  want("nothing was sought meanwhile", s_seeks, 0);
  frames(90);
  want("nor does it creep", g.practice.at.target == start && stands() == start, 1);
  play_from_here();
  const double from = start + (fmin(0, judge) - 2000) * rate / 10.0;
  want("the attempt begins there", g.practice.start_ms, start);
  want("the lane two seconds before", fabs(g.song_ms - from) < 1e-6, 1);
  want("the music at the same, but its offset", s_seek_ms, from + game_audio_offset_ms(&g) * rate / 10.0);
  want("once, at that speed", s_seeks == 1 && s_tenths == rate && s_resumes == 1 && !s_loads, 1);
  want("the note before is out, the one after in", p1->chart.notes[5].skipped && !p1->chart.notes[6].skipped, 1);
  // By the music's clock, as main_vita.c has it: a press at the note's own time is off by nothing.
  const double due = p1->chart.notes[6].time_ms;
  for (double ms = from; ms < due - 20; ms += 16) game_update(&g, 1.f / 60, ms + game_audio_offset_ms(&g) * g.song_rate, 1, 0);
  want("nothing was judged on the way", p1->good + p1->ok + p1->bad, 0);
  game_update(&g, 1.f / 60, due + judge * g.song_rate + game_audio_offset_ms(&g) * g.song_rate, 1, automatic ? 0 : (uint32_t)g.settings.keys[KEY_LEFT_DON]);
  if (automatic) game_update(&g, 1.f / 60, due + 1 + game_audio_offset_ms(&g) * g.song_rate, 1, 0);
  want("the first note there is struck to the ms", p1->good == 1 && p1->bad == 0 && fabs(p1->chart.notes[6].offset_ms) < 1e-3, 1);
}

static void stays(void) {
  const char* const branches = "1111,\n#BRANCHSTART p,50,80\n#N\n1111,\n#E\n2222,\n#M\n11112222,\n#BRANCHEND\n1111,\n1111,";
  open_play(1, "", branches, 1);
  go_to(3100);
  slide(LANE_X, LANE_Y, LANE_X - 57, LANE_Y, 5);
  lift();
  const double start = 3100 + 41 / 0.72;
  want("let go", g.practice.at.target, start);
  static const struct { PauseRow row; const char* what; } ROWS[] = {
      {PAUSE_SPEED, "another speed"}, {PAUSE_ROUTE, "another route"}, {PAUSE_OPT_SPEED, "the notes' speed"}, {PAUSE_OPT_INVERSE, "turned colours"},
      {PAUSE_OPT_RANDOM, "shuffled ones"}, {PAUSE_OPT_DISPLAY, "no notes to see"}, {PAUSE_OPT_AUTO, "AUTO off"}, {PAUSE_OPT_NEIRO, "another drum"}};
  for (int i = 0; i < (int)(sizeof ROWS / sizeof *ROWS); ++i) {
    focus_row(ROWS[i].row);
    frame(OTPV_BTN_RIGHT);
    want(ROWS[i].what, g.practice.at.target == start && g.practice.at.position == start, 1);
  }
  want("they did change", g.practice.at.speed == 11 && g.practice.route == OTPV_ROUTE_EXPERT && p1->opt_random && p1->opt_inverse, 1);
  play_from_here();
  want("it starts there", g.practice.start_ms, start);
  run_until(start + 900);
  frame(OTPV_BTN_START);
  const double stopped = g.practice.at.target;
  want("a pause stays where it was made", stopped > start + 890 && stopped < start + 950 && stopped == g.song_ms, 1);
  frames(20);
  play_from_here();
  want("and goes on from there", g.practice.start_ms, stopped);
  frame(OTPV_BTN_START);
  frames(20);
  focus_row(PAUSE_RESTART);
  frame(OTPV_BTN_CIRCLE);
  want("a restart is at the finger's start", g.practice.at.target, start);
  frames(20);
  play_from_here();
  run_until(1e9);
  want("so is the song's end", g.paused && g.practice.at.target == start, 1);
  frames(20);
  focus_row(PAUSE_RESTART);
  frame(OTPV_BTN_CIRCLE);
  want("a restart after an attempt", g.practice.at.target, start);
  frames(20);
  focus_row(PAUSE_RESTART);
  frame(OTPV_BTN_CIRCLE);
  want("one more, with nothing played, as well", g.practice.at.target, start);
  frames(20);
  slide(LANE_X, LANE_Y, LANE_X - 57, LANE_Y, 5);
  lift();
  const double again = g.practice.at.target;
  want("dragged once more", again > start, 1);
  frames(20);
  focus_row(PAUSE_RESTART);
  frame(OTPV_BTN_CIRCLE);
  want("a restart that is the first thing after it", g.practice.at.target, again);

  // The measures by the buttons, as ever.
  open_play(1, "", "1111,\n1111,\n1111,\n1111,", 1);
  go_to(3100);
  slide(LANE_X, LANE_Y, LANE_X - 57, LANE_Y, 5);
  lift();
  focus_row(PAUSE_MEASURE);
  frame(OTPV_BTN_CIRCLE);
  frame(OTPV_BTN_RIGHT);
  want("the next measure", g.practice.at.target, 4000);
  frame(OTPV_BTN_START);
  want("given up: the very ms again", g.practice.at.target == start && g.practice.has_start, 1);
  frame(OTPV_BTN_LEFT);
  want("the one it is in", g.practice.at.target, 2000);
  frames(20);
  focus_row(PAUSE_RESTART);
  frame(OTPV_BTN_CIRCLE);
  want("and then a restart is at the first, as ever", g.practice.at.target, 0);

  // A note a finger put on the circle is played, on whichever side of it that came out.
  for (int behind = 0; behind < 2; ++behind) {
    open_play(1, "", "1111,\n1111,\n1111,", 1);
    go_to(2500);
    slide(LANE_X, LANE_Y, LANE_X + (behind ? -SCRUB_PAUSED_PX - 9 : SCRUB_PAUSED_PX + 9), LANE_Y, 4);
    lift();
    play_from_here();
    want(behind ? "12.5 ms behind the start" : "and before it", !p1->chart.notes[5].skipped && p1->chart.notes[4].skipped, 1);
    want("the start is where it was let go", g.practice.start_ms, 2500 + (behind ? 12.5 : -12.5));
    run_until(2900);
    want("it is struck", p1->good, 1);
  }
  open_play(1, "", "1111,\n1111,\n1111,", 1);
  go_to(2500);
  slide(LANE_X, LANE_Y, LANE_X - SCRUB_PAUSED_PX - 36, LANE_Y, 4);
  lift();
  play_from_here();
  want("one 50 ms behind is not", p1->chart.notes[5].skipped, 1);
}

// ---- a tap and a drag

typedef struct { int good, ok, bad, score, combo, max_combo, rolls; double gauge; } Counts;
static Counts counts(void) { return (Counts){p1->good, p1->ok, p1->bad, p1->score, p1->combo, p1->max_combo, p1->rolls, p1->gauge}; }
static int same(Counts a, Counts b) {
  return a.good == b.good && a.ok == b.ok && a.bad == b.bad && a.score == b.score && a.combo == b.combo && a.max_combo == b.max_combo &&
         a.rolls == b.rolls && a.gauge == b.gauge;
}

static void play_to(double ms, const char* body) {
  open_play(1, "", body, 0);
  play_from_here();
  while (g.song_ms < ms) game_update(&g, 0.001f, 0, 0, 0);
}

static void playing(void) {
  // Notes at 0, 500, ... of 2 to be struck as ka outside the drum.
  play_to(0, "2222,\n2222,\n2222,");
  seen(one(1, LANE_X, LANE_Y));
  frame(0);
  want("a tap on the lane is a ka, in its frame", p1->good == 1 && s_kas == 1 && !g.paused, 1);
  for (int i = 0; i < 4; ++i) seen(one(1, LANE_X + 15 * i, LANE_Y + 10 * i)), frame(0);
  lift();
  frame(0);
  want("one that slips by 45 px as well, once", p1->good == 1 && s_kas == 1 && !g.paused, 1);
  while (g.song_ms < 500) game_update(&g, 0.001f, 0, 0, 0);
  const Counts before = counts();
  slide(LANE_X, LANE_Y, LANE_X + 40, LANE_Y, 3);
  want("the next is struck as it comes down", p1->good, 2);
  seen(one(1, LANE_X + 70, LANE_Y));
  want("then it drags", held() && g.paused && s_pauses == 1, 1);
  want("the attempt is as before it", same(counts(), before), 1);
  want("its review too", g.practice.review[0].timed && !g.practice.review[1].timed && !g.practice.review[1].missed, 1);
  const double stopped = stands();
  want("the lane stopped where it was, without a leap", stopped > 500 && stopped < 600 && stopped == g.song_ms, 1);
  frame(0);
  seen(one(1, LANE_X + 70 - 72, LANE_Y));
  frame(0);
  want("and follows from there", stands(), stopped + 100);
  want("nothing more was heard or judged", s_kas == 2 && !s_dons && same(counts(), before), 1);
  lift();
  frames(30);
  want("let go: paused, to start from there", g.paused && !held() && g.practice.at.target == stopped + 100, 1);
  s_kas = 0;
  play_from_here();
  want("anew", !g.paused && p1->good == 0 && g.practice.start_ms == stopped + 100, 1);
  while (g.song_ms < 1000) game_update(&g, 0.001f, 0, 0, 0);
  seen(one(4, LANE_X, LANE_Y));
  frame(0);
  want("the drum and the judge are back", p1->good == 1 && p1->bad == 0 && s_kas == 1, 1);
  lift();

  // Down and across within one frame's samples: the stroke never came to be judged.
  play_to(490, "2222,\n2222,\n2222,");
  const Counts clean = counts();
  const TouchSample quick[] = {one(1, LANE_X, LANE_Y), one(1, LANE_X - 90, LANE_Y)};
  touch_panel_read(&panel, &g, quick, 2, 1);
  frames(3);
  want("a swipe within a frame", held() && same(counts(), clean) && !p1->pad_faces, 1);
  lift();

  // What is no drag.
  play_to(700, "2222,\n2222,\n2222,\n2222,");
  slide(LANE_X, 300, LANE_X + 60, 500, 6);
  want("across less than down", g.paused, 0);
  lift();
  slide(LANE_X, 700, LANE_X + 300, 700, 6);
  want("under the lane", g.paused, 0);
  lift();
  slide(300, LANE_Y, 800, LANE_Y, 6);
  want("from the drum on its left", g.paused, 0);
  lift();
  seen(one(1, LANE_X, LANE_Y));
  frames(40);
  seen(one(1, LANE_X + 200, LANE_Y));
  frame(0);
  want("a finger that had rested", g.paused, 0);
  lift();
  seen(two(400, 1000, LANE_X, LANE_Y));
  frame(0);
  for (int i = 0; i < 8; ++i) seen(two(400, 1000, LANE_X + 30 * i, LANE_Y)), frame(0);
  want("one of two hands on the drum", g.paused, 0);
  seen(one(2, LANE_X + 300, LANE_Y));
  frame(0);
  want("also once the other is gone", g.paused, 0);
  lift();
  want("they are all strokes, once each", s_kas + s_dons, 5);

  // Without the touch drum a finger is a pointer, and AUTO has none.
  for (int k = 0; k < 2; ++k) {
    open_play(1, "", "2222,\n2222,\n2222,", k);
    g.settings.drum_pad = k;
    play_from_here();
    run_until(700);
    const Counts was = counts();
    slide(LANE_X, LANE_Y, LANE_X - 80, LANE_Y, 4);
    want(k ? "AUTO: it drags" : "no touch drum: it drags", held() && g.paused && same(counts(), was), 1);
    lift();
    frame(0);
    want("and starts there", g.practice.has_start && g.practice.at.target == g.practice.start && g.practice.start > 700, 1);
  }

  // A long note that was just passed, and one it stopped within.
  play_to(300, "7008,\n1111,\n1111,");
  LaneShown l;
  frame(OTPV_BTN_START);
  frames(20);
  show_lane(&g, p1, &l);
  want("a balloon is there within it", note_alive(&g, &l, &p1->chart.notes[0]), 1);
  go_to(2500);
  want("not after its end", note_alive(&g, &l, &p1->chart.notes[0]), 0);
  practice_session(&g, 2500);
  go_to(100);
  want("and is again before it", note_alive(&g, &l, &p1->chart.notes[0]), 1);
}

static void paused(void) {
  open_play(1, "", "1111,\n1111,\n1111,\n1111,", 1);
  go_to(3000);
  seen(one(1, LANE_X, LANE_Y));
  seen(one(1, LANE_X + 12, LANE_Y));
  lift();
  frame(0);
  want("a tap leaves it", stands() == 3000 && !g.practice.has_start && g.paused, 1);
  slide(LANE_X, LANE_Y, LANE_X + 300, LANE_Y, 5);
  lift();
  frame(0);
  const double at = 3000 - 284 / 0.72;
  want("a drag moves it, at once", stands(), at);
  slide(300, LANE_Y, 480, LANE_Y, 5);
  lift();
  want("not on the drawer", stands(), at);
  slide(LANE_X, 700, LANE_X + 300, 700, 5);
  lift();
  want("nor under the lane", stands(), at);
  slide(LANE_X, 520, LANE_X + 20, 60, 8);
  lift();
  want("up and down it is the list's, as ever", stands(), at);

  // The buttons, another finger, a finger that is gone.
  const int focus = g.pause.focus, speed = g.practice.at.speed;
  slide(LANE_X, LANE_Y, LANE_X + 40, LANE_Y, 3);
  frame(OTPV_BTN_DOWN);
  frame(OTPV_BTN_RIGHT);
  frame(OTPV_BTN_CIRCLE);
  want("the buttons wait", g.pause.focus == focus && g.practice.at.speed == speed && !g.pause.adjusting && held(), 1);
  const double here = stands();
  seen(two(LANE_X + 40, LANE_Y, 200, 334));
  frame(0);
  seen(two(LANE_X + 40, LANE_Y, 1000, LANE_Y));
  frame(0);
  want("so does a second finger", stands() == here && g.pause.focus == focus, 1);
  seen(one(2, 1000, LANE_Y));
  frame(0);
  want("the first one gone: let go", !held() && stands() == here, 1);
  seen(one(2, 1000, LANE_Y));
  seen(one(2, 1000 - SCRUB_PAUSED_PX - 36, LANE_Y));
  frame(0);
  want("and the other goes on with it", held() && fabs(stands() - here - 50) < 1e-6, 1);
  frame(OTPV_BTN_START);
  want("START: from here", !held() && g.pause.closing && g.paused, 1);
  const double start = g.practice.at.target;
  for (int i = 0; i < 100 && g.paused; ++i) seen(one(2, 900 - 3 * i, LANE_Y)), frame(0);
  want("wherever the finger went since", !g.paused && g.practice.start_ms == start, 1);
  seen(one(2, 1500, LANE_Y));
  frame(0);
  lift();
  frame(0);
  want("which is neither a drag nor a tap any more", g.paused, 0);

  // Its rows' change is kept, not given up, by a finger on the lane; and a scene that is left has let go of it.
  open_play(1, "", "1111,\n1111,\n1111,\n1111,", 1);
  focus_row(PAUSE_SPEED);
  frame(OTPV_BTN_CIRCLE);
  frame(OTPV_BTN_L);
  slide(LANE_X, LANE_Y, LANE_X - 40, LANE_Y, 3);
  want("an adjustment is over", !g.pause.adjusting && g.practice.at.speed == 9, 1);
  g.pointer.down = 0;
  frame(0);
  want("nobody holds it any more", held(), 0);
}

// ---- nowhere else

static void elsewhere(void) {
  static const SecondSeat other = {0};
  for (int k = 0; k < 4; ++k) {
    static const char* const WHAT[] = {"a normal play", "a ghost or a partner beside it", "the dojo", "behind the curtain"};
    open_play(0, "", "2222,\n2222,\n2222,\n2222,", 0);
    while (g.song_ms < 700) game_update(&g, 0.001f, 0, 0, 0);
    g.practice_mode = k > 0;  // even then
    g.second = k == 1 ? &other : NULL;
    g.dan_mode = k == 2;
    g.intro_curtain = k == 3;
    const int marked = (note_lane_touch(&g, LANE_X, LANE_Y), g.practice.touched);
    g.practice.touched = 1;
    want(WHAT[k], lane_drags(&g) || marked || game_lane_slid(&g, LANE_X, LANE_Y, LANE_X - 300, LANE_Y), 0);
    g.practice_mode = g.dan_mode = g.intro_curtain = g.practice.touched = 0;
    g.second = NULL;
  }
  for (int drum = 0; drum < 2; ++drum) {
    open_play(0, "", "2222,\n2222,\n2222,\n2222,", 0);
    g.settings.drum_pad = drum;
    while (g.song_ms < 1000) game_update(&g, 0.001f, 0, 0, 0);
    slide(LANE_X, LANE_Y, LANE_X - 400, LANE_Y, 8);
    lift();
    want(drum ? "a normal play goes on over a swipe" : "without the touch drum too", !g.paused && !g.practice.has_start && !s_pauses && s_kas == drum, 1);
    want("which strikes once", p1->good, drum);
    const double was = g.song_ms;
    frame(OTPV_BTN_START);
    frames(20);
    slide(LANE_X, LANE_Y, LANE_X - 400, LANE_Y, 8);
    lift();
    want("nor is its pause dragged", g.paused && !held() && fabs(g.song_ms - was) < 20, 1);
  }
}

// ---- a long chart

static double now_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}
static void long_chart(void) {
  enum { MEASURES = 1500 };
  char* const body = malloc(MEASURES * 40);
  int n = sprintf(body, "#HBSCROLL\n");
  for (int i = 0; i < MEASURES; ++i) n += sprintf(body + n, "#BPMCHANGE %d\n1121\n#SCROLL %d.5\n2112,\n", 100 + i % 97, i % 3);
  open_play(1, "", body, 1);
  free(body);
  go_to(p1->chart.duration_ms / 2);
  double begun = now_us();
  slide(LANE_X, LANE_Y, LANE_X - SCRUB_PAUSED_PX, LANE_Y, 1);
  begun = now_us() - begun;
  double moved = now_us();
  double sum = 0;
  for (int i = 0; i < 100000; ++i) sum += scrub_at(&g.practice.map, LANE_X - i % 700);
  moved = now_us() - moved;
  printf("     %d notes, %d tempos: %.0f us to take hold (two frames with it), %.3f us a move (%g)\n", p1->chart.note_count, p1->chart.clock_count, begun,
         moved / 100000, sum > 0 ? 1.0 : 0.0);
  want("a long chart is held", held() && p1->chart.note_count == 8 * MEASURES && p1->chart.clock_count >= MEASURES, 1);
  want("a move is nothing beside a frame", moved / 100000 < 100, 1);
  const OtpvNote* const notes = p1->chart.notes;
  seen(one(1, LANE_X - 500, LANE_Y));
  frame(0);
  want("nothing is made anew or sought on the way", p1->chart.notes == notes && !s_seeks && !s_loads, 1);
  lift();
}

static void times(void) {
  static const struct { double ms; const char* text; } T[] = {{0, "0:00.000"}, {83456.4, "1:23.456"}, {59999.6, "1:00.000"}, {-1500, "-0:01.500"}, {-0.2, "0:00.000"}, {3725001, "62:05.001"}};
  for (int i = 0; i < (int)(sizeof T / sizeof *T); ++i) {
    char text[24];
    scrub_time(text, sizeof text, T[i].ms);
    want(T[i].text, strcmp(text, T[i].text), 0);
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  pictures_at_once();
  mapping();
  exact(10, 0, 0, 1);
  exact(10, 0, 0, 0);
  exact(5, -30, 40, 0);
  exact(17, 25, -60, 0);
  stays();
  playing();
  paused();
  elsewhere();
  long_chart();
  times();
  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
