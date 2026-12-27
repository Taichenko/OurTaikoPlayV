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
#include "frames_vita.h"
#include "game.h"
#include "game_parts.h"
#include "gfx.h"
#include "keyboard_vita.h"
#include "lang.h"
#include "log_vita.h"
#include "online.h"
#include "pictures.h"
#include "skin.h"
#include "song_clock.h"
#include "song_measure.h"
#include "stage.h"
#include "stick.h"
#include "text.h"
#include "threads_vita.h"
#include "touch_panel.h"
#include "touch_vita.h"
#include "locks_vita.h"
#include "mixer.h"
#include "work.h"
#include "ui_font.h"
#include "don3d.h"

#define DATA_ROOT   "ux0:data/ourtaiko"
#define SONGS_DIR   "ux0:data/ourtaiko/songs"
#define SCORES_PATH "ux0:data/ourtaiko/scores.bin"
#define SETTINGS_PATH "ux0:data/ourtaiko/settings.txt"
#define OFFSETS_PATH "ux0:data/ourtaiko/chart_offsets.bin"

static OtpvGame g_game;

#ifdef OTPV_ROOMS
static volatile int g_resumed;
static int on_power(int id, int count, int what, void* user) {
  (void)id, (void)count, (void)user;
  if (what & (SCE_POWER_CB_APP_RESUME | SCE_POWER_CB_SYSTEM_RESUME)) g_resumed = 1;
  return 0;
}
// Whether the console slept, or the game was put aside, since the last time.
static int was_away(void) {
  sceKernelCheckCallback();
  const int resumed = g_resumed;
  g_resumed = 0;
  return resumed;
}
// Whoever waits in a room for the others presses nothing, and a console that falls asleep over that has left it.
static void stay_awake(uint64_t now_us) {
  static uint64_t next_us;
  const RoomScreen* const room = &g_game.room;
  const RemoteScreen* const remote = &g_game.remote.screen;
  const int joined = (room->now && room->now->status != MULTI_OUT) || (g_game.remote.on && remote->now && remote->now->status != REMOTE_OUT);
  if (!joined || now_us < next_us) return;
  next_us = now_us + 1000000;
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
}
#endif

static int on_game_action(void* user, OtpvActionType act, const char* ogg_path, double offset_ms,
                          OtpvSongEntry* song, int slot, int score, int crown, int rank) {
  (void)user;
  const char* const part = work_at("the sounds");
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
    case OTPV_ACT_SONG_AHEAD:
      audio_song_ahead(ogg_path);
      break;
    case OTPV_ACT_START_SONG:
      g_game.music_missing = !audio_song_load(ogg_path, offset_ms, score) && ogg_path && ogg_path[0];
      g_game.music_sec = audio_song_length();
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
    case OTPV_ACT_START_SONG_AT:
      audio_song_start_at(offset_ms);
      break;
    case OTPV_ACT_SEEK_SONG:
      log_line("practice starts at %d us of the chart, in measure %d%s, the music from %d us at %d tenths", (int)(g_game.practice.start_ms * 1000),
               g_game.practice.at.measure + 1, g_game.practice.has_start ? ", where a finger let go" : "", (int)(offset_ms * 1000), score);
      audio_song_seek(offset_ms, score / 10.0);
      break;
    case OTPV_ACT_SAVE_SCORE:
      songlib_save_score(SCORES_PATH, song, slot, score, crown, rank,
                         g_game.saved_counts);
      pictures_run(songlib_write_scores, NULL);
      break;
    case OTPV_ACT_TYPE_KEYWORD:
      if (g_game.login.open) {
        const int secret = g_game.login.typing == LOGIN_FIELD_PASSWORD;
        if (!keyboard_open(secret ? tr("密码") : tr("用户名"), ogg_path, secret ? KEYBOARD_PASSWORD : KEYBOARD_NAME)) game_typed(&g_game, NULL);
        break;
      }
      if (!keyboard_open(g_game.screen == OTPV_SCREEN_DAN_SELECT ? tr("输入段位代码") : tr("歌曲搜索"), ogg_path, KEYBOARD_TEXT)) game_typed(&g_game, NULL);
      break;
#ifdef OTPV_ROOMS
    case OTPV_ACT_TYPE_OVER: keyboard_close(); break;
#endif
    case OTPV_ACT_STOP_COUNT_LOOP:
      audio_stop_sfx(SFX_COUNT_LOOP);
      break;
    default:
      if (act >= OTPV_ACT_SFX_SKIP && act < OTPV_ACT_STOP_COUNT_LOOP)
        audio_play_sfx((OtSfxKind)(SFX_SKIP + (act - OTPV_ACT_SFX_SKIP)));
      break;
  }
  work_at(part);
  return 0;
}

