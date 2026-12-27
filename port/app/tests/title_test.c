// The title page (PresentedScene): how its pages fade, what it waits for and for how long, and that it is there
// once. Arguments: a folder to write to, the staged skin, the fonts. With a folder of pictures.pak for the skin it
// also says whether Entry's pictures were all read ahead.
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// The servers, as online_starting tells of them.
static int s_asking;
static int starting(char* text, int size) {
  if (s_asking) snprintf(text, (size_t)size, "正在选择服务器线路…");
  return s_asking;
}
#define online_starting starting
#include "../src/title.c"
#undef online_starting
#include "../src/gfx.h"
#include "../src/pack.h"
#include "../src/ui_font.h"

static OtpvGame g;
static OtpvSeat* const p1 = &g.seats[0];
static int s_fail;
static const char* s_dir;

static void want(const char* what, double got, double expected) {
  const int ok = fabs(got - expected) < 1e-4;
  printf("%s %-58s %g%s", ok ? "ok  " : "FAIL", what, got, ok ? "\n" : "");
  if (!ok) printf(" (want %g)\n", expected);
  s_fail |= !ok;
}

static int s_voices;
static double s_voice_ms;
static int act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  if (a != OTPV_ACT_SFX_VOICE_PRESENTED) return 0;
  ++s_voices;
  s_voice_ms = g.title.ms;
  return 0;
}
static const OtpvCallbacks CB = {act, NULL};

static void timeline(void) {
  want("the start-up picture is whole", title_poster_alpha(0), 1);
  want("half gone to the eye", title_poster_alpha(250), 0.25);
  want("and gone", title_poster_alpha(500), 0);
  want("nothing at the start", title_page_alpha(0, 0), 0);
  want("the card halfway in", title_page_alpha(0, 600), 0.5);
  want("and there", title_page_alpha(0, 1200), 1);
  want("still, before the next", title_page_alpha(0, 3000), 1);
  want("not yet the contributors", title_page_alpha(1, 3000), 0);
  want("they come over the card", title_page_alpha(1, 3300), 0.25);
  want("which goes as they come", title_page_alpha(0, 3300), 0.75);
  want("and is gone", title_page_alpha(0, 4200), 0);
  want("the license", title_page_alpha(2, 6600), 0.5);
  want("over the contributors", title_page_alpha(1, 6600), 0.5);
  want("the last one stays", title_page_alpha(2, 1e6), 1);
  want("the others do not", title_page_alpha(0, 1e6) + title_page_alpha(1, 1e6), 0);
  int fading = 0;
  for (int ms = 0; ms < 20000; ++ms)
    for (int page = 0; page < TITLE_PAGES && title_still(ms); ++page) {
      const float alpha = title_page_alpha(page, ms);
      fading += alpha > 0 && alpha < 1;
    }
  want("no page fades while it stands still", fading, 0);
  want("which it does", title_still(1200) && title_still(2999) && !title_still(3001) && !title_still(7199) && title_still(9001), 1);
}

static void waiting(void) {
  want("not before the pages have had their time", title_over(8999, 1, 0), 0);
  want("then at once", title_over(9000, 1, 0), 1);
  want("the servers are waited for", title_over(9000, 1, 1), 0);
  want("but not for longer than this", title_over(14999, 1, 1) == 0 && title_over(15000, 1, 1) == 1, 1);
  want("the console's own work is, always", title_over(1e6, 0, 0), 0);
}

static void places(void) {
  float at[2];
  title_person_at(0, 4, at);
  want("four in a row: the first", at[0], -540);
  want("in the middle", at[1], 0);
  title_person_at(4, 7, at);
  want("seven: the first row's last", at[0], 720);
  want("above", at[1], -150);
  title_person_at(5, 7, at);
  want("the second row's first", at[0], -180);
  want("below", at[1], 150);
}

