// What the threads bring in: a scene that stays covered until it is whole, pictures that are asked for and not waited
// for, a song's own files, and the account of what the game's thread did itself.
//   loads_test <out dir> [stage dir]
#include <pthread.h>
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

static void song(void) {
  write_picture("back.png");
  write_file("words.lrc", "[00:01.00]one\n[00:02.00]two\n");
  open_chart("LYRICS:words.lrc\nBGIMAGE:back.png\n", "1212,\n1111,", 1);
  const OtpvSongEntry s = g.songs[0];
  SongAhead a, b;
  song_ahead_begin(&s, 0, 1, NULL, NULL);
  for (int i = 0; i < 4000 && !song_ahead_ready(); ++i) usleep(1000);
  want("the chart is there", song_ahead_chart() != NULL, 1);
  song_ahead_take(&s, 0, 1, NULL, NULL, &a);
  want("and handed over once", song_ahead_chart() == NULL, 1);
  want("with the rest", a.has_chart && a.lyrics && (a.picture.tex || a.picture.px), 1);
  song_ahead_begin(&s, 0, 0, NULL, NULL);
  song_ahead_take(&s, 0, 1, NULL, NULL, &b);  // the lyrics were off when it was begun
  want("another is not taken for it", b.has_chart && b.lyrics && (b.picture.tex || b.picture.px), 1);
  want("the same chart", a.chart.note_count == b.chart.note_count && a.chart.note_count == 8, 1);
  int same = 1;
  for (int i = 0; i < a.chart.note_count; ++i) same &= a.chart.notes[i].time_ms == b.chart.notes[i].time_ms && a.chart.notes[i].kind == b.chart.notes[i].kind;
  want("note by note", same, 1);
  songlib_free_chart(&a.chart);
  songlib_free_chart(&b.chart);
  lyrics_free(a.lyrics);
  lyrics_free(b.lyrics);
  stage_picture_free(&a.picture);
  stage_picture_free(&b.picture);
  song_ahead_begin(&s, 0, 1, NULL, NULL);
  song_ahead_drop();
  want("nothing is left", song_ahead_ready() && !song_ahead_chart(), 1);
}

static void stage(const char* root) {
  stage_shutdown();
  stage_set_root(root);
  stage_prepare();
  int steps = 0, left;
  for (int i = 0; i < 20000 && (left = stage_load_step()); ++i) {
    steps += left > 0;
    if (left < 0) usleep(1000);
  }
  want("every part of the stage is taken over", steps, 10);
  stage_shutdown();
  stage_prepare();
  stage_load_step();
  stage_shutdown();  // amid it
  stage_prepare();
  while ((left = stage_load_step())) if (left < 0) usleep(1000);
  want("and again after it was left", left, 0);
  stage_shutdown();
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  work();
  pictures();
  cover();
  song();
  if (argc > 2) stage(argv[2]);
  game_fini(&g);
  puts(s_fail ? "FAILED" : "all is well");
  return s_fail;
}
