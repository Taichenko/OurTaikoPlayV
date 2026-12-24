#include <psp2/touch.h>
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/openpsid.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/power.h>
#include <malloc.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "audio.h"
#include "bench_vita.h"
#include "game.h"
#include "game_parts.h"
#include "gfx.h"
#include "keyboard_vita.h"
#include "log_vita.h"
#include "online.h"
#include "skin.h"
#include "song_clock.h"
#include "stage.h"
#include "text.h"
#include "threads_vita.h"
#include "ui_font.h"
#include "don3d.h"

#define DATA_ROOT   "ux0:data/ourtaiko"
#define SONGS_DIR   "ux0:data/ourtaiko/songs"
#define SCORES_PATH "ux0:data/ourtaiko/scores.bin"
#define SETTINGS_PATH "ux0:data/ourtaiko/settings.txt"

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
      audio_song_load(ogg_path, offset_ms, score);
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
    case OTPV_ACT_SEEK_SONG:
      audio_song_seek(offset_ms, score / 10.0);
      break;
    case OTPV_ACT_SAVE_SCORE:
      songlib_save_score(SCORES_PATH, song, slot, score, crown, rank,
                         g_game.saved_counts);
      break;
    case OTPV_ACT_TYPE_KEYWORD:
      if (g_game.login.open) {
        const int secret = g_game.login.typing == LOGIN_FIELD_PASSWORD;
        if (!keyboard_open(secret ? "密码" : "用户名", ogg_path, secret ? KEYBOARD_PASSWORD : KEYBOARD_NAME)) game_typed(&g_game, NULL);
        break;
      }
      if (!keyboard_open(g_game.screen == OTPV_SCREEN_DAN_SELECT ? "输入段位代码" : "歌曲搜索", ogg_path, KEYBOARD_TEXT)) game_typed(&g_game, NULL);
      break;
    case OTPV_ACT_STOP_COUNT_LOOP:
      audio_stop_sfx(SFX_COUNT_LOOP);
      break;
    default:
      if (act >= OTPV_ACT_SFX_SKIP && act <= OTPV_ACT_SFX_VOICE_PRESENTED)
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
                                      "app0:/data/sound/result/bgm.ogg", "app0:/data/sound/dan_select/bgm.ogg",
                                      "app0:/data/sound/dan_result/bgm.ogg"};
  static int music = OTPV_MUSIC_NONE, preview = -1;
  audio_music_set_volume(g_game.music_muted ? 0.0f : 1.0f);
  if (g_game.preview_song != preview) {
    preview = g_game.preview_song;
    if (preview < 0) audio_preview_play(NULL, 0.0);
    else audio_preview_play(g_game.preview_path, g_game.preview_start);
  }
  if (g_game.music != music) {
    music = g_game.music;
    audio_music_play(MUSIC[music]);
  }
}

// The accounts kept on the memory card are sealed for this console.
static void start_online(void) {
  SceKernelOpenPsId id;
  char secret[2 * sizeof id.id + 1];
  online_set_line(g_game.settings.server_line);
  memset(&id, 0, sizeof id);
  sceKernelGetOpenPsId(&id);
  for (int i = 0; i < (int)sizeof id.id; ++i) sceClibSnprintf(secret + 2 * i, 3, "%02x", (unsigned char)id.id[i]);
  if (!online_start(DATA_ROOT, "app0:/data/plate", "app0:/data/cacert.pem", secret)) log_line("online: the network library did not start");
}

// The front panel's first finger. It reports 1920x1080; the design canvas sits 2 screen px lower.
static void read_touch(void) {
  static int down, id, x, y;
  static uint32_t held;  // the fingers on the panel, each a bit of its number, whether or not it is followed
  static uint32_t drums; // those of them the touch drum took
  SceTouchData touch;
  if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) <= 0) return;
  uint32_t now = 0;
  for (int i = 0; i < (int)touch.reportNum; ++i) {
    const uint32_t bit = 1u << (touch.report[i].id & 31);
    now |= bit;
    if (!(held & bit) && game_touch_drum(&g_game, touch.report[i].x, touch.report[i].y - 4)) drums |= bit;
  }
  held = now;
  drums &= now;
  const SceTouchReport* finger = NULL;
  for (int i = 0; i < (int)touch.reportNum && !finger; ++i)
    if (down ? touch.report[i].id == id : !(drums & 1u << (touch.report[i].id & 31))) finger = &touch.report[i];
  if (!finger) {
    if (down) game_pointer(&g_game, OTPV_POINTER_UP, x, y);
    down = 0;
    return;
  }
  const int moved = down && (finger->x != x || finger->y - 4 != y);
  id = finger->id;
  x = finger->x;
  y = finger->y - 4;
  if (!down) game_pointer(&g_game, OTPV_POINTER_DOWN, x, y);
  else if (moved) game_pointer(&g_game, OTPV_POINTER_MOVE, x, y);
  down = 1;
}

