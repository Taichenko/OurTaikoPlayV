// Which motion the 3D Don plays on each screen, and where it stands on Entry.
//   (objects of game gfx_soft skin stage otanim don3d songlib tja) don_scene_test <skin> <fonts> <stage> [out dir]
// Upstream: EntryDons.Show, SongSelectScene.PlaceDons / OnOptionsOpened / OnOptionsClosing,
// DonLaneDriver.OnEnding, ResultBoard.PlaceDon / DrawDon.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game.h"
#include "gfx.h"
#include "pictures.h"
#include "skin.h"
#include "stage.h"
#include "don3d.h"
#include "ui_font.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);

static OtpvGame g;
static OtpvSeat* const p1 = &g.seats[0];
static int s_fail = 0;
static const char* s_out = NULL;

static int act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc,
               int cr, int r) {
  (void)u; (void)a; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  return 0;
}
static void step(uint32_t b) {
  g.voice_playing = 0;
  game_update(&g, 1.0f / 60.0f, 0, 0, b);
}
static void run(int frames) { while (frames-- > 0) step(0); }
// Until the scene cover has opened on the next screen.
static void until_screen(OtpvScreen screen) {
  for (int i = 0; i < 600 && (g.screen != screen || g.cover); ++i) step(0);
  if (g.screen != screen) s_fail |= printf("FAIL screen %d, not %d\n", g.screen, screen) > 0;
}
// From the wheel to a song's courses, through the folders it is in.
static void to_courses(void) {
  for (int i = 0; i < 400 && wheel_focus(&g.wheel)->kind != WHEEL_SONG; ++i) {
    step(wheel_focus(&g.wheel)->kind == WHEEL_FOLDER ? OTPV_BTN_CIRCLE : OTPV_BTN_RIGHT);
    run(20);
  }
  step(OTPV_BTN_CIRCLE);
  run(60);
}
static void expect(const char* what, int want) {
  const int got = don3d_anim();
  printf("%s %-34s motion %d (want %d)\n", got == want ? "ok  " : "FAIL", what, got, want);
  s_fail |= got != want;
}
static void shot(const char* name) {
  char p[600];
  if (!s_out) return;
  snprintf(p, sizeof p, "%s/%s.png", s_out, name);
  game_prepare(&g);
  gfx_soft_clear(OTPV_RGB(18, 22, 42));
  game_render(&g);
  gfx_soft_save_png(p);
}
// Frames until the Don stops playing `anim`.
static int until_not(int anim, int most) {
  int n = 0;
  while (don3d_anim() == anim && n < most) { step(0); ++n; }
  return n;
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  char p[600];
  pictures_at_once();  // its frames wait for no thread
  skin_set_root(argv[1]);
  don3d_set_root(argv[1]);
  stage_set_root(argv[3]);
  if (argc > 4) s_out = argv[4];
  snprintf(p, sizeof p, "%s/ui.ttf", argv[2]);
  gfx_font_load(GFX_FONT_UI, p);
  snprintf(p, sizeof p, "%s/title.ttf", argv[2]);
  gfx_font_load(GFX_FONT_TITLE, p);
  snprintf(p, sizeof p, "%s/zh.ttf", argv[2]);
  gfx_font_load(GFX_FONT_ZH, p);
  snprintf(p, sizeof p, "%s/faces.bin", argv[2]);
  ui_font_load_table(p);
  const OtpvCallbacks cb = {act, NULL};
  game_init(&g, NULL, NULL, NULL, cb);

  until_screen(OTPV_SCREEN_ENTRY);  // the cover it opens with
  if (g.don_scene != OTPV_DON_NONE) s_fail |= printf("FAIL a Don before anyone joined\n") > 0;
  step(OTPV_BTN_CIRCLE);
  expect("Entry, joined", DON_ANIM_ENTRY_IN);
  printf("     EntryIn ran %d frames\n", until_not(DON_ANIM_ENTRY_IN, 600));
  expect("Entry, after EntryIn", DON_ANIM_ENTRY_LOOP);
  run(200);
  expect("Entry, waiting", DON_ANIM_ENTRY_LOOP);

  step(OTPV_BTN_CIRCLE);
  until_screen(OTPV_SCREEN_SELECT);
  expect("Select", DON_ANIM_SELECT_LOOP);
  run(100);
  to_courses();
  expect("Select, courses", DON_ANIM_SELECT_LOOP);
  while (p1->diff_focus > -1) step(OTPV_BTN_LEFT);
  while (p1->diff_focus < -1) step(OTPV_BTN_RIGHT);
  step(OTPV_BTN_CIRCLE);
  expect("Select, options opened", DON_ANIM_SELECT_PANEL_UP);
  run(12);
  shot("option_up");
  until_not(DON_ANIM_SELECT_PANEL_UP, 600);
  expect("Select, options open", DON_ANIM_SELECT_LOOP);
  step(OTPV_BTN_CROSS);
  expect("Select, options closed", DON_ANIM_SELECT_PANEL_DOWN);
  until_not(DON_ANIM_SELECT_PANEL_DOWN, 600);
  expect("Select, after closing", DON_ANIM_SELECT_LOOP);

  while (p1->diff_focus < 0) step(OTPV_BTN_RIGHT);
  step(OTPV_BTN_SELECT);
  step(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 60 * 600 && !g.ending_active; ++i) step(0);
  printf("     ending: clear=%d good=%d ok=%d bad=%d\n", p1->res_clear, p1->good, p1->ok, p1->bad);
  expect("Ending, full combo", DON_ANIM_FULL_COMBO);
  run(20);
  shot("ending_fullcombo");
  for (int i = 0; i < 60 * 60 && g.screen == OTPV_SCREEN_PLAY; ++i) step(0);
  expect("Result, cleared", DON_ANIM_NORMAL);
  run(60 * 12);
  expect("Result, cleared, later", DON_ANIM_NORMAL);

  // The same song failed: no input at all.
  step(OTPV_BTN_CIRCLE);
  if (!g.cover) step(OTPV_BTN_CIRCLE);  // the first landed the reveal
  until_screen(OTPV_SCREEN_SELECT);
  to_courses();
  while (p1->diff_focus < 0) step(OTPV_BTN_RIGHT);
  if (p1->auto_play) step(OTPV_BTN_SELECT);
  step(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 60 * 600 && !g.ending_active; ++i) step(0);
  printf("     ending: clear=%d good=%d ok=%d bad=%d\n", p1->res_clear, p1->good, p1->ok, p1->bad);
  if (don3d_anim() == DON_ANIM_FULL_COMBO) s_fail |= printf("FAIL cheers on a failed play\n") > 0;
  for (int i = 0; i < 60 * 60 && g.screen == OTPV_SCREEN_PLAY; ++i) step(0);
  expect("Result, failed", DON_ANIM_MISS_NORMAL);
  run(30);
  shot("result_failed");
  until_not(DON_ANIM_MISS_NORMAL, 600);
  expect("Result, failed, waiting", DON_ANIM_NORMAL);
  int n = 0;
  while (!p1->don_result_miss && n < 3000) { step(0); ++n; }
  printf("     sulks at %.3f s\n", g.end_timer);
  expect("Result, failed, rows landed", DON_ANIM_MISS6);
  run(10);
  shot("result_miss6");
  run(600);
  expect("Result, failed, for good", DON_ANIM_MISS6);  // Miss6 loops (Chara3D.SetAnim)
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
