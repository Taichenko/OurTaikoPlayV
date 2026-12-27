// What the threads bring in: a scene that stays covered until it is whole, pictures that are asked for and not waited
// for, a song's own files, and the account of what the game's thread did itself.
//   loads_test <out dir> [stage dir]
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include "play_test.h"
#include "work.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);

static void write_file(const char* name, const char* text) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s", s_dir, name);
  FILE* f = fopen(path, "wb");
  fputs(text, f);
  fclose(f);
}

static void write_picture(const char* name) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s", s_dir, name);
  gfx_soft_clear(0xFF336699u);
  gfx_soft_save_png(path);
}

static void* elsewhere(void* arg) {
  (void)arg;
  const int was = work_on(WORK_FILES);
  work_did(WORK_FILES, 5000);
  work_on(was);
  return NULL;
}

static void work(void) {
  work_did(WORK_FILES, 1);
  want("nothing is counted before a frame", work_count(WORK_FILES), 0);
  work_frame();
  const int was = work_on(WORK_DECODE);
  want("nothing before it", was, WORK_ELSE);
  want("within it, another", work_on(WORK_FILES), WORK_DECODE);
  work_did(WORK_FILES, 3000);
  usleep(3000);
  work_on(WORK_DECODE);
  work_on(was);
  pthread_t other;
  pthread_create(&other, NULL, elsewhere, NULL);
  pthread_join(other, NULL);
  want("this thread's alone", work_count(WORK_FILES) == 1 && work_bytes(WORK_FILES) == 3000, 1);
  want("only what took a while is told", strstr(work_told(), "files") == work_told() && !strstr(work_told(), "decoding"), 1);
  work_frame();
  want("the next frame is another", work_count(WORK_FILES) || *work_told(), 0);
}

static void pictures(void) {
  write_picture("a.png");
  write_picture("game_b.png");
  skin_set_root(s_dir);
  skin_expect("nothing has a list");
  skin_expect_too("a.png");
  for (int i = 0; i < 4000 && skin_settle(); ++i) usleep(1000);
  want("what was expected is there", skin_ready("a.png") && gfx_texture_width(skin_get("a.png")) == 960, 1);
  const int was = skin_patient(1);
  skin_missing();
  want("nothing waits for a picture", skin_get("game_b.png") == NULL && skin_missing() == 1 && skin_missing() == 0, 1);
  GfxTexture* t = NULL;
  for (int i = 0; i < 4000 && !(t = skin_get("game_b.png")); ++i) usleep(1000);
  want("and it comes", gfx_texture_height(t), 544);
  skin_missing();
  want("one that there is not is not missed for ever", skin_get("none.png") == NULL, 1);
  for (int i = 0; i < 4000 && skin_settle(); ++i) usleep(1000);
  skin_missing();
  want("it has been looked for", skin_get("none.png") == NULL && skin_missing() == 0, 1);
  skin_evict("game_");
  write_picture("b.png");
  skin_expect_too("b.png");
  for (int i = 0; i < 4000 && skin_settle(); ++i) usleep(1000);
  skin_evict("b");
  want("not what the next one begins with", skin_get("b.png") != NULL, 1);
  skin_expect(NULL);
  skin_evict("b");
  want("until it has begun", skin_get("b.png") == NULL, 1);
  want("a scene's go with it", skin_get("game_b.png") == NULL, 1);
  skin_patient(was);
}

// 2 MB each, of which 32 are the 64 MB the cache keeps to and 38 the 76 it may take.
static void expect_many(char kind, int from, int to) {
  char name[32];
  for (int i = from; i < to; ++i) {
    snprintf(name, sizeof name, "%c%d.png", kind, i);
    write_picture(name);
    skin_expect_too(name);
    for (int k = 0; k < 4000 && skin_settle(); ++k) usleep(1000);
  }
}

static void room(void) {
  skin_evict("a");
  skin_expect("a play");
  expect_many('r', 0, 30);
  char name[32];
  for (int frame = 0; frame < 3; ++frame) {
    skin_frame();
    for (int i = 1; i < 30; ++i) snprintf(name, sizeof name, "r%d.png", i), skin_get(name);
  }
  skin_expect(NULL);
  expect_many('t', 0, 6);
  want("one that a play has still to show stays when it has begun", skin_cached("r0.png"), 1);
  want("with all the others", skin_cached("r") + skin_cached("t"), 36);
  skin_expect("the next");
  skin_expect_too("r0.png");
  for (int frame = 0; frame < 3; ++frame) skin_frame();
  expect_many('u', 0, 6);
  want("the next screen's stay, though older than what goes", skin_cached("r0.png") && skin_cached("u") == 6, 1);
  want("the last one's make room", skin_cached("r") + skin_cached("t") + skin_cached("u") <= 32, 1);
  expect_many('v', 0, 36);
  want("there is an end to it", skin_cached("r") + skin_cached("t") + skin_cached("u") + skin_cached("v"), 38);
  skin_expect(NULL);
  skin_expect("another");
  skin_evict("r"), skin_evict("t"), skin_evict("u"), skin_evict("v");
  skin_expect(NULL);
}

