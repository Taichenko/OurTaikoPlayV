// Drumrolls on the lane, by the game's own code: where their heads and tails are at every frame, that nothing shows
// where head, strip and tail meet, and how the hits, the count and the sound go from one to the next.
//   roll_lane_test <empty folder> <rolls: rolls.tja and rolls.txt> [<skin>]
// rolls.txt is what upstream's reader makes of rolls.tja (rolls.py, by tja_upstream.py), and the places are worked out
// here anew: TJAParser NoteScroll.cs Place, ScrollClockTimeline.cs At16. The strip: NoteLaneRenderer.cs Render.
#include "pictures.h"
#include "play_test.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats a pixel

#define FRAME_MS (1000.0 / 60.0)

// ---------------------------------------------------------------- where they are

typedef struct { int kind, mode; double time, end, bpm, sx, sy, clock, end_clock; } Roll;
typedef struct { double time, raw, clock, bpm; } Point;
static Roll s_roll[128];
static Point s_point[64];
static int s_rolls, s_points;

static void read_table(const char* dir) {
  char path[600], line[400];
  snprintf(path, sizeof path, "%s/rolls.txt", dir);
  FILE* f = fopen(path, "rb");
  if (!f) { printf("no %s\n", path); exit(2); }
  while (fgets(line, sizeof line, f)) {
    Roll r;
    Point p;
    if (sscanf(line, "long %d %lf %lf %lf %lf %lf %d %lf %lf", &r.kind, &r.time, &r.end, &r.bpm, &r.sx, &r.sy, &r.mode, &r.clock, &r.end_clock) == 9)
      s_roll[s_rolls++] = r;
    else if (sscanf(line, "clock %lf %lf %lf %lf", &p.time, &p.raw, &p.clock, &p.bpm) == 4) s_point[s_points++] = p;
  }
  fclose(f);
}

static double whole(double ms) { return trunc(round(ms * 1e6) / 1e6); }  // TjaTime.Ms
static double clock16(double ms) {
  int at = 0;
  while (at + 1 < s_points && whole(s_point[at + 1].time) <= ms) ++at;
  return s_point[at].clock * 16 + (ms - s_point[at].raw) * s_point[at].bpm / 15000.0;
}
// Of a head at `time` / `clock`, or a tail: both go by the head's tempo and scroll.
static void place(const Roll* r, double time, double clock, double now, double* x, double* y) {
  const double ms = whole(now);
  if (r->mode == 0) {
    *x = trunc(r->sx * (time - ms) * r->bpm / 240000.0 * 1440.0);
    *y = trunc(r->sy * (time - ms) * r->bpm / 240000.0 * 1440.0);
  } else {
    const double left = clock * 16 - clock16(ms);
    *x = trunc((r->mode == 1 ? 1 : r->sx) * left / 16 * 1440.0);
    *y = trunc((r->mode == 1 ? 0 : r->sy) * left / 16 * 1440.0);
  }
}

static void open_rolls(const char* dir, const char* name) {
  char path[600], to[600], part[4096];
  snprintf(path, sizeof path, "%s/%s", dir, name);
  snprintf(to, sizeof to, "%s/branch.tja", s_dir);  // open_chart's: the folder's only song
  FILE *from = fopen(path, "rb"), *out = fopen(to, "wb");
  if (!from || !out) { printf("no %s\n", path); exit(2); }
  for (size_t n; (n = fread(part, 1, sizeof part, from)) > 0;) fwrite(part, 1, n, out);
  fclose(from);
  fclose(out);
  const OtpvCallbacks cb = {act, NULL};
  game_fini(&g);
  game_init(&g, s_dir, NULL, NULL, cb);
  g.sel_song = p1->sel_course = 0;
  p1->auto_play = 0;
  begin();
}

