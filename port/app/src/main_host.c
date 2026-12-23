// Host preview generator: renders Entry, Song Select, Play (mid-song!), and Result at 960x544.
#include <stdio.h>
#include <stdlib.h>

#include "game.h"
#include "gfx.h"
#include "skin.h"
#include "stage.h"
#include "don3d.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);

static int noop_action(void* user, OtpvActionType act, const char* ogg, double off,
                       OtpvSongEntry* song, int slot, int score, int crown, int rank) {
  (void)user; (void)act; (void)ogg; (void)off; (void)song;
  (void)slot; (void)score; (void)crown; (void)rank;
  return 0;
}

static void save_frame(const OtpvGame* g, const char* path) {
  if (g->screen == OTPV_SCREEN_PLAY) don3d_prepare();
  gfx_soft_clear(OTPV_RGB(18, 22, 42));
  game_render(g);
  if (gfx_soft_save_png(path)) printf("wrote %s\n", path);
  else fprintf(stderr, "failed to write %s\n", path);
}

int main(int argc, char** argv) {
  const char* out_dir = (argc > 1) ? argv[1] : ".";
  const char* skin_dir = (argc > 2) ? argv[2] : "ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics";
  const char* font_dir = (argc > 3) ? argv[3] : "build/assets/fonts";
  skin_set_root(skin_dir);
  don3d_set_root(skin_dir);
  stage_set_root(argc > 4 ? argv[4] : "ref/OurTaikoPlay/Assets/OurTaiko/Resources/Stage");
  char fpath[600];
  snprintf(fpath, sizeof fpath, "%s/ui.ttf", font_dir);
  gfx_font_load(GFX_FONT_UI, fpath);
  snprintf(fpath, sizeof fpath, "%s/title.ttf", font_dir);
  gfx_font_load(GFX_FONT_TITLE, fpath);
  gfx_set_font(GFX_FONT_UI);
  char path[512];

  OtpvCallbacks cb = {noop_action, NULL};
  static OtpvGame game;
  const char* songs_dir = (argc > 5) ? argv[5] : NULL;
  game_init(&game, songs_dir, NULL, cb);

  // 1) Entry screen (after the 19-frame StreetLit intro flash)
  for (int f=0; f<24; ++f) game_update(&game,1.f/60,0,0,0);
  snprintf(path, sizeof path, "%s/credit.png", out_dir);
  save_frame(&game,path);
  game_update(&game,1.f/60,0,0,OTPV_BTN_CIRCLE);
  if (!game.entry_joined || game.screen != OTPV_SCREEN_ENTRY) return 12;
  game_update(&game,1.f/60,0,0,OTPV_BTN_CROSS);
  if (game.entry_joined) return 13;
  game_update(&game,1.f/60,0,0,OTPV_BTN_CIRCLE);
  for (int f=0; f<9; ++f) game_update(&game,1.f/60,0,0,0);
  snprintf(path, sizeof path, "%s/entry_open.png", out_dir);
  save_frame(&game,path);
  for (int f=0; f<15; ++f) game_update(&game,1.f/60,0,0,0);
  snprintf(path, sizeof path, "%s/entry.png", out_dir);
  save_frame(&game, path);
  game_update(&game,1.f/60,0,0,OTPV_BTN_DOWN);
  if (!game.entry_auto_mode) return 11;
  snprintf(path, sizeof path, "%s/entry_auto.png", out_dir);
  save_frame(&game,path);
  game_update(&game,1.f/60,0,0,OTPV_BTN_UP);

  // Entry -> wheel; verify library wrap and back navigation.
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CIRCLE);
  if (game.select_phase != 1 || !game.song_count) return 2;
  int initial = game.sel_song;
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_RIGHT);
  if (game.sel_song != (initial + 1) % game.song_count) return 3;
  for (int f=0; f<2; ++f) game_update(&game,1.f/60,0,0,0);
  snprintf(path, sizeof path, "%s/wheel_motion.png", out_dir);
  save_frame(&game,path);
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_LEFT);    // back
  if (game.sel_song != initial) return 4;
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CIRCLE);
  if (game.select_phase != 2) return 5;
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CROSS);
  if (game.select_phase != 1) return 6;
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CROSS);
  if (game.screen != OTPV_SCREEN_ENTRY) return 7;
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CIRCLE);
  game_update(&game, 0.25f, 0.0, 0, 0);
  snprintf(path, sizeof path, "%s/select.png", out_dir);
  save_frame(&game, path);

  // 2b) Genre folders view preview (L toggle -> Anime folder -> let 200ms bg fade finish -> back)
  game_update(&game, 1.f/60, 0.0, 0, OTPV_BTN_L);
  game_update(&game, 1.f/60, 0.0, 0, OTPV_BTN_DOWN);
  for (int f=0; f<20; ++f) game_update(&game, 1.f/60, 0.0, 0, 0);
  snprintf(path, sizeof path, "%s/select_folders.png", out_dir);
  save_frame(&game, path);
  game_update(&game, 1.f/60, 0.0, 0, OTPV_BTN_R);
  for (int f=0; f<16; ++f) game_update(&game, 1.f/60, 0.0, 0, 0);

  // 2c) Select, phase 2: difficulty selector
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CIRCLE);
  game_update(&game, 0.25f, 0.0, 0, 0);
  snprintf(path, sizeof path, "%s/select_diff.png", out_dir);
  save_frame(&game, path);
  if (game.sel_course > 0) {
    game_update(&game,1.f/60,0,0,OTPV_BTN_LEFT);
    for (int f=0; f<2; ++f) game_update(&game,1.f/60,0,0,0);
    snprintf(path, sizeof path, "%s/cursor_motion.png", out_dir);
    save_frame(&game,path);
    game_update(&game,1.f/60,0,0,OTPV_BTN_RIGHT);
  }

  // 2d) Option panel preview (move cursor to Modifier button -1, open, step speed, close, restore Oni)
  const int saved_course = game.sel_course;
  const int saved_focus = game.diff_focus;
  while (game.diff_focus > -1) game_update(&game, 1.f/60, 0, 0, OTPV_BTN_LEFT);
  game_update(&game, 1.f/60, 0, 0, OTPV_BTN_CIRCLE);
  for (int f=0; f<22; ++f) game_update(&game, 1.f/60, 0, 0, 0);
  if (game.option_open) {
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_DOWN);
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_RIGHT);
    for (int f=0; f<4; ++f) game_update(&game, 1.f/60, 0, 0, 0);
    snprintf(path, sizeof path, "%s/option.png", out_dir);
    save_frame(&game, path);
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_LEFT); // restore speed x1.0
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_CROSS);
  }
  while (game.sel_course < saved_course || game.diff_focus < saved_focus)
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_RIGHT);

  // 3) Loading curtain -> Play screen (autoplay to GOGO section mid-song)
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_SELECT);  // AUTO ON
  game_update(&game, 0.016f, 0.0, 0, OTPV_BTN_CIRCLE);  // Start -> Loading!
  if (game.screen == OTPV_SCREEN_LOADING) {
    for (int f=0; f<42; ++f) game_update(&game, 1.f/60, 0, 0, 0);
    snprintf(path, sizeof path, "%s/loading.png", out_dir);
    save_frame(&game, path);
    for (int f=0; f<60 && game.screen == OTPV_SCREEN_LOADING; ++f)
      game_update(&game, 1.f/60, 0, 0, 0);
  }
  for (int i = 0; i < 1400; ++i) {
    game_update(&game, 1.0f / 60.0f, 0.0, 0, 0);
    if (game.song_ms >= 20500.0 && game.gogo_active) break;
  }
  {
    int pending = 0, vis = 0;
    for (int i = 0; i < game.chart.note_count; ++i) {
      const OtpvNote* n = &game.chart.notes[i];
      if (n->state == 0) ++pending;
      double x = 618.0 + n->scroll * (n->time_ms - game.song_ms) * n->bpm / 240000.0 * 1440.0;
      if (n->state == 0 && x > -240 && x < 2160) ++vis;
    }
    printf("dbg play: song_ms=%.1f notes=%d pending=%d visible=%d gogo=%d combo=%d score=%d good=%d ok=%d bad=%d\n",
           game.song_ms, game.chart.note_count, pending, vis, game.gogo_active,
           game.combo, game.score, game.good, game.ok, game.bad);
  }
  snprintf(path, sizeof path, "%s/play.png", out_dir);
  save_frame(&game, path);

  // 4) Result screen (run to song end), grabbing Ending clip frames on the way
  {
    int shot1 = 0, shot2 = 0;
    for (int i = 0; i < 60*60*30 && game.screen == OTPV_SCREEN_PLAY; ++i) {
      game_update(&game, 1.0f / 60.0f, 0.0, 0, 0);
      if (game.ending_active) {
        if (!shot1 && game.ending_t >= 1.0f) {
          shot1 = 1;
          printf("ending frame: screen=%d (PLAY=%d) t=%.2f dur=%.3f\n", (int)game.screen,
                 (int)OTPV_SCREEN_PLAY, game.ending_t, game.ending_duration);
          snprintf(path, sizeof path, "%s/ending_f1.png", out_dir);
          save_frame(&game, path);
        } else if (shot1 && !shot2 && game.ending_t >= 2.2f) {
          shot2 = 1;
          snprintf(path, sizeof path, "%s/ending_f2.png", out_dir);
          save_frame(&game, path);
        }
      }
    }
  }
  int finished = game.screen == OTPV_SCREEN_RESULT;
  if (finished) {
    snprintf(path, sizeof path, "%s/result_open.png", out_dir);
    save_frame(&game, path);
    for (int f=0; f<60; ++f) game_update(&game,1.f/60,0,0,0);
    snprintf(path, sizeof path, "%s/result.png", out_dir);
    save_frame(&game, path);
    double stopped = game.song_ms;
    for (int f=0; f<10; ++f) game_update(&game,1.f/60,0,0,0);
    if (game.screen != OTPV_SCREEN_RESULT || game.song_ms != stopped) return 9;
    snprintf(path, sizeof path, "%s/result_shine.png", out_dir);
    save_frame(&game, path);
    // Toggle Result TimingPage (判定详情)
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_RIGHT);
    for (int f=0; f<15; ++f) game_update(&game, 1.f/60, 0, 0, 0);
    if (game.res_page != 1) return 14;
    snprintf(path, sizeof path, "%s/result_detail.png", out_dir);
    save_frame(&game, path);
    game_update(&game, 1.f/60, 0, 0, OTPV_BTN_LEFT);
    for (int f=0; f<15; ++f) game_update(&game, 1.f/60, 0, 0, 0);
    // ResultBoard timeline frames: crown pop and message pop.
    for (int f=0; f<60*14 && game.end_timer < 10.2f; ++f) game_update(&game,1.f/60,0,0,0);
    snprintf(path, sizeof path, "%s/result_crown.png", out_dir);
    save_frame(&game, path);
    for (int f=0; f<60*10 && game.end_timer < 17.5f; ++f) game_update(&game,1.f/60,0,0,0);
    snprintf(path, sizeof path, "%s/result_message.png", out_dir);
    save_frame(&game, path);
  } else fprintf(stderr, "Expected Result, got screen %d\n", game.screen);

  printf("songs=%d  final_screen=%d  score=%d  good=%d ok=%d bad=%d rolls=%d max_combo=%d\n",
         game.song_count, (int)game.screen, game.score, game.good, game.ok, game.bad,
         game.rolls, game.max_combo);

  if (finished) {
    game_update(&game,1.f/60,0,0,OTPV_BTN_CIRCLE);
    if (game.screen != OTPV_SCREEN_SELECT || game.select_phase != 1) return 10;
    printf("Result -> wheel OK\n");
  }
  game_fini(&game);
  don3d_shutdown();
  stage_shutdown();
  skin_shutdown();
  return finished ? 0 : 8;
}