static void cover(void) {
  open_chart("", "1111,\n1111,", 1);
  g.screen = OTPV_SCREEN_RESULT;
  const int was = skin_patient(1);
  g.cover = 2;
  g.cover_t = -COVER_WAIT_SEC;
  hide_scene(&g);
  write_picture("late.png");
  int frames = 0;
  for (; g.hidden_sec >= 0 && frames < 4000; ++frames) {
    skin_get("late.png");
    game_update(&g, 1e-5f, 0, 0, 0);
    usleep(500);
  }
  want("it opens with all there is", frames > 1 && skin_ready("late.png"), 1);
  want("not a moment earlier", g.cover_t < -COVER_WAIT_SEC + 1e-4, 1);
  hide_scene(&g);
  g.cover_t = -COVER_WAIT_SEC;
  char other[32];
  for (frames = 0; g.hidden_sec >= 0 && frames < 4000; ++frames) {
    snprintf(other, sizeof other, "never%d.png", frames);
    skin_get(other);
    game_update(&g, 1.f / 60, 0, 0, 0);
  }
  want("or after a while without", fabs(frames / 60.0 - WHOLE_WAIT_SEC) < 0.05, 1);
  skin_patient(was);
}

// The question about an online chart comes up at the press of a button: what it is drawn with is there by then.
static void question(int server) {
  static const char* const NAMES[] = {"rating/good.png", "rating/skip.png", "rating/bad.png", "multi/panel.png", "multi/plate.png", "multi/focus.png"};
  char path[600];
  snprintf(path, sizeof path, "%s/rating", s_dir), mkdir(path, 0777);
  snprintf(path, sizeof path, "%s/multi", s_dir), mkdir(path, 0777);
  for (int i = 0; i < 6; ++i) write_picture(NAMES[i]);
  open_chart("", "1111,\n1111,", 0);
  g.songs[0].server = server;
  const int was = skin_patient(1);
  switch_scene(&g, OTPV_SCREEN_RESULT);
  for (int i = 0; i < 4000 && (g.screen != OTPV_SCREEN_RESULT || g.cover); ++i) {
    game_update(&g, 1.f / 60, 0, 0, 0);
    game_render(&g);
    usleep(500);
  }
  int there = 0;
  for (int i = 0; i < 6; ++i) there += skin_get(NAMES[i]) != NULL;
  want(server ? "the question's pictures are there when Result opens" : "not where nothing will be asked", there, server ? 6 : 0);
  skin_patient(was);
  skin_evict("rating/");
  skin_evict("multi/");
}

static void song(void) {
  write_picture("back.png");
  write_file("words.lrc", "[00:01.00]one\n[00:02.00]two\n");
  open_chart("LYRICS:words.lrc\nBGIMAGE:back.png\n", "1212,\n1111,", 1);
  const OtpvSongEntry s = g.songs[0];
  const ChartAsk alone[2] = {{0, -1}, {-1, -1}}, both[2] = {{0, -1}, {0, 0}};
  SongAhead a, b;
  song_ahead_begin(&s, alone, 1, NULL, NULL);
  for (int i = 0; i < 4000 && !song_ahead_ready(); ++i) usleep(1000);
  want("the chart is there", song_ahead_chart(0) != NULL, 1);
  song_ahead_take(&s, alone, 1, NULL, NULL, &a);
  want("and handed over once", song_ahead_chart(0) == NULL, 1);
  want("with the rest", a.has_chart && a.lyrics && (a.picture.tex || a.picture.px), 1);
  song_ahead_begin(&s, alone, 0, NULL, NULL);
  song_ahead_take(&s, alone, 1, NULL, NULL, &b);  // the lyrics were off when it was begun
  want("another is not taken for it", b.has_chart && b.lyrics && (b.picture.tex || b.picture.px), 1);
  want("the same chart", a.charts[0].note_count == b.charts[0].note_count && a.charts[0].note_count == 8, 1);
  int same = 1;
  for (int i = 0; i < a.charts[0].note_count; ++i) same &= a.charts[0].notes[i].time_ms == b.charts[0].notes[i].time_ms && a.charts[0].notes[i].kind == b.charts[0].notes[i].kind;
  want("note by note", same, 1);
  songlib_free_chart(&a.charts[0]);
  songlib_free_chart(&b.charts[0]);
  lyrics_free(a.lyrics);
  lyrics_free(b.lyrics);
  stage_picture_free(&a.picture);
  stage_picture_free(&b.picture);
  song_ahead_begin(&s, both, 0, NULL, NULL);
  song_ahead_take(&s, both, 0, NULL, NULL, &a);
  want("two seats have a chart each", a.has_chart && a.charts[1].note_count == 8 && a.charts[1].notes != a.charts[0].notes, 1);
  for (int i = 0; i < 2; ++i) songlib_free_chart(&a.charts[i]);
  stage_picture_free(&a.picture);
  song_ahead_begin(&s, both, 1, NULL, NULL);
  song_ahead_drop();
  want("nothing is left", song_ahead_ready() && !song_ahead_chart(0), 1);
}