static void places(void) {
  printf("where heads and tails are\n");
  OtpvNote* longs[128];
  int n = 0, unlike = 0, frames = 0, jumps = 0;
  double most = 0;
  for (int i = 0; i < p1->chart.note_count; ++i)
    if (note_is_long(&p1->chart.notes[i]) && n < 128) longs[n++] = &p1->chart.notes[i];
  want("as many long notes as upstream reads", n, s_rolls);
  for (int i = 0; i < n && i < s_rolls; ++i)
    unlike += longs[i]->kind != s_roll[i].kind || fabs(longs[i]->time_ms - s_roll[i].time) > 1e-6 || fabs(longs[i]->end_ms - s_roll[i].end) > 1e-6 ||
              longs[i]->bpm != s_roll[i].bpm || longs[i]->scroll != s_roll[i].sx || longs[i]->scroll_y != s_roll[i].sy;
  want("whose kinds, times, tempos and scrolls differ", unlike, 0);
  const double to = p1->chart.notes[p1->chart.note_count - 1].time_ms;
  int length[128][2];
  for (int f = 0; (f - 120) * FRAME_MS < to; ++f) {
    const double now = (f - 120) * FRAME_MS;
    const LaneClock clock = lane_clock(&p1->chart, now, 1);
    for (int i = 0; i < n && i < s_rolls; ++i, ++frames) {
      float x, y, tx, ty;
      double wx, wy, wtx, wty;
      note_place(&clock, longs[i], &x, &y, &tx, &ty);
      place(&s_roll[i], s_roll[i].time, s_roll[i].clock, now, &wx, &wy);
      place(&s_roll[i], s_roll[i].end, s_roll[i].end_clock, now, &wtx, &wty);
      if (most < 1 && (x != wx || y != wy || tx != wtx || ty != wty)) printf("     %d at %.9f: %g %g %g %g, wanted %g %g %g %g\n", i, now, x, y, tx, ty, wx, wy, wtx, wty);
      most = fmax(most, fmax(fmax(fabs(x - wx), fabs(y - wy)), fmax(fabs(tx - wtx), fabs(ty - wty))));
      // Each end is cut to a whole pixel by itself, so the length is one off at most.
      const int is[2] = {(int)(tx - x), (int)(ty - y)};
      if (f) jumps += abs(is[0] - length[i][0]) > 2 || abs(is[1] - length[i][1]) > 2;
      length[i][0] = is[0];
      length[i][1] = is[1];
    }
  }
  printf("     %d places\n", frames);
  want("the furthest from upstream's, in design pixels", most, 0);
  want("frames in which a length jumps", jumps, 0);
}

// ---------------------------------------------------------------- how they look

static void colour(double x, double y, float out[3]) {  // of the screen's pixel at a design place
  const int px = (int)floor(DSX(x)), py = (int)floor(DSY(y));
  memset(out, 0, 3 * sizeof *out);
  if (px >= 0 && px < OTPV_SCREEN_W && py >= 0 && py < OTPV_SCREEN_H)
    memcpy(out, gfx_soft_pixels() + ((size_t)py * OTPV_SCREEN_W + (size_t)px) * 3, 3 * sizeof *out);
}
static double unlike(const float a[3], const float b[3]) { return fmax(fmax(fabsf(a[0] - b[0]), fabsf(a[1] - b[1])), fabsf(a[2] - b[2])); }

// Each roll by itself over one colour, each frame it is on the lane. notes_atlas.png is read by the point (its .meta:
// filterMode 0) and every column of a strip is the same, as is the tail's first: from the head's edge to the tail all
// columns look alike, however long the strip. Slanted ones are looked at along lines beside the axis: 34 out both are
// full, 68 out only the large one is.
static int strips_of(const Roll* r, int n) {
  int strips = 0;
  for (int i = 0; i < n; ++i) strips += r[i].kind <= OTPV_NOTE_BIG_ROLL;
  return strips;
}

static void seams(void) {
  printf("how the parts meet\n");
  static const double OFF[] = {-68, -34, 0, 34, 68};
  static const uint32_t UNDER = OTPV_RGB(40, 90, 160);
  LaneShown lane;
  OtpvNote* const all = p1->chart.notes;
  const int count = p1->chart.note_count;
  double worst = 0;
  int looked = 0, bad = 0, bad_frames = 0, frames = 0, widest = 0, strips = 0, seen = 0;
  float under[3], full[3];
  gfx_soft_clear(UNDER);
  colour(960, 540, under);
  gfx_rect(0, 0, 960, 544, OTPV_RGB(248, 184, 0));  // the strips' own colour
  colour(960, 540, full);
  for (int lower = 0; lower < 2; ++lower)
    for (int i = 0; i < count; ++i) {
      if (all[i].kind != OTPV_NOTE_ROLL && all[i].kind != OTPV_NOTE_BIG_ROLL) continue;
      const int large = all[i].kind == OTPV_NOTE_BIG_ROLL, before = frames;
      ++strips;
      p1->chart.notes = &all[i];
      p1->chart.note_count = 1;
      for (double now = all[i].time_ms - 2500; now < all[i].end_ms + 2500; now += FRAME_MS * 3) {
        g.song_ms = now;
        show_lane(&g, p1, &lane);
        if (lower) {
          lane.judge_y += LANES[1].top - LANES[0].top;
          lane.at = &LANES[1];
        }
        float x, y, tx, ty;
        note_place(&lane.clock, &all[i], &x, &y, &tx, &ty);
        const double dx = tx - x, dy = ty - y, length = sqrt(dx * dx + dy * dy);
        if (fmax(x, tx) + lane.judge_x < 0 || fmin(x, tx) + lane.judge_x > 1920 || length < 100) continue;
        gfx_soft_clear(UNDER);
        draw_lane_notes(&g, &lane);
        const double ux = dx / length, uy = dy / length;
        int here = 0;
        for (double at = 98; at < length + 10; at += 1)
          for (int k = 0; k < 5; ++k) {
            const double px = lane.judge_x + x + ux * at - uy * OFF[k], py = lane.judge_y + y + uy * at + ux * OFF[k];
            if (px < 2 || px > 1917 || py < 4 || py > 1070) continue;
            float is[3];
            colour(px, py, is);
            const double off = unlike(is, k > 0 && k < 4 || large ? full : under);
            ++looked;
            if (off > 0.01) { ++bad; ++here; }
            worst = fmax(worst, off);
          }
        ++frames;
        bad_frames += here > 0;
        if (here > widest) widest = here;
      }
      seen += frames > before;
    }
  p1->chart.notes = all;
  p1->chart.note_count = count;
  printf("     %d frames, %d places looked at, the worst %.3f off, %d of one frame\n", frames, looked, worst, widest);
  printf("     %d of %d strips are long enough to show between head and tail\n", seen, strips);
  want("strips drawn, on both lanes", strips, 2 * strips_of(s_roll, s_rolls));
  want("frames with a seam", bad_frames, 0);
  want("places of another colour", bad, 0);
}

