// Two lanes in one play, by the game's own code: the player's, and one struck from outside at given times, as by a
// recording or by a player at another console. Each has a chart, options and rules of its own, and nothing done on the
// one shows in the other.
//   seats_test <empty folder> [<skin> <stage> <fonts>]
// Upstream's word for it: PlayScene.cs gives every seat its PlayerLane, with a PlaySession, a chart and options of its
// own. A seat of two is held against the same play alone, field by field.
#include "play_test.h"

static OtpvSeat* const p2 = &g.seats[1];
#define FRAME_MS (1000.0 / 60.0)
#define PLAY_MS 40000.0  // for every one: what runs down in a seat goes on after its last note

#define JUDGE_MS 20  // offset B, which is the player's and not the recording's

// How one plays: every `every`th note, so late; a hit on a roll each frame that is a multiple of `roll`.
typedef struct { int course, inverse, speed; int every, roll; double late_ms; int recorded; } Player;

static const char CHART[] =
    "TITLE:Two\nBPM:120\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\nBALLOON:6\n#START\n"
    "1212112211221122,\n3000400030004000,\n60000000,\n00000008,\n70000000,\n00800000,\n#GOGOSTART\n1212112211221122,\n#GOGOEND\n"
    "#SECTION\n1111,\n#BRANCHSTART p,60,90\n#N\n1010,\n1010,\n#E\n11101110,\n11101110,\n#M\n1122112211221122,\n1122112211221122,\n"
    "#BRANCHEND\n1212112211221122,\n,\n#END\n"
    "COURSE:Easy\nLEVEL:3\nBALLOON:4\n#START\n"
    "1010,\n2020,\n50000000,\n00000008,\n70000000,\n00800000,\n1110,\n1020,\n#SECTION\n1111,\n#BRANCHSTART p,60,90\n#N\n1010,\n1010,\n"
    "#E\n1110,\n1110,\n#M\n1111,\n1111,\n#BRANCHEND\n1212,\n,\n#END\n";
static const Player CAREFUL = {3, 0, 10, 1, 4, JUDGE_MS, 0}, HASTY = {0, 1, 20, 2, 9, 60, 1};

static int s_saved[2][3], s_saves;  // course, score, crown of the records kept
static int keep(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)r;
  if (a == OTPV_ACT_SAVE_SCORE && s_saves < 2) {
    s_saved[s_saves][0] = c;
    s_saved[s_saves][1] = sc;
    s_saved[s_saves++][2] = cr;
  }
  return 0;
}

static void sit(OtpvSeat* seat, const Player* who) {
  seat->sel_course = course_index(&g.songs[0], who->course);
  seat->opt_inverse = who->inverse;
  seat->opt_speed = who->speed;
  seat->recorded = who->recorded;
}

// The press of the frame that ends now: the player's by the touch drum's way in, the bits of its keys and above them
// which came first; the recording's at its own time.
static void strike(OtpvSeat* seat, const Player* who, int frame) {
  const double to = g.song_ms, from = to - FRAME_MS;
  for (int i = 0; i < seat->chart.note_count; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    if (!branch_active(&seat->chart, n->branch, n->route)) continue;
    const double at = note_is_long(n) ? to : n->time_ms + who->late_ms;
    if (note_is_long(n) ? to < n->time_ms || to >= n->end_ms || frame % who->roll : i % who->every || at <= from || at > to) continue;
    const int ka = n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA;
    if (who->recorded) strike_at(&g, seat, at, ka, i >> 1 & 1, 0);
    else seat->pad_faces = 1 << (ka ? KEY_LEFT_KA : KEY_LEFT_DON) | STRUCK_FIRST(ka ? KEY_LEFT_KA : KEY_LEFT_DON);
    return;
  }
}