static void stage(const char* root) {
  stage_shutdown();
  stage_set_root(root);
  StagePlan plan;
  stage_choose_here(NULL, 0, STAGE_SINGLE, 0, &plan);
  stage_use(&plan);
  stage_prepare();
  int steps = 0, left;
  for (int i = 0; i < 20000 && (left = stage_load_step()); ++i) {
    steps += left > 0;
    if (left < 0) usleep(1000);
  }
  want("every part of the stage is taken over", steps, 13);
  stage_shutdown();
  stage_prepare();
  stage_load_step();
  stage_shutdown();  // amid it
  stage_prepare();
  while ((left = stage_load_step())) if (left < 0) usleep(1000);
  want("and again after it was left", left, 0);
  stage_shutdown();
}

static int song_named(const char* title) {
  for (int i = 0; i < g.song_count; ++i)
    if (!strcmp(g.songs[i].title, title)) return i;
  return -1;
}

// Which backdrops a play asks for (StageFlowTests): its chart's, then those of the folders it was opened from.
static void asked(void) {
  const char* home = s_dir;
  char dir[500], path[600];
  snprintf(dir, sizeof dir, "%s/shelves", home);
  mkdir(dir, 0777);
  s_dir = dir;
  snprintf(path, sizeof path, "%s/Outer", dir), mkdir(path, 0777);
  snprintf(path, sizeof path, "%s/Outer/Plain", dir), mkdir(path, 0777);
  snprintf(path, sizeof path, "%s/Outer/Plain/Inner", dir), mkdir(path, 0777);
  write_file("Outer/box.def", "#TITLE:Outer\n#SCENEPRESET:MIKU\n");
  write_file("Outer/Plain/box.def", "#TITLE:Plain\n");
  write_file("Outer/Plain/Inner/box.def", "#TITLE:Inner\n#SCENEPRESET:TOHO\n");
#define SONG(name) "TITLE:" name "\nBPM:120\nCOURSE:Oni\n#START\n1212,\n#END\n"
  write_file("Outer/Plain/Inner/a.tja", SONG("a"));
  write_file("Outer/Plain/Inner/b.tja", "SCENEPRESET: no such \n" SONG("b"));
  const OtpvCallbacks cb = {act, NULL};
  game_fini(&g);
  game_init(&g, dir, NULL, NULL, cb);
  const int a = song_named("a"), b = song_named("b");
  want("the songs are there", a >= 0 && b >= 0, 1);
  for (int i = 0; i < 2; ++i) {
    g.sel_song = i ? b : a;
    p1->sel_course = 0;
    g.wheel.reopen = g.songs[g.sel_song].folder;
    wheel_load(&g.wheel, g.sel_song, 0);
    open_loading(&g, 0);
    start_song(&g);
    want("three are asked for", g.stage_ask.count, 3);
    want("its own first", strcmp(g.stage_ask.presets[0], i ? "no such" : ""), 0);
    want("then the nearest folder's", strcmp(g.stage_ask.presets[1], "TOHO"), 0);
    want("then the outer one's", strcmp(g.stage_ask.presets[2], "MIKU"), 0);
    want("for a play of one", g.stage_ask.mode, STAGE_SINGLE);
  }
  g.searching = 1;
  open_loading(&g, 0);
  g.searching = 0;
  want("a search's songs are in no folder", g.stage_ask.count, 1);
  s_dir = home;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  work();
  pictures();
  room();
  cover();
  question(1);
  question(0);
  song();
  if (argc > 2) stage(argv[2]);
  asked();
  game_fini(&g);
  puts(s_fail ? "FAILED" : "all is well");
  return s_fail;
}
