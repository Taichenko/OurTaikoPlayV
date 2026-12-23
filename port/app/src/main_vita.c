#include <psp2/touch.h>
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/power.h>
#include <stdint.h>

#include "audio.h"
#include "game.h"
#include "gfx.h"
#include "skin.h"
#include "stage.h"
#include "ui_font.h"
#include "don3d.h"

#define DATA_ROOT   "ux0:data/ourtaiko"
#define SONGS_DIR   "ux0:data/ourtaiko/songs"
#define SCORES_PATH "ux0:data/ourtaiko/scores.bin"

static OtpvGame g_game;

static int on_game_action(void* user, OtpvActionType act, const char* ogg_path, double offset_ms,
                          OtpvSongEntry* song, int slot, int score, int crown, int rank) {
  (void)user;
  switch (act) {
    case OTPV_ACT_SFX_DON:      audio_play_sfx(SFX_DON); break;
    case OTPV_ACT_SFX_KA:       audio_play_sfx(SFX_KA); break;
    case OTPV_ACT_SFX_BIG_DON:  audio_play_sfx(SFX_BIG_DON); break;
    case OTPV_ACT_SFX_BIG_KA:   audio_play_sfx(SFX_BIG_KA); break;
    case OTPV_ACT_SFX_BALLOON:  audio_play_sfx(SFX_BALLOON); break;
    case OTPV_ACT_SFX_KUSUDAMA: audio_play_sfx(SFX_KUSUDAMA); break;
    case OTPV_ACT_SFX_ADLIB:    audio_play_sfx(SFX_ADLIB); break;
    case OTPV_ACT_SFX_MOVE:     audio_play_sfx(SFX_MENU_MOVE); break;
    case OTPV_ACT_SFX_OK:       audio_play_sfx(SFX_MENU_OK); break;
    case OTPV_ACT_SFX_ENTRY_SELECT: audio_play_sfx(SFX_ENTRY_SELECT); break;
    case OTPV_ACT_SFX_URA_SWITCH:   audio_play_sfx(SFX_URA_SWITCH); break;
    case OTPV_ACT_SFX_CANCEL:       audio_play_sfx(SFX_CANCEL); break;
    case OTPV_ACT_SFX_VOICE_START:  audio_play_sfx(SFX_VOICE_START); break;
    case OTPV_ACT_SFX_COMBO_50:     audio_play_sfx(SFX_COMBO_50); break;
    case OTPV_ACT_SFX_COMBO_100:    audio_play_sfx(SFX_COMBO_100); break;
    case OTPV_ACT_SFX_COMBO_200:    audio_play_sfx(SFX_COMBO_200); break;
    case OTPV_ACT_SFX_COMBO_300:    audio_play_sfx(SFX_COMBO_300); break;
    case OTPV_ACT_SFX_COMBO_400:    audio_play_sfx(SFX_COMBO_400); break;
    case OTPV_ACT_SFX_COMBO_500:    audio_play_sfx(SFX_COMBO_500); break;
    case OTPV_ACT_SFX_COMBO_600:    audio_play_sfx(SFX_COMBO_600); break;
    case OTPV_ACT_SFX_COMBO_700:    audio_play_sfx(SFX_COMBO_700); break;
    case OTPV_ACT_SFX_COMBO_800:    audio_play_sfx(SFX_COMBO_800); break;
    case OTPV_ACT_SFX_COMBO_900:    audio_play_sfx(SFX_COMBO_900); break;
    case OTPV_ACT_SFX_COMBO_1000:   audio_play_sfx(SFX_COMBO_1000); break;
    case OTPV_ACT_SFX_ENDING_FAIL:      audio_play_sfx(SFX_ENDING_FAIL); break;
    case OTPV_ACT_SFX_ENDING_CLEAR:     audio_play_sfx(SFX_ENDING_CLEAR); break;
    case OTPV_ACT_SFX_ENDING_FULLCOMBO: audio_play_sfx(SFX_ENDING_FULLCOMBO); break;
    case OTPV_ACT_SFX_ENDING_DONDERFUL: audio_play_sfx(SFX_ENDING_DONDERFUL); break;
    case OTPV_ACT_SFX_TICK:
      if (!audio_song_has_bgm()) audio_play_sfx(SFX_TICK);
      break;
    case OTPV_ACT_SFX_TICK_BAR:
      if (!audio_song_has_bgm()) audio_play_sfx(SFX_TICK_BAR);
      break;
    case OTPV_ACT_START_SONG:
      audio_song_load(ogg_path, offset_ms);
      break;
    case OTPV_ACT_STOP_SONG:
      audio_song_stop();
      break;
    case OTPV_ACT_PAUSE_SONG:
      audio_song_pause(1);
      break;
    case OTPV_ACT_RESUME_SONG:
      audio_song_pause(0);
      break;
    case OTPV_ACT_SAVE_SCORE:
      songlib_save_score(SCORES_PATH, song, slot, score, crown, rank,
                         (const int[4]){g_game.good, g_game.ok, g_game.bad, g_game.rolls});
      break;
    case OTPV_ACT_STOP_COUNT_LOOP:
      audio_stop_sfx(SFX_COUNT_LOOP);
      break;
    default:
      if (act >= OTPV_ACT_SFX_SKIP && act <= OTPV_ACT_SFX_VOICE_RESULT_PERFECT)
        audio_play_sfx((OtSfxKind)(SFX_SKIP + (act - OTPV_ACT_SFX_SKIP)));
      break;
  }
  return 0;
}

