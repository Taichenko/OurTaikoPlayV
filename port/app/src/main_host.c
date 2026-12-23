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
  game_prepare(g);
  gfx_soft_clear(OTPV_RGB(18, 22, 42));
  game_render(g);
  if (gfx_soft_save_png(path)) printf("wrote %s\n", path);
  else fprintf(stderr, "failed to write %s\n", path);
}

static OtpvGame game;
static const char* out_dir = ".";

static void press(uint32_t button) {
  game.voice_playing = 0;
  game_update(&game, 1.f / 60, 0, 0, button);
}
static void run(int frames) {
  while (frames-- > 0) press(0);
}
// Runs until the scene cover has opened again.
static void settle(void) {
  for (int i = 0; i < 300 && (i == 0 || game.cover || game.entry_selected_at >= 0); ++i) {
    if (game.screen != OTPV_SCREEN_ENTRY && !game.cover) break;
    press(0);
  }
}
static void shot(const char* name) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s", out_dir, name);
  save_frame(&game, path);
}

int main(int argc, char** argv) {
  if (argc > 1) out_dir = argv[1];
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
  const char* songs_dir = (argc > 5) ? argv[5] : NULL;
  game_init(&game, songs_dir, NULL, cb);

  // 1) Entry: the credit rows, the join, the mode list
  press(OTPV_BTN_CIRCLE);
  if (game.entry_joined) return 12;  // not in the first 120 ms
  run(4);
  shot("credit_open.png");
  run(20);
  shot("credit.png");
  press(OTPV_BTN_CIRCLE);
  if (!game.entry_joined || game.screen != OTPV_SCREEN_ENTRY) return 12;
  press(OTPV_BTN_CROSS);
  if (game.entry_joined) return 13;
  run(10);
  press(OTPV_BTN_CIRCLE);
  run(9);
  shot("entry_join.png");
  press(OTPV_BTN_DOWN);
  if (game.entry_auto_mode) return 11;  // the list is not up yet
  run(75);
  shot("entry_open.png");
  run(40);
  shot("entry.png");
  press(OTPV_BTN_DOWN);
  if (!game.entry_auto_mode) return 11;
  run(12);
  shot("entry_slide.png");
  run(30);
  shot("entry_auto.png");
  press(OTPV_BTN_DOWN);  // the end of the list
  if (!game.entry_auto_mode) return 11;
  press(OTPV_BTN_UP);
  run(40);

  // Entry -> song select: the root's folders, in and out of one, then a song.
  press(OTPV_BTN_CIRCLE);
  run(4);
  shot("entry_choose.png");
  run(14);
  if (game.cover != 1 || game.music != OTPV_MUSIC_NONE) return 2;
  shot("cover.png");
  settle();
  if (game.screen != OTPV_SCREEN_SELECT || game.select_phase != 1 || !game.song_count) return 2;
  if (game.music != OTPV_MUSIC_SELECT) return 2;
  if (wheel_focus(&game.wheel)->kind != WHEEL_FOLDER) return 3;
  run(40);
  shot("select_root.png");
  press(OTPV_BTN_CROSS);  // nothing open: back to Entry
  settle();
  if (game.screen != OTPV_SCREEN_ENTRY || game.entry_joined) return 7;
  press(OTPV_BTN_CIRCLE);  // join again
  run(90);
  press(OTPV_BTN_CIRCLE);
  settle();
  if (game.screen != OTPV_SCREEN_SELECT) return 7;
  run(20);
  press(OTPV_BTN_CIRCLE);
  if (game.wheel.open_count != 1) return 4;
  run(3);
  shot("folder_opening.png");
  run(40);
  press(OTPV_BTN_CROSS);  // closes the folder
  if (game.wheel.open_count != 0 || wheel_focus(&game.wheel)->kind != WHEEL_FOLDER) return 4;
  run(40);
  press(OTPV_BTN_CIRCLE);
  run(40);
  for (int guard = 0; guard < 400 && wheel_focus(&game.wheel)->kind != WHEEL_SONG; ++guard) {
    press(wheel_focus(&game.wheel)->kind == WHEEL_FOLDER ? OTPV_BTN_CIRCLE : OTPV_BTN_RIGHT);
    run(20);
    if (guard == 1) shot("select_folders.png");
  }
  if (wheel_focus(&game.wheel)->kind != WHEEL_SONG) return 5;
  run(40);
  const int first = game.wheel.focused;
  press(OTPV_BTN_RIGHT);
  run(2);
  shot("wheel_motion.png");
  run(20);
  press(OTPV_BTN_LEFT);
  if (game.wheel.focused != first) return 5;
  run(60);
  shot("select.png");

  // the courses of the song
  press(OTPV_BTN_CIRCLE);
  if (game.select_phase != 2) return 5;
  run(15);
  press(OTPV_BTN_CROSS);  // ignored while the panel fades in
  if (game.select_phase != 2) return 6;
  shot("course_enter.png");
  run(50);
  press(OTPV_BTN_CROSS);
  if (game.select_phase != 1) return 6;
  run(5);
  shot("course_exit.png");
  run(50);
  press(OTPV_BTN_CIRCLE);
  run(60);
  if (game.diff_focus != -2) return 6;  // no course was decided on yet
  shot("select_back.png");
  press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_CIRCLE);
  if (!game.option_open) return 6;
  run(22);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_RIGHT);
  run(4);
  shot("option.png");
  press(OTPV_BTN_LEFT);  // back to x1.0
  press(OTPV_BTN_CROSS);
  run(10);
  shot("option_closing.png");
  run(20);
  if (game.option_open || game.opt_speed != 10) return 6;
  for (int guard = 0; guard < 5 && game.diff_focus < 3; ++guard) {
    const int before = game.diff_focus;
    press(OTPV_BTN_RIGHT);
    if (game.diff_focus == before) break;
  }
  run(5);
  shot("select_diff.png");
  if (game.diff_focus == 3) {
    for (int k = 0; k < 10; ++k) press(OTPV_BTN_RIGHT);
    if (game.diff_ura_at >= 0) {
      run(20);
      shot("ura_change.png");
      run(75);
      shot("select_ura.png");
      for (int k = 0; k < 10; ++k) press(OTPV_BTN_RIGHT);
      run(95);
    }
  }

  // 3) Loading curtain -> Play screen (autoplay to GOGO section mid-song)
  press(OTPV_BTN_SELECT);  // AUTO ON
  press(OTPV_BTN_CIRCLE);  // decide: the start voice, then the loading scene
  run(1);
  if (game.screen == OTPV_SCREEN_LOADING) {
    run(20);
    shot("curtain.png");
    for (int f=0; f<22; ++f) game_update(&game, 1.f/60, 0, 0, 0);
    snprintf(path, sizeof path, "%s/loading.png", out_dir);
    save_frame(&game, path);
    for (int f=0; f<120 && game.screen == OTPV_SCREEN_LOADING; ++f)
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
    press(OTPV_BTN_CIRCLE);
    settle();
    if (game.screen != OTPV_SCREEN_SELECT || game.select_phase != 1 ||
        wheel_focus(&game.wheel)->song != game.sel_song) return 10;
    run(60);
    shot("select_after.png");
    printf("Result -> wheel OK\n");
  }
  game_fini(&game);
  don3d_shutdown();
  stage_shutdown();
  skin_shutdown();
  return finished ? 0 : 8;
}