int main(void) {
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);
  scePowerSetGpuXbarClockFrequency(166);

  sceIoMkdir(DATA_ROOT, 0777);
  sceIoMkdir(SONGS_DIR, 0777);

  thread_be(160, CORE_GAME);
  log_open(DATA_ROOT);
  log_line("OurTaikoPlayV " OTPV_VERSION ", clocks %d/%d/%d/%d", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
           scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());

  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  skin_set_root("app0:/data/skin");
#ifdef OTPV_BENCH  // its scripts begin on Entry
  expect_screen(OTPV_SCREEN_ENTRY);
#else
  expect_screen(OTPV_SCREEN_TITLE);
#endif
  gfx_vita_init();
  log_line("graphics are up");
  audio_init();
  audio_load_skin_sounds("app0:/data/sound");
  log_line("sound is up");
  gfx_font_load(GFX_FONT_UI, "app0:/data/fonts/ui.ttf");
  gfx_font_load(GFX_FONT_TITLE, "app0:/data/fonts/title.ttf");
  gfx_font_load(GFX_FONT_ZH, "app0:/data/fonts/zh.ttf");
  ui_font_load_table("app0:/data/fonts/faces.bin");
  stage_set_root("app0:/data/stage");
  don3d_set_root("app0:/data/skin");

  OtpvCallbacks cb = {on_game_action, NULL};
  text_start_thread();
#ifdef OTPV_BENCH
  game_init(&g_game, SONGS_DIR, SCORES_PATH, SETTINGS_PATH, cb);
  log_line("the game is up: %d songs", g_game.song_count);
  start_online();
#else
  // The first frame comes now; the network, the songs and Entry behind the title page.
  game_init_title(&g_game, SONGS_DIR, SCORES_PATH, SETTINGS_PATH, cb, start_online);