// LaneCull.MojiReach: a roll's words go where both of its ends are 128 past the screen's left edge, not the lane's.
static void words(void) {
  printf("a roll's words left of the lane\n");
  static const float AT[] = {300, 0, -140};
  const OtpvNote* n = p1->chart.notes;
  while (!note_is_long(n)) ++n;
  for (int i = 0; i < 2; ++i) {  // asked for, then there
    note_caption(n, n->moji, WHITE, 900, 200, 860, 200);
    skin_frame();
  }
  for (int i = 0; i < 3; ++i) {
    gfx_soft_clear(0xFF000000);
    note_caption(n, n->moji, WHITE, AT[i], 200, AT[i] - 40, 200);
    int lit = 0;
    for (int y = 80; y < 200; ++y)
      for (int x = 0; x < 250; ++x) {
        float is[3];
        colour(x * 2, y * 2, is);
        lit += is[0] + is[1] + is[2] > 0.1f;
      }
    printf("     its head at %g: %d lit\n", AT[i], lit);
    want("drawn", lit > 0, i < 2);
  }
}

// ---------------------------------------------------------------- what is struck

static OtpvNote* long_at(int i) {
  for (int k = 0; k < p1->chart.note_count; ++k)
    if (note_is_long(&p1->chart.notes[k]) && !i--) return &p1->chart.notes[k];
  return NULL;
}
static void go(double ms, unsigned press) { game_update(&g, (float)(FRAME_MS / 1000), ms, 1, press); }
#define PRESS_DON OTPV_BTN_SQUARE
#define PRESS_KA OTPV_BTN_L

// PlaySession.cs AutoLongRate, AutoLongHits: 30 a second from the start on, the last on the tail; a balloon's evenly.
static int auto_hits(const Roll* r, int needed, double now) {
  if (now < r->time) return 0;
  const double length = (r->end - r->time) / 1000, rate = needed > 1 ? fmin(60, (needed - 1) / length) : 30;
  const int n = (int)(fmin(now - r->time, r->end - r->time) / 1000 * rate + 1e-9) + 1;
  return needed && n > needed ? needed : n;
}

static void automatic(const char* dir) {
  printf("AUTO: the hits, the count and the sounds\n");
  open_rolls(dir, "rolls.tja");
  p1->auto_play = 1;
  s_drums = 0;
  int unlike = 0, counted = 0, sounded = 0, notes = 0, total = 0;
  double last = -1e9, now = 0;
  int shown = 0;
  for (int f = 0; now < 47000; ++f) {
    now = f * FRAME_MS;
    go(now, 0);
    total = notes = 0;
    for (int i = 0; i < s_rolls; ++i) {
      const int hits = auto_hits(&s_roll[i], long_at(i)->balloon_hits, now), before = f ? auto_hits(&s_roll[i], long_at(i)->balloon_hits, now - FRAME_MS) : 0;
      unlike += long_at(i)->roll_hits != hits;
      total += hits;
      // DrumrollCounterView.RecordHit: the roll's own hits, from the last hit on for the clip's 2.698 s.
      if (s_roll[i].kind <= OTPV_NOTE_BIG_ROLL && hits > before) { shown = hits; last = now; }
    }
    for (int i = 0; i < p1->chart.note_count; ++i) notes += !note_is_long(&p1->chart.notes[i]) && p1->chart.notes[i].time_ms <= now;
    const int up = now - last < 2698 - 0.01;
    counted += up != (p1->roll_counter_timer > 0.001f) || (up && (p1->roll_counter != shown || fabs(p1->roll_counter_timer - (2.698 - (now - last) / 1000)) > 0.002));
    sounded += s_drums != total + notes;
  }
  printf("     %d hits\n", total);
  want("longs, frame by frame, with other hits than upstream's", unlike, 0);
  want("frames with another count shown", counted, 0);
  want("frames with more or fewer sounds than strikes", sounded, 0);
  want("all of them scored", p1->rolls, total);
}