// The OTPV_BTN_* held, the sticks' among them.
static uint32_t held_buttons(const SceCtrlData* pad) {
  static Stick left, right;
  const uint32_t down = pad->buttons;
  uint32_t out = stick_held(&left, 0, pad->lx, pad->ly) | stick_held(&right, 1, pad->rx, pad->ry);
  if (down & SCE_CTRL_LEFT)     out |= OTPV_BTN_LEFT;
  if (down & SCE_CTRL_RIGHT)    out |= OTPV_BTN_RIGHT;
  if (down & SCE_CTRL_UP)       out |= OTPV_BTN_UP;
  if (down & SCE_CTRL_DOWN)     out |= OTPV_BTN_DOWN;
  if (down & SCE_CTRL_CIRCLE)   out |= OTPV_BTN_CIRCLE;
  if (down & SCE_CTRL_CROSS)    out |= OTPV_BTN_CROSS;
  if (down & SCE_CTRL_SQUARE)   out |= OTPV_BTN_SQUARE;
  if (down & SCE_CTRL_TRIANGLE) out |= OTPV_BTN_TRI;
  if (down & SCE_CTRL_LTRIGGER) out |= OTPV_BTN_L;
  if (down & SCE_CTRL_RTRIGGER) out |= OTPV_BTN_R;
  if (down & SCE_CTRL_START)    out |= OTPV_BTN_START;
  if (down & SCE_CTRL_SELECT)   out |= OTPV_BTN_SELECT;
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
    else {
      const OtpvSongEntry* s = &g_game.songs[preview];
      audio_preview_play(g_game.preview_path, g_game.preview_start);
      // A song of the device is most likely the one played next; a server's may be here in part only.
      song_measure_ask(&(MeasureAsk){.path = g_game.preview_path, .song = s}, !s->server && g_game.settings.auto_offset);
    }
  }
  if (g_game.music != music) {
    music = g_game.music;
    audio_music_play(MUSIC[music]);
  }
}

// The accounts kept on the memory card are sealed for this console.
static void start_online(void) {
  stage_library_start(DATA_ROOT);
  SceKernelOpenPsId id;
  char secret[2 * sizeof id.id + 1];
  online_set_line(g_game.settings.server_line);
  memset(&id, 0, sizeof id);
  sceKernelGetOpenPsId(&id);
  for (int i = 0; i < (int)sizeof id.id; ++i) sceClibSnprintf(secret + 2 * i, 3, "%02x", (unsigned char)id.id[i]);
  if (!online_start(DATA_ROOT, "app0:/data/plate", "app0:/data/cacert.pem", secret)) log_line("online: the network library did not start");
}

// The front panel's fingers since the last frame. While the keyboard is up, or as it goes, they are not the game's.
static void read_touch(int ours, uint64_t now_us) {
  static TouchPanel panel;
  TouchSample samples[TOUCH_TAKEN];
  int sounded;
  const int count = touch_take(samples, now_us, &sounded);
  g_game.seats[0].pad_sounded = ours ? sounded : 0;
  touch_panel_read(&panel, &g_game, samples, count, ours);
}

// The touch drum sounds as the finger comes down, on the panel's thread, and not with the frame that judges it.
static int g_drum;  // game_drum_now
static int drum_struck(int x, int y) {
  const int sound = game_drum_sound(__atomic_load_n(&g_drum, __ATOMIC_RELAXED), x, y);
  return sound && audio_play_hit_now(sound == 2) ? sound : 0;
}

