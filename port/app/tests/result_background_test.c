// The result's backdrop is one picture, whoever cleared, whatever page each board shows and while they turn: beside the
// boards every pixel is the backdrop's alone, and nowhere does a column or a row cut it.
//   result_background_test <empty folder> <skin> <stage> <fonts> [pictures: keeps what it drew there]
// result_background_gxm_test has the same drawn by the console's renderer.
#include "play_test.h"

#define FRAME (1.0f / 60)
enum { WIDE = OTPV_SCREEN_W, HIGH = OTPV_SCREEN_H };
typedef float Picture[WIDE * HIGH][3];  // values of 0 to 255

static float value(float light) { return 255 * (light <= 0.0031308f ? light * 12.92f : 1.055f * powf(light, 1 / 2.4f) - 0.055f); }

#ifdef OTPV_ON_GXM
static void start_drawing(void) { gfx_vita_begin(); }
static const float* end_drawing(void) { gfx_vita_end(); return gxm_picture[0]; }
#else
extern void gfx_soft_clear(uint32_t color);
extern const uint32_t* gfx_soft_pixels(void);  // three floats a pixel
extern int gfx_soft_save_png(const char* path);
static void start_drawing(void) { gfx_soft_clear(OTPV_RGB(0, 0, 0)); }
static const float* end_drawing(void) { return (const float*)gfx_soft_pixels(); }
#endif

static float shown_clear(void) {
  float clear = 0;
  for (int b = 0; b < board_count(&g); ++b) clear = fmaxf(clear, result_clear(&g, &g.seats[b]));
  return clear;
}
static void picture(Picture out, int alone) {  // `alone`: the backdrop and nothing over it
  for (int i = 0; i < 2; ++i) {  // words come with the second frame they are asked for in
    start_drawing();
    skin_frame();
    text_frame();
    if (alone) draw_result_background(&g, shown_clear(), 1);
    else render_result(&g);
    const float* const light = end_drawing();
    for (int k = 0; i && k < WIDE * HIGH * 3; ++k) out[k / 3][k % 3] = value(light[k]);
  }
}
static int s_keeps;
static void keep(const char* name) {
#ifndef OTPV_ON_GXM
  if (!s_keeps) return;
  char path[700];
  snprintf(path, sizeof path, "%s/%s.png", s_dir, name);
  gfx_soft_save_png(path);
#else
  (void)name;
#endif
}

// ---------------------------------------------------------------- where nothing stands before the backdrop

static uint8_t s_free[WIDE * HIGH];
static void taken(float x0, float y0, float x1, float y1) {  // in design px
  for (int y = (int)floorf(DSY(y0)) - 1; y <= (int)ceilf(DSY(y1)); ++y)
    for (int x = (int)floorf(DSX(x0)) - 1; x <= (int)ceilf(DSX(x1)); ++x)
      if (x >= 0 && y >= 0 && x < WIDE && y < HIGH) s_free[y * WIDE + x] = 0;
}
static void find_free(void) {
  for (int i = 0; i < WIDE * HIGH; ++i) s_free[i] = i / WIDE >= 2 && i / WIDE < HIGH - 2;  // the layout's rows
  taken(60, 40, 1860, 126);  // the song's name
  taken(735, 996, 1225, 1062);  // the way out
  for (int b = 0; b < board_count(&g); ++b) {
    const OtpvSeat* const seat = &g.seats[board_seat(&g, b)];
    const float left = 1 - seat->res_page_t, off = left * left * left * 65, away = 65 - off;
    const float ox = b ? BOARD_APART : 0, turning = seat->res_page_t < 1;
    const float to_left = !turning ? 0 : fmaxf(off, away), to_right = to_left;
    // the board with its soul and its fire, which stands out over the top right corner, and the plate below it
    if (!seat->res_page || turning) {
      taken(36 + ox - to_left, 156, 996 + ox + to_right, 1032);
      if (seat->gauge >= 10000) taken(840 + ox - to_left, 100, 1000 + ox + to_right, 160);
      taken((b ? 1500 : 0) - to_left, 900, (b ? 1920 : 420) + to_right, 1068);
      taken((b ? 1420 : 0) - to_left, 560, (b ? 1920 : 420) + to_right, 1068);  // Don, wider than the board
    }
    if (seat->res_page || turning) taken(38 + ox - to_left, 200, 926 + ox + to_right, 980);
    taken((float)PAGER_X[b] - 192, (float)PAGER_Y[b] - 30, (float)PAGER_X[b] + 192, (float)PAGER_Y[b] + 34);
  }
}

// ---------------------------------------------------------------- cuts