// Of all a seat was in every frame: what has run down by the end is in it too. A chart is told by its address alone.
static uint64_t s_was[OTPV_SEATS];
static void trace(int i) {
  static OtpvSeat now;
  memcpy(&now, &g.seats[i], sizeof now);
  memset(&now.chart, 0, sizeof now.chart);
  now.inputs = NULL;
  for (size_t at = 0; at + 4 <= sizeof now; at += 4) {
    uint32_t word;
    memcpy(&word, (const char*)&now + at, 4);
    s_was[i] = (s_was[i] ^ word) * 1099511628211u;
  }
}

static int same(const void* a, const void* b, size_t size, const char* of) {
  for (size_t i = 0; i < size; ++i)
    if (((const char*)a)[i] != ((const char*)b)[i]) {
      printf("     %s differs at byte %zu\n", of, i);
      return 0;
    }
  return 1;
}

// Everything but the second seat: the first, the clocks and what they share.
static void keep_rest(OtpvGame* rest) {
  memcpy(rest, &g, sizeof g);
  memset(&rest->seats[1], 0, sizeof rest->seats[1]);
}

// The second seat's drum comes `behind_ms` after the song, every fourth stretch of frames in silence. Nothing else may
// move for it, nor anything of it ahead of the time it is given.
static int s_others, s_ahead, s_strikes;
static void drum_behind(const Player* who, int frame, double behind_ms) {
  static OtpvGame before, after;
  const double to = g.song_ms - behind_ms;
  const int silent = frame / 20 % 4 == 0;
  keep_rest(&before);
  for (int i = 0; i < p2->chart.note_count; ++i) {
    const OtpvNote* n = &p2->chart.notes[i];
    if (note_is_long(n) || i % who->every) continue;
    const double at = n->time_ms + who->late_ms;
    if (at <= to - FRAME_MS || at > to) continue;
    strike_at(&g, p2, at, n->kind == OTPV_NOTE_KA || n->kind == OTPV_NOTE_BIG_KA, 0, silent);
    ++s_strikes;
  }
  advance_to(&g, p2, to, silent);
  keep_rest(&after);
  s_others |= !same(&before, &after, sizeof after, "the rest of the game");
  for (int i = 0; i < p2->chart.note_count; ++i)
    s_ahead |= p2->chart.notes[i].state && p2->chart.notes[i].time_ms > to + 200;
}

static double s_behind_ms;
static void play(const Player* one, const Player* two) {
  char path[600];
  snprintf(path, sizeof path, "%s/two.tja", s_dir);
  FILE* f = fopen(path, "wb");
  if (!f) { printf("cannot write %s\n", path); exit(2); }
  fputs(CHART, f);
  fclose(f);
  game_fini(&g);
  game_init(&g, s_dir, NULL, NULL, (OtpvCallbacks){keep, NULL});
  g.sel_song = 0;
  g.settings.judge_offset_ms = JUDGE_MS;
  sit(p1, one);
  if (two) {
    sit(p2, two);
    p2->has_chart = songlib_load_chart(&g.songs[0], p2->sel_course, &p2->chart);
    want("the second chart is read", p2->has_chart, 1);
  }
  begin();
  g.songs[0].server = 1;  // what a record is made for
  p1->input_count = 0;
  if (two) {
    take_settings(&g, p2);
    prepare_notes(&g, p2);
    begin_seat(&g, p2, 0);
  }
  const Player* const who[OTPV_SEATS] = {one, two};
  s_was[0] = s_was[1] = 0;
  want("the play has its end in it", p1->chart.duration_ms < PLAY_MS - 1000 && (!two || p2->chart.duration_ms < PLAY_MS - 1000), 1);
  for (int frame = 0; g.song_ms < PLAY_MS; ++frame) {
    g.real_ms += FRAME_MS;
    g.song_ms += FRAME_MS;
    for (int i = 0; i < OTPV_SEATS; ++i) {
      OtpvSeat* const seat = &g.seats[i];
      if (!who[i]) continue;
      run_lane_effects(seat, (float)(FRAME_MS / 1000), (float)(FRAME_MS / 1000));
      seat->gogo_active = branch_gogo_at(&seat->chart, g.song_ms, NULL);
      seat->cur_bpm = branch_bpm_at(&seat->chart, g.song_ms);
      if (i && s_behind_ms) drum_behind(two, frame, s_behind_ms);
      else {
        strike(seat, who[i], frame);
        advance_seat(&g, seat, 0);
      }
      show_play_visuals(&g, seat);
      trace(i);
    }
  }
}