#endif

  bench_start(DATA_ROOT);
  uint32_t prev_btn = 0;
  uint64_t prev_us = sceKernelGetProcessTimeWide();
  uint64_t perf_t0 = prev_us;
  int perf_frames = 0;
  // CPU time of a frame's three parts: the game's rules, skinning and submitting the 3D Don, and
  // submitting everything else; and of the longest whole frame.
  uint64_t update_us = 0, don_us = 0, render_us = 0, worst_us = 0;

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

    // Frame budget probe, into log.txt (and an emulator's own) every 2 s.
    ++perf_frames;
    if (now_us - perf_t0 >= 2000000ULL) {
      const double secs = (double)(now_us - perf_t0) / 1000000.0;
      SceKernelFreeMemorySizeInfo mem = {0};
      mem.size = (int)sizeof mem;
      sceKernelGetFreeMemorySize(&mem);
      const int fps10 = (int)((double)perf_frames * 10.0 / secs);
      const uint64_t n = (uint64_t)perf_frames;
      GfxVitaStats gfx;
      int starved, late;
      gfx_vita_stats(&gfx);
      audio_stats(&starved, &late);
      // Plain integers: some printf implementations (and log viewers) handle %f poorly.
      log_line("fps %d.%d screen %d | us: update %d don %d render %d longest %d, for the GPU %d | draws %d of %d, corners %d, KB %d | "
               "textures %d of %d KB in %d, refused %d, lost %d | free KB %d, heap %d | sound: starved %d late %d",
               fps10 / 10, fps10 % 10, (int)g_game.screen, (int)(update_us / n), (int)(don_us / n), (int)(render_us / n), (int)worst_us,
               (int)(gfx.gpu_wait_us / n), (int)(gfx.draws / n), (int)(gfx.calls / n), (int)(gfx.corners / n), gfx.ring_kb, gfx.texture_kb,
               gfx.texture_kb_of, gfx.texture_blocks, gfx.refused, gfx.lost, mem.size_user / 1024, (int)(mallinfo().uordblks / 1024), starved, late);
      update_us = don_us = render_us = worst_us = 0;
      perf_t0 = now_us;
      perf_frames = 0;
    }
    if (dt < 0.0f) dt = 0.0166667f;
    game_count_frame(&g_game, dt);
    if (dt > 0.05f) dt = 0.05f;
    if (bench_still()) dt = 0;

    // While the keyboard is up its buttons and touches are not the game's.
    const char* typed;
    if (keyboard_poll(&typed)) {
      game_typed(&g_game, typed);
      keyboard_forget();
    }
    else if (!keyboard_up()) read_touch();
    if (keyboard_up()) edge = 0;
    edge |= bench_input(&g_game, &prev_btn);

    const int use_audio_clk = (g_game.screen == OTPV_SCREEN_PLAY && !g_game.paused && g_game.song_running);
    g_game.held = map_buttons(prev_btn);
    g_game.voice_playing = audio_sfx_playing(SFX_VOICE_START) || audio_sfx_playing(SFX_ENTRY_START);
    const uint64_t frame_us = sceKernelGetProcessTimeWide();
    // SongClock.cs; it is told where the music was when the frame's time was taken.
    static SongClock clock;
    static int clock_runs = 0;
    double song_ms = 0;
    const double rate = g_game.song_rate;
    if (!use_audio_clk) clock_runs = 0;
    else if (clock_runs) {
      // It runs on the console's time: the song's, by how fast practice plays it.
      const double heard = audio_song_time_ms() / rate - (double)(sceKernelGetProcessTimeWide() - now_us) / 1000.0;
      song_ms = 1000.0 * rate * song_clock_tick(&clock, (double)now_us / 1e6, heard / 1000.0);
    }
    g_game.music_over = audio_song_over();
    audio_set_volumes(g_game.settings.volume);
    audio_use_hit_sounds(g_game.opt_neiro);
    game_update(&g_game, dt, song_ms, clock_runs, map_buttons(edge));
    if (g_game.screen == OTPV_SCREEN_PLAY && g_game.song_running && !g_game.paused && !clock_runs) {
      // Until the music has begun half of the silence before it is there to meet it.
      const double pace = 1000.0 * g_game.song_rate;
      const double at = g_game.song_ms / pace + g_game.played.audio_offset_ms / 1000.0;
      const double silence = g_game.chart.offset_ms / pace - at;
      song_clock_start(&clock, (double)now_us / 1e6, at, silence > 0 ? fmin(2.0, silence / 2.0) : 2.0);
      clock_runs = 1;
    }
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
    const uint64_t draw_us = sceKernelGetProcessTimeWide();
    skin_frame();
    text_frame();
    gfx_vita_begin();
    game_render(&g_game);
    const uint64_t done_us = sceKernelGetProcessTimeWide();
    update_us += prepare_us - frame_us;
    don_us += draw_us - prepare_us;
    render_us += done_us - draw_us;
    if (done_us - frame_us > worst_us) worst_us = done_us - frame_us;
    const char* last_picture;
    const int pictures = skin_unexpected(&last_picture);
    if (done_us - frame_us > 100000)
      log_line("a long frame, screen %d: update %d ms, don %d, render %d; %d pictures not read ahead%s%s", (int)g_game.screen,
               (int)((prepare_us - frame_us) / 1000), (int)((draw_us - prepare_us) / 1000), (int)((done_us - draw_us) / 1000),
               pictures, pictures ? ", such as " : "", pictures ? last_picture : "");
#ifdef OTPV_BENCH
    if (pictures) sceClibPrintf("OTPV_BENCH unexpected %d on screen %d, %s\n", pictures, (int)g_game.screen, last_picture);
#endif
#ifdef OTPV_BENCH
    bench_slow((int)g_game.screen, g_game.select_phase, (int)(prepare_us - frame_us), (int)(draw_us - prepare_us), (int)(done_us - draw_us));
#endif
    gfx_vita_end();
    bench_frame_done();
  }

  game_fini(&g_game);
  stage_shutdown();
  don3d_shutdown();
  text_free();
  gfx_vita_fini();
  audio_fini();
  sceKernelExitProcess(0);
  return 0;
}