static float apart(const Picture p, int a, int b) { return (fabsf(p[a][0] - p[b][0]) + fabsf(p[a][1] - p[b][1]) + fabsf(p[a][2] - p[b][2])) / 3; }
// How much column `x` is another one than that before it, over the rows of which all of what is looked at is free. -1: too few.
static float step(const Picture p, int x, int from, int to) {
  float sum = 0;
  int n = 0;
  for (int y = from; y < to; ++y) {
    int free = 1;
    for (int k = -8; k < 8 && free; ++k) free = x + k < 0 || x + k >= WIDE || s_free[y * WIDE + x + k];
    if (free) sum += apart(p, y * WIDE + x, y * WIDE + x - 1), ++n;
  }
  return n >= 4 ? sum / (float)n : -1;
}
// The same of row `y`, over the few columns at the screen's sides where the header has faded to nothing.
#define SIDE 10
static float step_down(const Picture p, int y) {
  float sum = 0;
  for (int x = 0; x < WIDE; ++x)
    if (x < SIDE || x >= WIDE - SIDE) sum += apart(p, y * WIDE + x, (y - 1) * WIDE + x);
  return sum / (2 * SIDE);
}
static int cut_at(const Picture p, int x) {
  const float at = step(p, x, 90, HIGH - 2);
  float beside = 0;
  for (int k = 2; k < 8; ++k) beside = fmaxf(beside, fmaxf(step(p, x - k, 90, HIGH - 2), step(p, x + k, 90, HIGH - 2)));
  if (at > 2 * beside + 2) printf("     column %d steps by %.1f, those beside it by %.1f\n", x, (double)at, (double)beside);
  return at > 2 * beside + 2;
}

// The screen's outermost columns, over the rows where nothing stands before Mt Fuji.
static int cut_at_side(const Picture p) {
  float at[2] = {0, 0};  // the last step, and the largest of those before it
  for (int k = 0; k < 6; ++k) {
    float sum = 0;
    int n = 0;
    for (int y = 200; y < HIGH - 2; ++y)
      if (s_free[y * WIDE + WIDE - 8]) sum += apart(p, y * WIDE + WIDE - 1 - k, y * WIDE + WIDE - 2 - k), ++n;
    if (n) at[k > 0] = fmaxf(at[k > 0], sum / (float)n);
  }
  if (at[0] > 2 * at[1] + 2) printf("     the last column steps by %.1f, those before it by %.1f\n", (double)at[0], (double)at[1]);
  return at[0] > 2 * at[1] + 2;
}

static int cut_below_header(const Picture p) {  // rows 84 to 88: where it ends, and where upstream's footers begin
  float at = 0, beside = 0;
  for (int y = 84; y < 90; ++y) at = fmaxf(at, step_down(p, y));
  for (int k = 0; k < 8; ++k) beside = fmaxf(beside, fmaxf(step_down(p, 83 - k), step_down(p, 90 + k)));
  if (at > 2 * beside + 3) printf("     a row under the header steps by %.1f, those beside it by %.1f\n", (double)at, (double)beside);
  return at > 2 * beside + 3;
}

static Picture s_now, s_alone;
static int s_shots;
static void look(const char* what, float most_off) {
  char name[128];
  picture(s_now, 0);
  keep(what);
  picture(s_alone, 1);
  find_free();
  int n = 0, others = 0, at = -1;
  float most = 0;
  for (int i = 0; i < WIDE * HIGH; ++i)
    if (s_free[i]) {
      const float d = apart(s_now, i, i) + (fabsf(s_now[i][0] - s_alone[i][0]) + fabsf(s_now[i][1] - s_alone[i][1]) + fabsf(s_now[i][2] - s_alone[i][2])) / 3;
      ++n;
      if (d > most_off && !others++) at = i;
      most = fmaxf(most, d);
    }
  if (others) printf("     of %d free pixels %d are others, by up to %.1f, first at %d, %d\n", n, others, (double)most, at % WIDE, at / WIDE);
  snprintf(name, sizeof name, "%s: the backdrop's own", what);
  want(name, n > 20000 ? others : -1, 0);
  // Where its pictures meet or end: the halves, Mt Fuji's sides.
  snprintf(name, sizeof name, "%s: no column cuts it", what);
  want(name, cut_at(s_now, WIDE / 2) + cut_at(s_now, 291) + cut_at(s_now, 292) + cut_at_side(s_now), 0);
  snprintf(name, sizeof name, "%s: no row does", what);
  want(name, cut_below_header(s_now), 0);
  memset(s_free, 1, sizeof s_free);
  snprintf(name, sizeof name, "%s: nor behind the boards", what);
  want(name, cut_at(s_alone, WIDE / 2) + cut_at(s_alone, 291) + cut_at(s_alone, 292) + cut_at_side(s_alone), 0);
  ++s_shots;
}

// ---------------------------------------------------------------- the plays

static void hand_play(void* of, OtpvGame* game, OtpvSeat* seat) { (void)of; (void)game; (void)seat; }
static SecondSeat s_other = {.name = "Hand", .side = -1, .own_side = -1, .back = OTPV_SCREEN_SELECT, .play = hand_play, .both = 1};