// What a play left, without what tells one copy in memory from another.
typedef struct { OtpvSeat seat; OtpvNote notes[256]; OnlineInput inputs[256]; } Left;
static void take(const OtpvSeat* seat, Left* out) {
  memset(out, 0, sizeof *out);
  memcpy(&out->seat, seat, sizeof *seat);
  if (seat->chart.note_count > 256 || seat->input_count > 256) { printf("too long a play\n"); exit(2); }
  memcpy(out->notes, seat->chart.notes, sizeof *out->notes * (size_t)seat->chart.note_count);
  if (seat->input_count) memcpy(out->inputs, seat->inputs, sizeof *out->inputs * (size_t)seat->input_count);
  memset(&out->seat.chart, 0, sizeof out->seat.chart);
  out->seat.inputs = NULL;
}

extern void gfx_soft_clear(uint32_t color);
extern const uint32_t* gfx_soft_pixels(void);
#define PAGES 4
#define PICTURE ((size_t)OTPV_SCREEN_W * OTPV_SCREEN_H * 3)  // as gfx_soft.c has it: a float a colour
static void draw_page(int page) {
  if (page == 0) {
    draw_branch_lane(&g, p2, 276, 0);
    draw_soul_gauge(&g, p2, &LANES[0]);
    draw_soul(&g, p2, &LANES[0], 0);
    draw_flights(&g, p2, &LANES[0]);
    draw_judge_counter(p2, &LANES[0]);
    draw_ending(&g, p2, &LANES[0]);
  }
  if (page == 1) draw_result_score_page(&g, p2, 0, 1);
  if (page == 2) draw_result_timing_page(&g, p2, 0, 1);
  if (page == 3) {
    draw_option_panel(&g, p2);
    draw_result_pager(p2, 1, (float)PAGER_X[0], (float)PAGER_Y[0]);
  }
}
// What is drawn of the second seat, in pictures. Words come with the second frame they are asked for in.
static void draw_second(uint32_t* out) {
  for (int page = 0; page < PAGES; ++page) {
    for (int i = 0; i < 2; ++i) {
      gfx_soft_clear(OTPV_RGB(18, 22, 42));
      text_frame();
      draw_page(page);
    }
    memcpy(out + (size_t)page * PICTURE, gfx_soft_pixels(), PICTURE * 4);
  }
}

// It is the same whatever the first is: as it was, nothing at all, or everything at once.
static void draw_apart(char** argv) {
  static OtpvSeat first;
  const size_t size = PAGES * PICTURE;
  uint32_t *seen = malloc(size * 4), *again = malloc(size * 4);
  char path[600];
  skin_set_root(argv[2]);
  stage_set_root(argv[3]);
  static const char* const FONTS[3] = {"ui", "title", "zh"};
  static const int FACES[3] = {GFX_FONT_UI, GFX_FONT_TITLE, GFX_FONT_ZH};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s.ttf", argv[4], FONTS[i]);
    gfx_font_load(FACES[i], path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[4]);
  ui_font_load_table(path);
  g.ending_active = 1;
  g.ending_t = 1;
  p2->option_open = 1;
  p2->option_timer = 1;
  for (int i = 1; i < 600; ++i) result_seq_update(&p2->res_seq, i * 1000 / 60.0);
  memcpy(&first, p1, sizeof first);
  draw_second(seen);
  for (int page = 0; page < PAGES; ++page) {
    int drawn = 0;
    for (size_t i = 0; i < PICTURE; ++i) drawn += seen[(size_t)page * PICTURE + i] != seen[i % 3];
    snprintf(path, sizeof path, "picture %d has 2P in it", page);
    want(path, drawn > 5000, 1);
  }
  for (int fill = 0; fill < 2; ++fill) {
    memset(p1, fill, sizeof *p1);
    memset(&p1->chart, 0, sizeof p1->chart);
    draw_second(again);
    want(fill ? "and the same beside a seat full of things" : "the same beside an empty seat", !memcmp(seen, again, size * 4), 1);
  }
  memcpy(p1, &first, sizeof first);
  free(seen);
  free(again);
}