static void frame(uint32_t pressed) {
  game_update(&g, 1.0f / 60, 0, 0, pressed);
  if (pressed) {
    game_pointer(&g, OTPV_POINTER_DOWN, 480, 272);
    game_pointer(&g, OTPV_POINTER_UP, 480, 272);
  }
  static int turn;
  if (g.screen == OTPV_SCREEN_TITLE && g.title.step != TITLE_AHEAD && ++turn % 60) return;  // it is slow here
  game_prepare(&g);
  skin_frame();
  text_frame();
  game_render(&g);
}
// Up to `ms` of the title page, or until it closes. The helpers have real time to do their part.
static void go(double ms) {
  while (g.screen == OTPV_SCREEN_TITLE && !g.cover && g.title.ms < ms) {
    frame((g.fps_frames++ & 1) ? OTPV_BTN_CIRCLE | OTPV_BTN_START | OTPV_BTN_CROSS : 0);
    if (!title_opened(&g) || g.title.step < TITLE_READY) usleep(1000);
  }
}

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
// How many pixels of the frame at hand are not those of `like`, or not black without it.
static int unlike(const uint32_t* like) {
  char path[600];
  static unsigned char file[4 << 20];
  int w = 0, h = 0, n = 0;
  gfx_soft_clear(OTPV_RGB(90, 0, 90));
  skin_frame();
  text_frame();
  game_render(&g);
  snprintf(path, sizeof path, "%s/frame.png", s_dir);
  gfx_soft_save_png(path);
  FILE* f = fopen(path, "rb");
  const int size = f ? (int)fread(file, 1, sizeof file, f) : 0;
  if (f) fclose(f);
  uint32_t* px = pictures_decode(file, size, &w, &h);
  for (int i = 0; px && i < w * h; ++i) n += ((px[i] ^ (like ? like[i] : 0)) & 0xFFFFFF) != 0;
  free(px);
  return px ? n : -1;
}

static pthread_t s_first;
static int s_elsewhere;
static int s_hold;
static void also(void) {
  s_elsewhere = !pthread_equal(s_first, pthread_self());
  while (__atomic_load_n(&s_hold, __ATOMIC_ACQUIRE)) usleep(1000);
}

static void open_page(void) {
  s_voices = 0;
  game_fini(&g);
  game_init_title(&g, s_dir, NULL, NULL, CB, also);
}