// What people saw a frame without, as it was not read yet: each picture once, and of the characters each screen's frames.
static void tell_late(void) {
  static unsigned told[256];
  static int count, texts, first_ms, screen = -1;
  const int unseen = game_still(&g_game) || g_game.screen == OTPV_SCREEN_TITLE;
  const int ms = (int)(g_game.screen == OTPV_SCREEN_RESULT ? g_game.res_ms : g_game.song_ms);
  skin_drawn(unseen, (int)g_game.screen, ms);
  for (const SkinLate* late; (late = skin_late());) {
    unsigned mark = 2166136261u;
    for (const char* c = late->rel; *c; ++c) mark = (mark ^ (unsigned char)*c) * 16777619u;
    int i = 0;
    while (i < count && told[i] != mark) ++i;
    if (i < count || count == (int)(sizeof told / sizeof *told)) continue;
    told[count++] = mark;
    log_line("a picture came late: %s, %d frames without it, screen %d at %d ms", late->rel, late->frames, late->screen, late->ms);
  }
  if (screen != (int)g_game.screen) {
    if (texts) log_line("characters came late on screen %d: %d frames without some, the first at %d ms", screen, texts, first_ms);
    texts = 0;
    screen = (int)g_game.screen;
  }
  if (game_unseen(&g_game)) return;  // the cover waits for them (scene_whole)
#ifdef OTPV_BENCH
  if (!unseen && text_missed()[0]) sceClibPrintf("OTPV_BENCH late on screen %d:%s\n", screen, text_missed());
#endif
  if (text_missing() && !unseen && !texts++) first_ms = ms;
}