static uint32_t map_buttons(uint32_t edge) {
  uint32_t out = 0;
  if (edge & SCE_CTRL_LEFT)     out |= OTPV_BTN_LEFT;
  if (edge & SCE_CTRL_RIGHT)    out |= OTPV_BTN_RIGHT;
  if (edge & SCE_CTRL_UP)       out |= OTPV_BTN_UP;
  if (edge & SCE_CTRL_DOWN)     out |= OTPV_BTN_DOWN;
  if (edge & SCE_CTRL_CIRCLE)   out |= OTPV_BTN_CIRCLE;
  if (edge & SCE_CTRL_CROSS)    out |= OTPV_BTN_CROSS;
  if (edge & SCE_CTRL_SQUARE)   out |= OTPV_BTN_SQUARE;
  if (edge & SCE_CTRL_TRIANGLE) out |= OTPV_BTN_TRI;
  if (edge & SCE_CTRL_LTRIGGER) out |= OTPV_BTN_L;
  if (edge & SCE_CTRL_RTRIGGER) out |= OTPV_BTN_R;
  if (edge & SCE_CTRL_START)    out |= OTPV_BTN_START;
  if (edge & SCE_CTRL_SELECT)   out |= OTPV_BTN_SELECT;
  return out;
}

// Starts and stops the menus' music and the preview as the game asks.
static void play_menu_music(void) {
  static const char* const MUSIC[] = {NULL, "app0:/data/sound/entry/bgm.ogg",
                                      "app0:/data/sound/song_select/bgm.ogg",
                                      "app0:/data/sound/result/bgm.ogg"};
  static int music = OTPV_MUSIC_NONE, preview = -1;
  audio_music_set_volume(g_game.music_muted ? 0.0f : 1.0f);
  if (g_game.preview_song != preview) {
    preview = g_game.preview_song;
    if (preview < 0) audio_preview_play(NULL, 0.0);
    else audio_preview_play(g_game.songs[preview].ogg_path, g_game.songs[preview].demo_start);
  }
  if (g_game.music != music) {
    music = g_game.music;
    audio_music_play(MUSIC[music]);
  }
}

