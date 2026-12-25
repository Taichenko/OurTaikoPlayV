// 段位道場 from its select to its result, by buttons alone (DanSelectFlowTests, DanPlayFlowTests,
// DanResultFlowTests upstream). Writes a small library with a course into <folder>; with the skin, fonts and
// stage folders of a build after it, it also draws what it passes there: in OTPV_LANG, "en" or "ja" (main_host).
//
//   dan_play_test <folder> [<skin> <fonts> <stage>]
#include <sys/stat.h>

#include "../src/game.c"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);

static OtpvGame g;
static OtpvSeat* const p1 = &g.seats[0];
static const char* s_dir;
static int s_draws, s_failures, s_saves, s_sounds[OTPV_ACT_SFX_DAN_POPUP + 1];
static int s_saved[8][4];  // score, crown, 良, 可

static int act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int score, int crown, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)r;
  if (a <= OTPV_ACT_SFX_DAN_POPUP) ++s_sounds[a];
  if (a == OTPV_ACT_SAVE_SCORE && s_saves < 8) {
    const int kept[4] = {score, crown, g.saved_counts[0], g.saved_counts[1]};
    memcpy(s_saved[s_saves++], kept, sizeof kept);
  }
  return 0;
}
#define CHECK(c) do { if (!(c)) { ++s_failures; printf("line %d: %s\n", __LINE__, #c); } } while (0)
#define WANT(got, want) do { const double a_ = (got), b_ = (want); \
    if (fabs(a_ - b_) > 1e-6) { ++s_failures; printf("line %d: %s is %g, not %g\n", __LINE__, #got, a_, b_); } } while (0)

static void shot(const char* name) {
  char path[600];
  if (!s_draws) return;
  snprintf(path, sizeof path, "%s/%s.png", s_dir, name);
  game_prepare(&g);
  for (int i = 0; i < 2; ++i) {
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    text_frame();
    game_render(&g);
  }
  gfx_soft_save_png(path);
}
static void frame(uint32_t pressed) { game_update(&g, 1.f / 60, 0, 0, pressed); }
static void run(int ms) {
  for (int i = 0; i * 1000 < ms * 60; ++i) frame(0);
}
static int until_screen(OtpvScreen screen) {
  for (int i = 0; i < 3600 && (g.screen != screen || g.cover); ++i) frame(0);
  return g.screen == screen;
}

static void put(const char* name, const char* text) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s", s_dir, name);
  FILE* f = fopen(path, "wb");
  if (!f) return;
  fputs(text, f);
  fclose(f);
}
// `measures` of eight notes a second and a drumroll at the end.
static void put_song(const char* name, const char* title, int measures, const char* genre) {
  static char text[8192];
  int n = snprintf(text, sizeof text, "TITLE:%s\nSUBTITLE:--Tests\nBPM:120\nOFFSET:0\nGENRE:%s\nCOURSE:Oni\nLEVEL:9\nBALLOON:5\n#START\n", title, genre);
  for (int i = 0; i < measures; ++i) n += snprintf(text + n, sizeof text - (size_t)n, i % 3 == 2 ? "1112112212131124,\n" : "10201120,\n");
  snprintf(text + n, sizeof text - (size_t)n, "50000008,\n#END\n");
  put(name, text);
}

// A player: 良 on every note but each `ok_every`th, which is hit late; lets all of the song `miss` go by.
static int s_ok_every, s_miss = -1, s_hits, s_dons;
static void play_frame(void) {
  uint32_t press = 0;
  if (g.screen == OTPV_SCREEN_PLAY && g.song_running && !g.paused && g.dan->song != s_miss) {
    for (int i = 0; i < p1->chart.note_count && !press; ++i) {
      const OtpvNote* n = &p1->chart.notes[i];
      if (n->state) continue;
      const int late = s_ok_every && (i + 1) % s_ok_every == 0 ? 50 : 0;
      if (n->kind <= OTPV_NOTE_BIG_KA) {
        if (g.song_ms + 17 < n->time_ms + late) break;
        press = note_is_ka(n) ? OTPV_BTN_L : ++s_dons % 2 ? OTPV_BTN_CROSS : OTPV_BTN_LS_DOWN;  // a stick is a don in type G
        ++s_hits;
      } else if (g.song_ms > n->time_ms && g.song_ms < n->end_ms && ++s_hits % 4 == 0) {
        press = OTPV_BTN_CROSS;
      }
    }
  }
  frame(press);
}

static void open_select(int from_entry) {
  g.cover = 0;
  g.screen = from_entry ? OTPV_SCREEN_ENTRY : OTPV_SCREEN_RESULT;
  switch_scene(&g, OTPV_SCREEN_DAN_SELECT);
  CHECK(until_screen(OTPV_SCREEN_DAN_SELECT));
}
static void point_at(DanChoice choice) {
  for (int i = 0; i < 8 && g.dan->flow.cursor != choice; ++i) frame(g.dan->flow.cursor > choice ? OTPV_BTN_L : OTPV_BTN_R);
  CHECK(g.dan->flow.cursor == choice);
}
static void choose(void) {
  for (int i = 0; i < 600 && !g.dan->intro_over; ++i) frame(0);
  CHECK(g.dan->intro_over);
  frame(OTPV_BTN_CIRCLE);
  CHECK(g.dan->flow.phase == DAN_CONFIRM);
  run(1200);
  point_at(DAN_CHOICE_YES);
}

static void choose_dan(void) {
  open_select(1);
  WANT(g.dan->pages.pages[DAN_PAGE_LOCAL].count, 2);
  CHECK(!g.dan->music);
  run(1500);
  shot("dan_doors");
  run(1100);
  shot("dan_doors_open");
  for (int i = 0; i < 600 && !g.dan->intro_over; ++i) frame(0);
  run(600);
  shot("dan_select");
  CHECK(g.music == OTPV_MUSIC_DAN_SELECT);
  WANT(g.dan->flow.selected, 0);
  frame(OTPV_BTN_RS_RIGHT);
  WANT(g.dan->flow.selected, 1);
  run(500);
  frame(OTPV_BTN_LS_LEFT);
  WANT(g.dan->flow.selected, 0);
  run(500);
  frame(OTPV_BTN_R);
  WANT(g.dan->flow.selected, 1);
  shot("dan_select_slide");
  run(500);
  shot("dan_select_error");
  frame(OTPV_BTN_CIRCLE);
  CHECK(g.dan->flow.phase == DAN_BROWSING);  // it cannot be played
  frame(OTPV_BTN_L);
  run(500);
  choose();
  shot("dan_confirm");
  point_at(DAN_CHOICE_OPTION);
  frame(OTPV_BTN_CIRCLE);
  CHECK(p1->option_open);
  run(600);
  shot("dan_options");
  frame(OTPV_BTN_CROSS);
  run(600);
  CHECK(!p1->option_open && g.dan->flow.phase == DAN_CONFIRM);
  point_at(DAN_CHOICE_NO);
  frame(OTPV_BTN_CIRCLE);
  CHECK(g.dan->flow.phase == DAN_BROWSING);
  // the other pages have only the entry for a code
  frame(OTPV_BTN_DOWN);
  run(500);
  shot("dan_page");
  frame(OTPV_BTN_UP);
  CHECK(g.dan->page == DAN_PAGE_LOCAL);
}

static void start(void) {
  choose();
  frame(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 600 && g.screen == OTPV_SCREEN_DAN_SELECT; ++i) frame(0);
  CHECK(g.screen == OTPV_SCREEN_DAN_LOADING);
  run(150);
  shot("dan_closing");
  run(1500);
  shot("dan_loading");
  for (int i = 0; i < 1200 && g.screen != OTPV_SCREEN_PLAY; ++i) frame(0);
  CHECK(g.screen == OTPV_SCREEN_PLAY && dan_covered(&g) && !g.song_running);
  run(200);
  shot("dan_opening");
  for (int i = 0; i < 60 && dan_covered(&g); ++i) frame(0);
}

// Plays on until `song` begins or, with -1, the ending does.
static void play_to(int song) {
  for (int i = 0; i < 60 * 240 && g.screen == OTPV_SCREEN_PLAY && !g.ending_active && g.dan->song != song; ++i) play_frame();
}

static void pass(void) {
  const DanScenes* d = g.dan;
  s_saves = 0;
  start();
  run(700);
  shot("dan_title");
  CHECK(d->doors_ms > 0 && !d->doors_opened);
  CHECK(g.song_ms < p1->chart.notes[0].time_ms - 3000);
  // the pause stops the doors with everything else
  frame(OTPV_BTN_START);
  const double doors = d->doors_ms;
  run(500);
  shot("dan_pause");
  WANT(d->doors_ms, doors);
  frame(OTPV_BTN_START);
  run(700);
  CHECK(!g.paused);
  run(1500);
  shot("dan_doors_parting");
  s_ok_every = 0;
  for (int i = 0; i < 60 * 14; ++i) play_frame();
  shot("dan_play");
  const int notes = p1->chart.total_hittable;
  play_to(1);
  WANT(d->song, 1);
  WANT(p1->good, notes);
  WANT(p1->combo, notes);  // it goes on
  WANT(own_combo(p1), 0);
  WANT(d->carry.good, notes);
  WANT(d->results[0].counts[0], notes);
  WANT(d->results[0].crown, 3);
  CHECK(p1->gauge > 0 && p1->gauge < 10000);
  const double gauge = p1->gauge;
  play_frame();
  run(1000);
  WANT(p1->gauge, gauge);
  shot("dan_second");
  s_ok_every = 5;
  play_to(2);
  WANT(d->song, 2);
  CHECK(p1->ok > 0 && p1->bad == 0);
  WANT(d->results[1].crown, 2);
  WANT(d->results[1].counts[1], p1->ok);
  WANT(d->results[0].score + d->results[1].score, p1->score);
  run(500);
  shot("dan_third");
  s_ok_every = 0;
  for (int i = 0; i < 60 * 16; ++i) play_frame();
  shot("dan_third_play");
  play_to(-1);
  CHECK(g.ending_active);
  WANT(d->result_count, 3);
  WANT(p1->gauge, 10000);
  WANT(p1->good + p1->ok, d->progress.total_notes);
  CHECK(!d->failed_out);
  WANT(d->verdict, dan_verdict(&d->progress));
  CHECK(d->verdict > 0);
  run(700);
  shot("dan_ending_a");
  run(500);
  shot("dan_ending_b");
  run(900);
  shot("dan_ending");
}

static void passed_result(void) {
  DanScenes* d = g.dan;
  d->course->rank = 11;  // as 初段 of a server
  d->rank_max = 11;
  CHECK(until_screen(OTPV_SCREEN_DAN_RESULT));
  WANT(s_saves, 3);
  WANT(s_saved[0][1], 3);
  WANT(s_saved[1][1], 2);
  WANT(s_saved[0][0] + s_saved[1][0] + s_saved[2][0], d->total.score);
  WANT(s_saved[1][3], d->total.ok);
  CHECK(d->recorded && d->result.celebrates && d->result.congratulates);
  run(400);
  shot("dan_result_landing");
  run(2600);
  shot("dan_result_songs");
  CHECK(g.music == OTPV_MUSIC_DAN_RESULT);
  WANT(s_sounds[OTPV_ACT_SFX_DAN_PARTIAL_PLATE], 3);
  frame(OTPV_BTN_CIRCLE);
  CHECK(d->result.phase == DAN_RESULT_TOTALS);
  run(1500);
  shot("dan_result_rolling");
  for (int i = 0; i < 60 * 30 && d->result_ms - d->result.totals_at < d->result.stamp_at + 1500; ++i) frame(0);
  shot("dan_result_totals");
  WANT(s_sounds[OTPV_ACT_SFX_DAN_COUNT_UP], 1);
  WANT(s_sounds[OTPV_ACT_SFX_DAN_ACHIEVE_SOUL], 1);
  frame(OTPV_BTN_CIRCLE);
  if (d->result.phase == DAN_RESULT_TOTALS) run(600), frame(OTPV_BTN_CIRCLE);
  CHECK(d->result.phase == DAN_RESULT_CELEBRATING);
  WANT(g.don_scene, OTPV_DON_DAN_PASSED);
  run(800);
  shot("dan_celebration_a");
  run(3000);
  shot("dan_celebration");
  WANT(s_sounds[OTPV_ACT_SFX_DAN_ADVANCE_SHOGO], 1);
  frame(OTPV_BTN_CIRCLE);
  CHECK(d->result.phase == DAN_RESULT_CONGRATS);
  run(1000);
  shot("dan_congrats");
  frame(OTPV_BTN_CIRCLE);
  CHECK(until_screen(OTPV_SCREEN_DAN_SELECT));
  WANT(d->flow.selected, 0);
  CHECK(!d->intro_full);
}

static void failed(void) {
  const DanScenes* d = g.dan;
  memset(s_sounds, 0, sizeof s_sounds);
  s_saves = 0;
  start();
  s_miss = 1;
  play_to(1);
  play_to(2);
  WANT(d->song, 1);
  CHECK(d->progress.ended && d->failed_out);
  CHECK(s_sounds[OTPV_ACT_SFX_DAN_FAILED] > 0);
  shot("dan_failed");
  WANT(d->verdict, 0);
  run(1500);
  shot("dan_ending_failed");
  s_miss = -1;
  CHECK(until_screen(OTPV_SCREEN_DAN_RESULT));
  WANT(d->result_count, 2);
  WANT(s_saves, 2);
  CHECK(d->best.attempts == 1 && !d->result.celebrates);
  run(3500);
  shot("dan_result_unreached");
  for (int i = 0; i < 4 && d->result.phase == DAN_RESULT_SONGS; ++i) frame(OTPV_BTN_CIRCLE), run(600);
  for (int i = 0; i < 60 * 30 && d->result_ms - d->result.totals_at < d->result.stamp_at + 1500; ++i) frame(0);
  shot("dan_result_failed");
  frame(OTPV_BTN_CROSS);
  CHECK(until_screen(OTPV_SCREEN_DAN_SELECT));
}

// Whether the touch drum is in the picture: it changes when the setting does.
static int draws_drum(void) {
  static uint32_t with[OTPV_SCREEN_W * OTPV_SCREEN_H * 3];  // as gfx_soft.c has it: a float a colour
  extern const uint32_t* gfx_soft_pixels(void);
  const int on = g.settings.drum_pad;
  g.settings.drum_pad = 1;
  shot("dan_drum");
  memcpy(with, gfx_soft_pixels(), sizeof with);
  g.settings.drum_pad = 0;
  shot("dan_no_drum");
  g.settings.drum_pad = on;
  return memcmp(with, gfx_soft_pixels(), sizeof with) != 0;
}

// Again from the pause, and an attempt with AUTO that is not kept.
static void again(void) {
  const DanScenes* d = g.dan;
  start();
  play_to(1);
  run(9000);
  frame(OTPV_BTN_START);
  run(400);
  frame(OTPV_BTN_DOWN);
  CHECK(g.pause.focus == PAUSE_RESTART);
  frame(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 120 && g.screen == OTPV_SCREEN_PLAY; ++i) frame(0);
  CHECK(g.screen == OTPV_SCREEN_DAN_LOADING && d->load_over_play);
  p1->auto_play = 1;
  WANT(d->song, 1);  // still shown while the cover closes
  run(150);
  shot("dan_restart");
  for (int i = 0; i < 1200 && g.screen != OTPV_SCREEN_PLAY; ++i) frame(0);
  WANT(d->song, 0);
  WANT(p1->score, 0);
  WANT(p1->gauge, 0);
  WANT(p1->combo, 0);
  for (int i = 0; i < 60 && dan_covered(&g); ++i) frame(0);
  frame(0);
  s_saves = 0;
  CHECK(p1->auto_play && p1->auto_used && !game_touch_drum(&g, 860, 980));
  if (s_draws) {
    CHECK(!draws_drum());
    p1->auto_play = 0;
    CHECK(draws_drum());
    p1->auto_play = 1;
  }
  play_to(-1);
  WANT(d->verdict, 6);
  CHECK(until_screen(OTPV_SCREEN_DAN_RESULT));
  CHECK(!d->recorded && !d->result.celebrates);
  WANT(s_saves, 0);
  run(3500);
  shot("dan_result_auto");
  frame(OTPV_BTN_CROSS);
  CHECK(until_screen(OTPV_SCREEN_DAN_SELECT));
  // back out, and into the normal select: nothing of it is left
  for (int i = 0; i < 600 && !g.dan->intro_over; ++i) frame(0);
  frame(OTPV_BTN_CROSS);
  CHECK(until_screen(OTPV_SCREEN_ENTRY));
  WANT(g.dan_mode, 0);
}

// Whether `line` is one of the file's.
static int listed(const char* path, const char* line) {
  char at[300];
  int found = 0;
  FILE* f = fopen(path, "rb");
  while (f && !found && fgets(at, sizeof at, f)) found = !strcmp(at, line);
  if (f) fclose(f);
  return found;
}
// What 段位道場's screens began with here is what the console is told to read ahead of them.
static void check_lists(const char* begun) {
  char list[600], line[300];
  int seen = 0;
  const char* name = strrchr(__FILE__, '/');
  snprintf(list, sizeof list, "%.*s/../assets/screens.txt", name ? (int)(name - __FILE__) : 1, name ? __FILE__ : ".");
  fflush(NULL);
  FILE* f = fopen(begun, "rb");
  while (f && fgets(line, sizeof line, f)) {
    if (strncmp(line, "dan_", 4)) continue;
    ++seen;
    if (!listed(list, line)) ++s_failures, printf("not in screens.txt: %s", line);
  }
  if (f) fclose(f);
  CHECK(seen > 100);
  CHECK(listed(list, "dan_play global/overlay/touch_drum.png\n"));
  CHECK(listed(list, "dan_select hints/buttons.png\n"));  // the entry for a code, where there are no courses
}

int main(int argc, char** argv) {
  char path[600];
  if (argc < 2) return 2;
  setvbuf(stdout, NULL, _IOLBF, 0);
  const char* lang = getenv("OTPV_LANG");
  if (lang) lang_set_system(!strcmp(lang, "en") ? LANG_EN : !strcmp(lang, "ja") ? LANG_JA : LANG_ZH);
  s_dir = argv[1];
  s_draws = argc > 4;
  char begun[600];
  snprintf(begun, sizeof begun, "%s/begun.txt", s_dir);
  if (s_draws) {
    setenv("OTPV_SCREEN_LISTS", begun, 1);
    static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
    skin_set_root(argv[2]);
    don3d_set_root(argv[2]);
    stage_set_root(argv[4]);
    for (int i = 0; i < 3; ++i) {
      snprintf(path, sizeof path, "%s/%s", argv[3], FACES[i]);
      gfx_font_load(i, path);
    }
    snprintf(path, sizeof path, "%s/faces.bin", argv[3]);
    ui_font_load_table(path);
  }
  snprintf(path, sizeof path, "%s/songs", s_dir);
  mkdir(path, 0755);
  snprintf(path, sizeof path, "%s/songs/Dan", s_dir);
  mkdir(path, 0755);
  snprintf(path, sizeof path, "%s/dan_attempts.txt", s_dir);
  remove(path);
  put_song("songs/a.tja", "第一曲", 18, "J-POP");
  put_song("songs/b.tja", "Second Song", 22, "アニメ");
  put_song("songs/c.tja", "三番目の曲", 26, "ナムコオリジナル");
  put("songs/Dan/a.otdan.json",
      "{\"format\":1,\"id\":\"one\",\"title\":{\"ja\":\"初段\"},\"color\":2,\"songs\":[{\"title\":\"第一曲\",\"chart\":{\"course\":\"Oni\"}},"
      "{\"title\":\"Second Song\",\"chart\":{\"course\":\"Oni\"}},{\"title\":\"三番目の曲\",\"hidden\":true,\"chart\":{\"course\":\"Oni\"}}],"
      "\"exams\":[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[90,100]},{\"type\":\"ok\",\"range\":\"less\",\"value\":[[60,20],[80,20],[90,20]]},"
      "{\"type\":\"bad\",\"range\":\"less\",\"value\":[40,5]},{\"type\":\"hits\",\"range\":\"more\",\"value\":[300,400]}]}");
  put("songs/Dan/b.otdan.json",
      "{\"format\":1,\"id\":\"two\",\"title\":{\"ja\":\"達人\"},\"color\":5,\"songs\":[{\"title\":\"Nowhere\",\"chart\":{\"course\":\"Oni\"}}],"
      "\"exams\":[{\"type\":\"combo\",\"range\":\"more\",\"value\":[100]}]}");
  char songs[600], scores[600];
  snprintf(songs, sizeof songs, "%s/songs", s_dir);
  snprintf(scores, sizeof scores, "%s/scores.txt", s_dir);
  OtpvCallbacks cb = {act, NULL};
  pictures_at_once();
  game_init(&g, songs, scores, NULL, cb);
  g.music_over = 1;
  choose_dan();
  pass();
  passed_result();
  failed();
  again();
  if (s_draws) check_lists(begun);
  game_fini(&g);
  printf("%d failed\n", s_failures);
  return s_failures != 0;
}