int main(void) {
  // The console's usual clocks, also where something had set others.
  scePowerSetArmClockFrequency(333);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(111);
  scePowerSetGpuXbarClockFrequency(111);

  sceIoMkdir(DATA_ROOT, 0777);
  sceIoMkdir(SONGS_DIR, 0777);

  thread_be(160, CORE_GAME);
  log_open(DATA_ROOT);
  log_line("OurTaikoPlayV " OTPV_VERSION ", clocks %d/%d/%d/%d", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
           scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());

  lang_set_system(lang_of_console(keyboard_init()));
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  touch_start(drum_struck);
  skin_set_root("app0:/data/skin");
  expect_screen(OTPV_SCREEN_TITLE);
  gfx_vita_init();
  log_line("graphics are up");
  audio_init();
  audio_load_skin_sounds("app0:/data/sound");
  song_measure_start(OFFSETS_PATH, audio_measure_source());
  log_line("sound is up: every song and preview at %.3f of its file, menu music at %.3f, sounds at %.3f, whatever the song",
           (double)(MIX_MUSIC * MIX_SONG), (double)MIX_MUSIC, (double)MIX_EFFECTS);
  gfx_font_load(GFX_FONT_UI, "app0:/data/fonts/ui.ttf");
  gfx_font_load(GFX_FONT_TITLE, "app0:/data/fonts/title.ttf");
  gfx_font_load(GFX_FONT_ZH, "app0:/data/fonts/zh.ttf");
  ui_font_load_table("app0:/data/fonts/faces.bin");
  stage_set_root("app0:/data/stage");
  don3d_set_root("app0:/data/skin");
#ifdef OTPV_BENCH
  don3d_guest_wears(DATA_ROOT "/bench-don.txt");
#endif

  OtpvCallbacks cb = {on_game_action, NULL};
  text_start_thread();
  // The first frame comes now; the network, the songs and Entry behind the title page.
  game_init_title(&g_game, SONGS_DIR, SCORES_PATH, SETTINGS_PATH, cb, start_online);

#ifdef OTPV_ROOMS
  scePowerRegisterCallback(sceKernelCreateCallback("power", 0, on_power, NULL));
#endif
  bench_start(DATA_ROOT);
  uint32_t prev_btn = 0;
  uint64_t prev_us = sceKernelGetProcessTimeWide();
  uint64_t told_us = prev_us, handed_us = prev_us;
  uint64_t perf_t0 = prev_us;
  int perf_frames = 0;
  // CPU time of a frame's three parts: the game's rules, skinning and submitting the 3D Don, and
  // submitting everything else; and of the longest whole frame.
  uint64_t update_us = 0, don_us = 0, render_us = 0, worst_us = 0;

  for (;;) {
    SceCtrlData pad;
    uint32_t edge = 0;
    if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
      const uint32_t now = held_buttons(&pad);
      edge = now & ~prev_btn;
      prev_btn = now;
    }

    const uint64_t now_us = sceKernelGetProcessTimeWide();
    game_count_frame(&g_game, (float)(now_us - prev_us) / 1000000.0f);
    prev_us = now_us;
    // The game goes by the time that the frame is told, which is even where the clock is not; presses are judged by the
    // clock's own, as they are read now.
    const uint64_t told_before = told_us;
    told_us = frames_begin(now_us);
    float dt = (float)(told_us - told_before) / 1000000.0f;
    g_game.late_ms = (double)(int64_t)(now_us - told_us) / 1000.0;
    g_game.told_sec = (double)told_us / 1e6;
#ifdef OTPV_ROOMS
    g_game.suspended = was_away();
    stay_awake(now_us);
#endif

    // Frame budget probe, into log.txt (and an emulator's own) every 2 s. The heap is a block of 128 MB from the
    // start (VitaSDK's usual), so "free KB" does not show how full it is.
    ++perf_frames;
    if (now_us - perf_t0 >= 2000000ULL) {
      const double secs = (double)(now_us - perf_t0) / 1000000.0;
      SceKernelFreeMemorySizeInfo mem = {0};
      mem.size = (int)sizeof mem;
      sceKernelGetFreeMemorySize(&mem);
      const int fps10 = (int)((double)perf_frames * 10.0 / secs);
      const uint64_t n = (uint64_t)perf_frames;
      GfxVitaStats gfx;
      int starved, late, clipped;
      char clocks[80];
      gfx_vita_stats(&gfx);
      audio_stats(&starved, &late, &clipped);
      frames_clocks(clocks, sizeof clocks);
      const struct mallinfo heap = mallinfo();  // its `arena` is what the C library holds of its 128 MB
      // Plain integers: some printf implementations (and log viewers) handle %f poorly.
      log_line("fps %d.%d screen %d | us: update %d don %d render %d longest %d, for the GPU %d | draws %d of %d, corners %d, KB %d | "
               "textures %d of %d KB in %d, refused %d, lost %d | edges %d us, %d off | free KB %d, heap %d of %d | sound: starved %d late %d clipped %d | %s",
               fps10 / 10, fps10 % 10, (int)g_game.screen, (int)(update_us / n), (int)(don_us / n), (int)(render_us / n), (int)worst_us,
               (int)(gfx.gpu_wait_us / n), (int)(gfx.draws / n), (int)(gfx.calls / n), (int)(gfx.corners / n), gfx.ring_kb, gfx.texture_kb,
               gfx.texture_kb_of, gfx.texture_blocks, gfx.refused, gfx.lost, gfx.edge_us, gfx.edge_off, mem.size_user / 1024, (int)(heap.uordblks / 1024),
               (int)(heap.arena / 1024), starved, late, clipped, clocks);
      update_us = don_us = render_us = worst_us = 0;
      perf_t0 = now_us;
      perf_frames = 0;
    }
    const uint64_t input_us = sceKernelGetProcessTimeWide();
    if (dt > 0.05f) dt = 0.05f;
    if (bench_still()) dt = 0;

    // While the keyboard is up its buttons and touches are not the game's.
    const char* typed;
    const int typing = keyboard_up();
    if (keyboard_poll(&typed)) {
      game_typed(&g_game, typed);
      keyboard_forget();
    }
    read_touch(!typing && !keyboard_up(), now_us);
    if (keyboard_up()) edge = 0;
    edge |= bench_input(&g_game, &prev_btn);

    const int use_audio_clk = (g_game.screen == OTPV_SCREEN_PLAY && !g_game.paused && g_game.song_running);
    g_game.held = prev_btn;
    g_game.voice_playing = audio_sfx_playing(SFX_VOICE_START) || audio_sfx_playing(SFX_ENTRY_START);
    const uint64_t frame_us = sceKernelGetProcessTimeWide();
    work_frame();
    locks_frame();
    work_at("the music's clock");
    // SongClock.cs; it is told where the music is at the frame's time.
    static SongClock clock;
    static int clock_runs = 0;
    double song_ms = 0;
    const double rate = g_game.song_rate;
    if (!use_audio_clk) clock_runs = 0;
    else if (clock_runs) {
      // It runs on the console's time: the song's, by how fast practice plays it.
      const double heard = audio_song_time_ms() / rate - (double)(int64_t)(sceKernelGetProcessTimeWide() - told_us) / 1000.0;
      song_ms = 1000.0 * rate * song_clock_tick(&clock, (double)told_us / 1e6, heard / 1000.0);
    }
    g_game.music_over = audio_song_over();
    audio_set_volumes(g_game.settings.volume);
    audio_use_hit_sounds(g_game.seats[0].opt_neiro);
    game_update(&g_game, dt, song_ms, clock_runs, edge);
    touch_judged();
    const int drum = keyboard_up() ? 0 : game_drum_now(&g_game);
    if (g_drum && !drum) touch_tell();
    __atomic_store_n(&g_drum, drum, __ATOMIC_RELAXED);
    if (g_game.screen == OTPV_SCREEN_PLAY && g_game.song_running && !g_game.paused && !clock_runs) {
      // Until the music has begun half of the silence before it is there to meet it.
      const double pace = 1000.0 * g_game.song_rate;
      const double at = g_game.song_ms / pace + game_audio_offset_ms(&g_game) / 1000.0;
      const double silence = g_game.seats[0].chart.offset_ms / pace - at;
      song_clock_start(&clock, (double)told_us / 1e6, at, silence > 0 ? fmin(2.0, silence / 2.0) : 2.0);
      clock_runs = 1;
    }
    play_menu_music();
    song_measure_frame();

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
    work_at("the Don");
    game_prepare(&g_game);
    const uint64_t draw_us = sceKernelGetProcessTimeWide();
    work_at("the pictures");
    skin_frame();
    work_at("the characters");
    text_frame();
    work_at("the GPU's begin");
    gfx_vita_begin();
    if (!bench_draw()) game_render(&g_game);
    const uint64_t done_us = sceKernelGetProcessTimeWide();
    update_us += prepare_us - frame_us;
    don_us += draw_us - prepare_us;
    render_us += done_us - draw_us;
    if (done_us - frame_us > worst_us) worst_us = done_us - frame_us;
    const char* last_picture;
    const int pictures = skin_unexpected(&last_picture);
    static int long_frames;  // that many are told of
    if (done_us - frame_us > (game_still(&g_game) ? 100000 : 30000) && long_frames++ < 300)
      log_line("a long frame, screen %d%s: update %d ms, don %d, render %d; %d pictures not read ahead%s%s; %s", (int)g_game.screen,
               game_still(&g_game) ? ", behind the cover" : "", (int)((prepare_us - frame_us) / 1000), (int)((draw_us - prepare_us) / 1000),
               (int)((done_us - draw_us) / 1000), pictures, pictures ? ", such as " : "", pictures ? last_picture : "", frames_told());
#ifdef OTPV_BENCH
    if (pictures) sceClibPrintf("OTPV_BENCH unexpected %d on screen %d, %s\n", pictures, (int)g_game.screen, last_picture);
#endif
#ifdef OTPV_BENCH
    bench_slow((int)g_game.screen + 100 * game_unseen(&g_game), g_game.select_phase, (int)(prepare_us - frame_us), (int)(draw_us - prepare_us), (int)(done_us - draw_us));
#endif
    gfx_vita_end();
    bench_frame_done();
    tell_late();
    const int swap_us = gfx_vita_swap_us(), top_us = (int)(input_us - handed_us);
    handed_us = sceKernelGetProcessTimeWide();
    frames_done((int)g_game.screen, game_unseen(&g_game),
                (int[FRAME_PARTS]){top_us, (int)(frame_us - input_us), (int)(prepare_us - frame_us), (int)(draw_us - prepare_us),
                                   (int)(done_us - draw_us), (int)(handed_us - done_us) - swap_us, swap_us});
  }

  game_fini(&g_game);
  stage_shutdown();
  don3d_shutdown();
  text_free();
  gfx_vita_fini();
  song_measure_stop();
  audio_fini();
  sceKernelExitProcess(0);
  return 0;
}