// PlaySession.Hit: the notes of its colour first, as far as 不可 reaches; then the first long note under the press.
static void by_hand(const char* dir) {
  printf("a player's hits from one to the next\n");
  open_rolls(dir, "rolls.tja");
  int wanted[4] = {0}, between = 0;
  for (int f = 0; f * FRAME_MS < 3950; ++f) {
    const double now = f * FRAME_MS;
    const int before = p1->rolls;
    go(now, now < 1900 ? 0 : f % 2 ? PRESS_KA : PRESS_DON);
    int in = 0;
    for (int i = 0; i < 4; ++i)
      if (now >= s_roll[i].time && now <= s_roll[i].end) { ++wanted[i]; in = 1; }
    between += p1->rolls - before != in;
  }
  want("frames whose press did not count, or did beside a roll", between, 0);
  for (int i = 0; i < 4; ++i) want("each roll's own hits", long_at(i)->roll_hits, wanted[i]);
  want("the count shown is the last one's", p1->roll_counter, wanted[3]);

  // 62.5 ms a slot: a roll to 437.5, a don at 500.
  static const char NEXT[] = "50000008100000000000000000000000,";
  open_chart("", NEXT, 0);
  go(0, PRESS_DON);
  go(437.5, PRESS_KA);
  want("the first moment and the last both count", p1->rolls, 2);
  open_chart("", NEXT, 0);
  go(380, PRESS_DON);
  want("a don further than 108 ms before the next don", p1->rolls == 1 && p1->bad == 0, 1);
  go(400, PRESS_KA);
  want("a ka within it", p1->rolls == 2 && p1->bad == 0, 1);
  go(420, PRESS_DON);
  want("a don within it is the don's", p1->rolls == 2 && p1->bad == 1, 1);
  go(436, PRESS_DON);
  want("which is gone: the roll's again", p1->rolls == 3 && p1->bad == 1, 1);
  go(438, PRESS_KA);
  want("behind the tail nothing", p1->rolls, 3);
  want("the roll scrolls on", note_alive(&g, &(LaneShown){.seat = p1}, &p1->chart.notes[0]), 1);

  // A note ends an open roll where it stands (TjaParser.cs), and a roll then a balloon.
  open_chart("BALLOON:3\n", "5000100070080000,", 0);
  want("ended by the note", p1->chart.notes[0].end_ms, 500);
  go(100, PRESS_KA);
  go(1000, PRESS_KA);
  want("no ka for a balloon", p1->rolls, 1);
  want("the roll's count stays", p1->roll_counter == 1 && p1->roll_counter_timer > 0 && !p1->is_balloon_active, 1);
  go(1010, PRESS_DON);
  want("beside the balloon's", p1->roll_counter == 1 && p1->roll_counter_timer > 0 && p1->active_balloon_rem == 2, 1);
}

// PlaySession.CanHitLong: time >= max(its start, practiceStart).
static void practised(void) {
  printf("practice from inside a roll\n");
  open_chart("", "1111,\n5000000000000008,\n1111,", 0);
  g.practice_mode = 1;
  begin();
  practice_session(&g, 3000);
  g.paused = 0;
  g.song_running = 1;
  g.song_ms = 2600;
  p1->press_age_ms = g.late_ms = 0;
  judge_press(&g, p1, 0);
  want("a press on the way there", p1->rolls, 0);
  g.song_ms = 3000;
  judge_press(&g, p1, 0);
  want("a press from there on", p1->rolls, 1);
  g.practice_mode = 0;
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  s_dir = argv[1];
  pictures_at_once();
  read_table(argv[2]);
  open_rolls(argv[2], "rolls.tja");
  places();
  automatic(argv[2]);
  by_hand(argv[2]);
  practised();
  if (argc > 3) {
    open_rolls(argv[2], "rolls.tja");
    skin_set_root(argv[3]);
    seams();
    words();
  }
  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all passed\n");
  return s_fail;
}