int main(void) {
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);
  scePowerSetGpuXbarClockFrequency(166);

  sceIoMkdir(DATA_ROOT, 0777);
  sceIoMkdir(SONGS_DIR, 0777);

  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  skin_set_root("app0:/data/skin");
  audio_init();
  audio_load_skin_sounds("app0:/data/sound");
  gfx_vita_init();
  gfx_font_load(GFX_FONT_UI, "app0:/data/fonts/ui.ttf");
  gfx_font_load(GFX_FONT_TITLE, "app0:/data/fonts/title.ttf");
  gfx_font_load(GFX_FONT_ZH, "app0:/data/fonts/zh.ttf");
  ui_font_load_table("app0:/data/fonts/faces.bin");
  stage_set_root("app0:/data/stage");
  don3d_set_root("app0:/data/skin");

  OtpvCallbacks cb = {on_game_action, NULL};
  game_init(&g_game, SONGS_DIR, SCORES_PATH, cb);

  uint32_t prev_btn = 0;
  int prev_touch = 0;
  uint64_t prev_us = sceKernelGetProcessTimeWide();
  uint64_t perf_t0 = prev_us;
  int perf_frames = 0;
  uint64_t don_us = 0;  // CPU time of game_prepare: skinning and submitting the 3D Don

  for (;;) {
    SceCtrlData pad;
    uint32_t edge = 0;
    if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
      edge = pad.buttons & ~prev_btn;
      prev_btn = pad.buttons;
    }

    const uint64_t now_us = sceKernelGetProcessTimeWide();
    float dt = (float)(now_us - prev_us) / 1000000.0f;
    prev_us = now_us;

    // Frame budget probe: written to the Vita log (VitaShell) and to Vita3K's log once per 2 s.
    ++perf_frames;
    if (now_us - perf_t0 >= 2000000ULL) {
      const double secs = (double)(now_us - perf_t0) / 1000000.0;
      SceKernelFreeMemorySizeInfo mem = {0};
      mem.size = (int)sizeof mem;
      sceKernelGetFreeMemorySize(&mem);
      // Plain integers: some printf implementations (and log viewers) handle %f poorly.
      const int fps10 = (int)((double)perf_frames * 10.0 / secs);
      sceClibPrintf("OTPV_PERF fps10=%d screen=%d free_user=%d don_us=%d\n", fps10,
                    (int)g_game.screen, mem.size_user, (int)(don_us / (uint64_t)perf_frames));
      don_us = 0;
      perf_t0 = now_us;
      perf_frames = 0;
    }
    if (dt < 0.0f) dt = 0.0166667f;
    if (dt > 0.05f) dt = 0.05f;

    // Front touch on the difficulty selector: tap to select, tap again to confirm.
    SceTouchData touch;
    int touching = 0;
    if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) > 0 && touch.reportNum > 0) {
      touching = 1;
      if (!prev_touch) {
        // Touch reports the 1920x1080 panel; the design canvas has a 2 px screen offset.
        game_touch(&g_game, touch.report[0].x, touch.report[0].y - 4);
      }
    }
    prev_touch = touching;

    const int use_audio_clk = (g_game.screen == OTPV_SCREEN_PLAY && !g_game.paused);
    g_game.held = map_buttons(prev_btn);
    g_game.voice_playing = audio_sfx_playing(SFX_VOICE_START) || audio_sfx_playing(SFX_ENTRY_START);
    game_update(&g_game, dt, audio_song_time_ms(), use_audio_clk, map_buttons(edge));
    play_menu_music();

    // SongEnd.Fade: the play screen's ending plays over the music, which fades linearly to 0
    // over the clip's duration (PlayScene.UpdateEnding).
    {
      float sf = 1.0f;
      if (g_game.screen == OTPV_SCREEN_PLAY && g_game.ending_active && g_game.ending_duration > 0.0f) {
        sf = 1.0f - g_game.ending_t / g_game.ending_duration;
        if (sf < 0.0f) sf = 0.0f;
      }
      audio_song_set_fade(sf);
    }

    const uint64_t prepare_us = sceKernelGetProcessTimeWide();
    game_prepare(&g_game);
    don_us += sceKernelGetProcessTimeWide() - prepare_us;
    gfx_vita_begin();
    game_render(&g_game);
    gfx_vita_end();
  }

  game_fini(&g_game);
  stage_shutdown();
  don3d_shutdown();
  gfx_vita_fini();
  audio_fini();
  sceKernelExitProcess(0);
  return 0;
}