int main(int argc, char** argv) {
  static Left careful, hasty, left, right;
  if (argc < 2) return 2;
  s_dir = argv[1];

  play(&CAREFUL, NULL);
  take(p1, &careful);
  const uint64_t careful_was = s_was[0];
  play(&HASTY, NULL);
  take(p1, &hasty);
  const uint64_t hasty_was = s_was[0];
  play(&CAREFUL, &HASTY);
  take(p1, &left);
  take(p2, &right);
  printf("1P: score %d good %d ok %d bad %d rolls %d combo %d gauge %.2f route %d\n", p1->score, p1->good, p1->ok, p1->bad,
         p1->rolls, p1->max_combo, p1->gauge, p1->branch.current);
  printf("2P: score %d good %d ok %d bad %d rolls %d combo %d gauge %.2f route %d\n", p2->score, p2->good, p2->ok, p2->bad,
         p2->rolls, p2->max_combo, p2->gauge, p2->branch.current);

  printf("each as if alone\n");
  want("1P's seat", same(&left.seat, &careful.seat, sizeof left.seat, "the seat"), 1);
  want("1P's notes", same(left.notes, careful.notes, sizeof left.notes, "a note"), 1);
  want("1P's presses", same(left.inputs, careful.inputs, sizeof left.inputs, "a press"), 1);
  want("1P's every frame", s_was[0] == careful_was && careful_was != hasty_was, 1);
  want("2P's every frame", s_was[1] == hasty_was, 1);
  want("2P's seat", same(&right.seat, &hasty.seat, sizeof right.seat, "the seat"), 1);
  want("2P's notes", same(right.notes, hasty.notes, sizeof right.notes, "a note"), 1);
  want("2P's presses", same(right.inputs, hasty.inputs, sizeof right.inputs, "a press"), 1);

  want("neither has the other's rules", p1->played.judge_offset_ms == JUDGE_MS && p2->played.judge_offset_ms == 0, 1);
  want("a recording is not recorded", p1->input_count > 0 && p2->input_count == 0, 1);

  printf("the second behind the song\n");
  static int counts[2][6];
  for (int late = 0; late < 2; ++late) {
    s_behind_ms = late ? 300 : 1e-6;
    s_strikes = 0;
    play(&CAREFUL, &HASTY);
    const int now[6] = {p2->good, p2->ok, p2->bad, p2->rolls, p2->score, p2->max_combo};
    memcpy(counts[late], now, sizeof now);
    want("1P's every frame", s_was[0] == careful_was, 1);
  }
  s_behind_ms = 0;
  printf("     %d strikes, good %d ok %d bad %d rolls %d\n", s_strikes, counts[1][0], counts[1][1], counts[1][2], counts[1][3]);
  want("struck", s_strikes > 10 && counts[0][1] > 0 && counts[0][2] > 0, 1);
  want("counts the same", !memcmp(counts[0], counts[1], sizeof counts[0]), 1);
  want("and moves nothing but its seat", s_others, 0);
  want("up to its own time", s_ahead, 0);
  play(&CAREFUL, &HASTY);

  printf("and not each other's\n");
  want("1P misses nothing", p1->bad == 0 && p1->ok == 0 && p1->good > 60, 1);
  want("whose combo is all of it", p1->combo == p1->good && p1->max_combo == p1->good, 1);
  want("the gauge is full", p1->gauge, 10000);
  want("2P hits every second one, late", p2->good == 0 && p2->ok > 0 && p2->bad > 0, 1);
  want("whose combo does not grow", p2->max_combo, 2);  // where a branch leaves out the note between
  want("nor the gauge", p2->gauge < 3000, 1);
  want("the scores", p1->score > p2->score && p2->score > 0, 1);
  want("the rolls", p1->rolls != p2->rolls && p2->rolls > 0, 1);
  want("the routes", p1->branch.current == OTPV_ROUTE_MASTER && p2->branch.current == OTPV_ROUTE_NORMAL, 1);
  want("the colours of one chart alone are swapped", p2->chart.notes[0].kind == OTPV_NOTE_KA && p1->chart.notes[0].kind == OTPV_NOTE_DON, 1);

  printf("windows of their own\n");
  double w[OTPV_SEATS][3];
  p1->played.judge_custom = p2->played.judge_custom = 1;
  for (int i = 0; i < 3; ++i) p1->played.judge_ms[i] = 10 + i, p2->played.judge_ms[i] = 50 + i;
  for (int i = 0; i < OTPV_SEATS; ++i) play_windows(&g, &g.seats[i], &w[i][0], &w[i][1], &w[i][2]);
  want("both seats", w[0][0] == 10 && w[0][1] == 11 && w[0][2] == 12 && w[1][0] == 50 && w[1][1] == 51 && w[1][2] == 52, 1);
  p1->played.judge_custom = p2->played.judge_custom = 0;

  printf("the results\n");
  s_saves = 0;
  g.songs[0].server = 0;
  const int first = p1->score;
  finish_seat(&g, p1);
  p1->res_page = p2->res_page = 1;
  finish_seat(&g, p2);
  want("one board opens on its first page, the other stays", p1->res_page == 1 && p2->res_page == 0, 1);
  want("1P's crown", p1->res_crown, 3);
  want("2P's", p2->res_crown, 0);
  want("1P's record alone is kept", s_saves == 1 && s_saved[0][0] == p1->sel_course && s_saved[0][1] == first && s_saved[0][2] == 3, 1);
  want("the words on them", result_message(p1) == 3 && result_message(p2) == 0, 1);

  printf("choosing\n");
  static OtpvSeat before;
  g.select_phase = 2;
  memcpy(&before, p1, sizeof before);
  p2->last_course = 0;
  new_course_cursor(&g, p2);
  want("2P's cursor", p2->diff_focus, 0);
  course_right(&g, p2);
  want("moves", p2->diff_focus, 3);
  want("with its course", p2->sel_course, course_index(&g.songs[0], 3));
  g.wheel.chosen_at = -1e6;  // long open
  select_confirm(&g, p2);
  want("is decided on", g.select_phase, 3);
  want("and remembered", p2->last_course, 3);
  g.select_phase = 2;
  open_options(&g, p2);
  for (p2->option_row = 0; p2->option_row < 5; ++p2->option_row) change_option_value(&g, p2, 1);
  want("2P's options", p2->auto_play && p2->opt_speed == HASTY.speed + 10 && p2->opt_display && !p2->opt_inverse && p2->opt_random, 1);
  const OtpvPlayOptions chosen = play_options(&g, p2);
  put_options(&g, p2, &chosen);
  want("their badge", option_badge_path(p2, 0) != NULL && !option_badge_path(p1, 0), 1);
  g.entry_auto_mode = 1;
  reset_options(&g, p2);
  g.entry_auto_mode = 0;
  want("leave 1P's seat alone", same(&before, p1, sizeof before, "the seat"), 1);
  memcpy(&before, p2, sizeof before);
  reset_options(&g, p1);
  course_left(&g, p1);
  want("and 1P's leave 2P's", same(&before, p2, sizeof before, "the seat"), 1);

  if (argc > 4) {
    printf("drawn\n");
    draw_apart(argv);
  }

  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