static void run(double ms) { while (g.res_ms < ms) game_update(&g, FRAME, 0, 0, 0); }
static void turned(int frames) { for (int i = 0; i < frames; ++i) game_update(&g, FRAME, 0, 0, 0); }
static void open_result(int boards, const double gauges[2]) {
  open_chart("", "1111,", 1);
  play_with(&g, NULL);
  if (boards == 2) {
    s_other.course = p1->sel_course;
    play_with(&g, &s_other);
    begin();
  }
  g.cover = 0;
  for (int b = 0; b < boards; ++b) {
    OtpvSeat* const seat = &g.seats[b];
    seat->auto_used = 0;
    seat->gauge = gauges[b];
    seat->good = 639 - 40 * b;
    seat->ok = 23;
    seat->bad = gauges[b] < 10000;
    seat->score = gauges[b] < 6000 ? 312340 : 992750 - 1000 * b;
    seat->max_combo = 300;
    seat->hit_offset_count = 0;
    for (int k = 0; k < 60; ++k) seat->hit_offsets[seat->hit_offset_count++] = (float)(k * 7 % 41 - 20);
  }
  g.settings.fps_counter = 0;
  finish_song(&g);
  g.cover = 0;
  preload_scene(&g);
}

static void one(int boards, const char* title, double left, double right) {
  char name[64];
  open_result(boards, (const double[2]){left, right});
  want("its boards", board_count(&g), boards);
  // Under a cover that is half gone, layer by layer: Mt Fuji and the clouds let some of the sky through (upstream's too).
  run(RESULT_FADE_DELAY_MS + RESULT_FADE_MS / 2);
  snprintf(name, sizeof name, "%s-opening", title);
  look(name, 30);
  run(RESULT_FADE_END_MS + 60);
  snprintf(name, sizeof name, "%s-opened", title);
  look(name, 0.6f);
  // The sky clears while the reveal goes on, for each board when its own gauge is through.
  double cleared = -1;
  for (int i = 0; i < 60 * 12 && cleared < 0; ++i) {
    game_update(&g, FRAME, 0, 0, 0);
    if (shown_clear() > 0.3f) cleared = g.res_ms;
  }
  want("it clears if one did", cleared >= 0, left >= 8000 || right >= 8000);
  if (cleared >= 0) {
    snprintf(name, sizeof name, "%s-clearing", title);
    look(name, 0.6f);
    static const int SQUASHED[] = {22, 45, 60};  // Mt Fuji at its flattest, tallest and flat again
    for (int i = 0; i < 3; ++i) {
      run(cleared + SQUASHED[i] / 0.06);
      snprintf(name, sizeof name, "%s-fuji%d", title, SQUASHED[i]);
      look(name, 0.6f);
    }
  }
  run(9000);
  snprintf(name, sizeof name, "%s-scores", title);
  look(name, 0.6f);
  for (int which = 1; which < (boards == 2 ? 4 : 2); ++which) {  // the left board's page, the right one's, both
    static const char* const PAGES[] = {"left", "right", "both"};
    for (int back = 0; back < 2; ++back) {
      for (int b = 0; b < boards; ++b)
        if (which >> b & 1) result_page(&g, &g.seats[b], !back, back ? -1 : 1);
      for (int f = 1; f <= 9; f += 2) {
        turned(f == 1 ? 1 : 2);
        snprintf(name, sizeof name, "%s-%s-%s%d", title, PAGES[which - 1], back ? "back" : "turning", f);
        look(name, 0.6f);
      }
      turned(20);
      snprintf(name, sizeof name, "%s-%s-%s", title, PAGES[which - 1], back ? "returned" : "details");
      look(name, 0.6f);
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  char path[600];
  s_dir = argv[1];
  s_keeps = argc > 5;
  skin_set_root(argv[2]);
  stage_set_root(argv[3]);
#ifdef OTPV_ON_GXM
  gfx_vita_init();
#else
  static const char* const FONTS[3] = {"ui", "title", "zh"};
  static const int FACES[3] = {GFX_FONT_UI, GFX_FONT_TITLE, GFX_FONT_ZH};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s.ttf", argv[4], FONTS[i]);
    gfx_font_load(FACES[i], path);
  }
#endif
  snprintf(path, sizeof path, "%s/faces.bin", argv[4]);
  ui_font_load_table(path);
  pictures_at_once();

  one(1, "one-clear", 9000, 0);
  one(1, "one-failed", 5000, 0);
  one(2, "two-clear", 9000, 9000);
  one(2, "two-full", 10000, 10000);
  one(2, "two-left-clear", 9000, 5000);
  one(2, "two-right-clear", 2000, 9000);
  one(2, "two-failed", 5000, 2000);
  s_other.own_below = 1;
  one(2, "two-below", 9000, 5000);
  printf("%d pictures\n", s_shots);
  play_with(&g, NULL);
  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