static void whole(void) {
  char path[600];
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%d.tja", s_dir, i);
    FILE* f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); exit(2); }
    fprintf(f, "TITLE:Song %d\nBPM:120\nCOURSE:Oni\nLEVEL:5\n#START\n1010,\n#END\n", i);
    fclose(f);
  }
  game_init(&g, s_dir, NULL, NULL, CB);
  const int songs = g.song_count, folders = g.folder_count, boards = g.wheel.count, course = p1->sel_course;
  want("without it Entry comes first", g.screen == OTPV_SCREEN_ENTRY && !g.title.left, 1);
  want("and three songs at least", songs >= 3, 1);

  // Nothing to wait for.
  const char* last;
  skin_unexpected(&last);
  s_asking = 0;
  open_page();
  // The start-up picture is read at once, before any frame; nothing else is, and nothing after it.
  want("one picture is read on the spot", skin_unexpected(&last), 1);
  want("the start-up picture", strcmp(last, POSTER), 0);
  want("the title page comes first", g.screen, OTPV_SCREEN_TITLE);
  int w = 0, h = 0, brighter = 0;
  uint32_t* poster = skin_read(POSTER, &w, &h);
  want("the start-up picture has the screen's size", poster && w == 960 && h == 544, 1);
  if (!poster) return;
  game_update(&g, 1.0f / 60, 0, 0, 0);
  want("the first frame is the start-up picture", unlike(poster), 0);
  free(poster);
  double before = g.title.poster_ms;
  while (g.title.ms == 0 && g.title.poster_ms < TITLE_POSTER_MS) {
    game_update(&g, 1.0f / 60, 0, 0, OTPV_BTN_CIRCLE);
    if (g.title.poster_ms == 0) usleep(1000);
    brighter += g.title.poster_ms < before;
    before = g.title.poster_ms;
  }
  want("which goes to black", brighter || unlike(NULL), 0);
  want("before the pages begin", g.title.ms, 0);
  go(380);
  want("no voice yet", s_voices, 0);
  go(8900);
  want("the voice was heard once", s_voices, 1);
  want("when it is due", s_voice_ms >= 400 && s_voice_ms < 420, 1);
  want("nothing skips it", g.screen == OTPV_SCREEN_TITLE && !g.cover && !g.title.left, 1);
  want("all is ready behind it", g.title.step, TITLE_READY);
  want("and nothing is told", strlen(g.title.progress), 0);
  want("another thread was at it", s_elsewhere, 1);
  want("the same songs", g.song_count == songs && g.folder_count == folders && g.wheel.count == boards && p1->sel_course == course, 1);
  go(1e6);
  want("it closes after nine seconds", g.title.left && g.cover == 1 && g.title.ms >= 9000 && g.title.ms < 9020, 1);
  want("for Entry", g.cover_to, OTPV_SCREEN_ENTRY);
  for (int i = 0; i < 120; ++i) frame(0);
  want("where it goes", g.screen == OTPV_SCREEN_ENTRY && !g.cover, 1);
  if (pack_is_open()) {
    const int late = skin_unexpected(&last);
    if (late) printf("not read ahead: %s\n", last);
    want("with every picture read ahead", late, 0);
  }

  // Into song select and back again: it was there once.
  const int heard = s_voices;
  int seen = 0;
  for (int to = OTPV_SCREEN_SELECT; to >= OTPV_SCREEN_ENTRY; --to) {
    switch_scene(&g, (OtpvScreen)to);
    for (int i = 0; i < 160; ++i) {
      frame(0);
      seen |= g.screen == OTPV_SCREEN_TITLE;
    }
    want(to ? "song select" : "Entry again", g.screen, to);
  }
  want("no second title page", seen || s_voices != heard, 0);

  // Without a network that answers.
  s_asking = 1;
  open_page();
  go(9500);
  want("the last page waits for the servers", g.screen == OTPV_SCREEN_TITLE && !g.cover, 1);
  want("and tells of it", !strcmp(g.title.progress, "正在选择服务器线路…"), 1);
  go(1e6);
  want("not for ever", g.cover == 1 && g.title.ms >= 15000 && g.title.ms < 15020, 1);
  want("nothing is told any more", strlen(g.title.progress), 0);
  open_page();
  go(10000);
  s_asking = 0;
  go(1e6);
  want("once they have answered it goes on", g.cover == 1 && g.title.ms < 10040, 1);

  // Songs that take their time.
  __atomic_store_n(&s_hold, 1, __ATOMIC_RELEASE);
  open_page();
  go(20000);
  want("the songs are waited for", g.screen == OTPV_SCREEN_TITLE && !g.cover && title_page_alpha(2, g.title.ms) == 1, 1);
  want("and that is told", !strncmp(g.title.progress, "正在读取本地谱面…", strlen("正在读取本地谱面…")), 1);
  __atomic_store_n(&s_hold, 0, __ATOMIC_RELEASE);
  go(1e6);
  want("then it goes on", g.cover == 1 && g.song_count == songs, 1);

  open_page();  // left while the thread is still at it
  game_fini(&g);
  want("nothing is left running", s_opening.running, 0);
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  s_dir = argv[1];
  s_first = pthread_self();
  skin_set_root(argv[2]);
  don3d_set_root(argv[2]);
  char path[600];
  static const char* const FONTS[] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s", argv[3], FONTS[i]);
    gfx_font_load(i ? (i == 1 ? GFX_FONT_TITLE : GFX_FONT_ZH) : GFX_FONT_UI, path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[3]);
  ui_font_load_table(path);
  text_start_thread();
  timeline();
  waiting();
  places();
  whole();
  text_free();
  don3d_shutdown();
  skin_shutdown();
  printf(s_fail ? "title: FAILED\n" : "title: ok\n");
  return s_fail;
}
