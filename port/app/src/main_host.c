// Host preview generator: renders Entry, Song Select, Play (mid-song!), and Result at 960x544.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "friends.h"
#include "game.h"
#include "gfx.h"
#include "keyscheme.h"
#include "lang.h"
#include "pictures.h"
#include "second_demo.h"
#include "skin.h"
#include "stage.h"
#include "text.h"
#include "ui_font.h"
#include "don3d.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern void gfx_soft_stats(const char* name);  // what the frame asks of the GPU

static int noop_action(void* user, OtpvActionType act, const char* ogg, double off,
                       OtpvSongEntry* song, int slot, int score, int crown, int rank) {
  (void)user; (void)act; (void)ogg; (void)off; (void)song;
  (void)slot; (void)score; (void)crown; (void)rank;
  return 0;
}

static void save_frame(const OtpvGame* g, const char* path) {
  game_prepare(g);
  for (int i = 0; i < 2; ++i) {  // texts settle where they are (text.c)
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    game_render(g);
  }
  if (getenv("OTPV_GFX_STATS")) gfx_soft_stats(strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
  if (gfx_soft_save_png(path)) printf("wrote %s\n", path);
  else fprintf(stderr, "failed to write %s\n", path);
}

static OtpvGame game;
static OtpvSeat* const p1 = &game.seats[0];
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
static void tap(int x, int y) {
  game_pointer(&game, OTPV_POINTER_DOWN, x, y);
  press(0);
  game_pointer(&game, OTPV_POINTER_UP, x, y);
  press(0);
}
static void shot(const char* name) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s", out_dir, name);
  save_frame(&game, path);
}

static int until(OtpvScreen screen) {
  for (int i = 0; i < 1200 && (game.screen != screen || game.cover || game.intro_curtain || !game.song_running); ++i) press(0);
  return game.screen == screen;
}

// PracticeMode with AUTO: a measure, a speed, an attempt that is stopped, its review, an option, and the
// switch to normal play and back.
static int practise(void) {
  game.practice_mode = game.entry_auto_mode = 1;
  run(5);
  shot("select_practice.png");
  press(OTPV_BTN_CIRCLE);
  run(60);
  press(OTPV_BTN_CIRCLE);
  run(30);
  press(OTPV_BTN_CIRCLE);
  if (!until(OTPV_SCREEN_PLAY) || !game.paused || !game.pause.open) return 0;
  run(30);
  shot("practice.png");
  const double first = game.song_ms;
  press(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 12; ++i) press(OTPV_BTN_R);
  run(20);
  if (game.practice.at.measure != 12 || game.song_ms <= first) return 0;
  shot("practice_measure.png");
  if (!game.pause.adjusting) return 0;  // its hints are other ones
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_DOWN);
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_LEFT);  // 0.7x
  if (game.practice.at.speed != 7) return 0;
  // The lane dragged by a finger: held, and let go between two notes.
  game_pointer(&game, OTPV_POINTER_DOWN, 1500, 380);
  for (int x = 1490; x >= 1277; x -= 10) game_pointer(&game, OTPV_POINTER_MOVE, x, 380), press(0);
  if (!game.practice.dragging) return 0;
  shot("practice_drag.png");
  game_pointer(&game, OTPV_POINTER_UP, 1280, 380);
  run(10);
  shot("practice_dragged.png");
  const double start = game.practice.at.target;
  if (game.practice.dragging || start != game.practice.start || start == game.practice.at.bars[game.practice.at.measure]) return 0;
  press(OTPV_BTN_START);
  run(60);
  if (game.paused || game.song_rate != 0.7) return 0;
  if (game.practice.start_ms != start) return 0;
  shot("practice_lead_in.png");
  run(60 * 6);
  shot("practice_play.png");
  press(OTPV_BTN_START);
  run(30);
  if (!game.paused || !game.practice.reviewed || !p1->good) return 0;
  shot("practice_review.png");
  for (int i = 0; i < 20; ++i) press(OTPV_BTN_DOWN);
  run(30);
  if (game.pause.focus != PAUSE_BACK) return 0;
  shot("practice_options.png");
  tap(200, 100);  // the header: nothing
  while (game.pause.focus != PAUSE_MODE) press(OTPV_BTN_UP);
  press(OTPV_BTN_CIRCLE);
  run(45);
  shot("practice_leave.png");
  if (!until(OTPV_SCREEN_PLAY) || game.practice_mode || game.paused) return 0;
  run(60 * 8);
  press(OTPV_BTN_START);
  run(30);
  shot("pause.png");
  const double left = game.song_ms;
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);
  run(45);
  if (!until(OTPV_SCREEN_PLAY) || !game.practice_mode || !game.paused || game.song_ms > left || game.song_ms < left - 5000) return 0;
  // By hand, on the touch drum: both thumbs, the right one after the left, in either layout.
  p1->auto_play = 0;
  press(OTPV_BTN_START);
  run(60 * 4);
  if (game.paused) return 0;
  if (!game_touch_drum(&game, 860, 980)) return 0;
  run(4);
  if (!(p1->flash_l_don > 0)) return 0;
  shot("play_drum_hit.png");
  game.settings.drum_pad_sides = 1;
  if (!game_touch_drum(&game, 1300, 700)) return 0;
  run(4);
  if (!(p1->flash_r_ka > 0)) return 0;
  shot("play_drum_sides_hit.png");
  game.settings.drum_pad_sides = 0;
  return 1;
}

// The cards of friends who came, over Entry and song select.
static int friends_come(void) {
  static const char* const NAMES[] = {"どんちゃん", "Katsu-chan", "一位名字特别特别特别特别特别长的好友", "Bachio"};  // FriendOnlineStack.png's
  press(OTPV_BTN_CIRCLE);
  run(120);
  for (int i = 0; i < 4; ++i) {
    PresenceNews news = {{0}, {0}, i == 0, {0}};
    snprintf(news.id, sizeof news.id, "%032d", i);
    snprintf(news.name, sizeof news.name, "%s", NAMES[i]);
    friends_came(&news);
    if (i == 0 || i == 2) run(30);
    if (i == 0) shot("friends_entry.png");
    if (i == 2) shot("friends_long.png");
  }
  run(30);
  shot("friends_stack.png");
  run(60 * 6);
  char name[192], line[192];
  return !friends_shown(0, name, line, sizeof name);
}

// The program from its start: the three pages, the line about what is being done, and Entry.
static int title_page(const char* songs_dir, OtpvCallbacks cb) {
  game_fini(&game);
  game_init_title(&game, songs_dir, NULL, NULL, cb, NULL);
  press(0);
  shot("title_poster.png");
  while (game.title.poster_ms < 250) press(0);
  shot("title_poster_fade.png");
  while (!game.title.ms) press(0);
  static const struct { double ms; const char* name; } SHOTS[] = {
      {2500, "title_card.png"}, {3600, "title_fade.png"}, {5500, "title_people.png"}, {8500, "title_license.png"}};
  for (int i = 0; i < 4; ++i) {
    while (game.screen == OTPV_SCREEN_TITLE && game.title.ms < SHOTS[i].ms) press(i ? OTPV_BTN_CIRCLE : 0);  // nothing skips it
    if (game.screen != OTPV_SCREEN_TITLE || game.cover) return 0;
    if (i == 3) snprintf(game.title.progress, sizeof game.title.progress, tr("正在加载歌曲列表 (1 / 1)：%s…"), "OurTaikoNET");  // here there is no network
    shot(SHOTS[i].name);
  }
  for (int i = 0; i < 300 && (game.screen == OTPV_SCREEN_TITLE || game.cover); ++i) press(0);
  shot("title_entry.png");
  if (!friends_come()) return 0;
  return game.screen == OTPV_SCREEN_ENTRY && game.title.left;
}

// OTPV_SECOND=ghost, =partner or =alone: the first song of a Songs folder with somebody on the second lane (second_demo.c), from
// Entry to the result, a picture each second. With OTPV_BELOW the player has the lower lane; with OTPV_DRUM the player
// strikes nothing and has the touch drum, whose size it is in percent and, below zero, in both corners.
static int second_lane(const char* who) {
  char name[64];
  while (game.cover) run(1);
  press(OTPV_BTN_CIRCLE);
  run(130);
  press(OTPV_BTN_CIRCLE);
  settle();
  run(40);
  for (int i = 0; i < 400 && wheel_focus(&game.wheel)->kind != WHEEL_SONG; ++i) {
    press(wheel_focus(&game.wheel)->kind == WHEEL_FOLDER ? OTPV_BTN_CIRCLE : OTPV_BTN_RIGHT);
    run(20);
  }
  run(60);
  press(OTPV_BTN_CIRCLE);
  run(60);
  for (int i = 0; i < 6 && p1->diff_focus < 3; ++i) press(OTPV_BTN_RIGHT);
  if (game.screen != OTPV_SCREEN_SELECT || p1->diff_focus != 3) return 30;
  p1->auto_play = !getenv("OTPV_DRUM");
  if (!p1->auto_play) {
    const int size = atoi(getenv("OTPV_DRUM"));
    game.settings.drum_pad = 1;
    game.settings.drum_pad_sides = size < 0;
    game.settings.drum_pad_size = abs(size);
    game.settings.judge_counter = 1;
  }
  p1->opt_speed = 10;
  if (strcmp(who, "alone")) second_demo(&game, !strcmp(who, "partner") ? SECOND_REMOTE : SECOND_GHOST, getenv("OTPV_BELOW") != NULL, 0);
  for (int i = 0; i < 6 && game.screen == OTPV_SCREEN_SELECT; ++i) {
    press(OTPV_BTN_CIRCLE);
    run(10);
  }
  for (int i = 0; i < 1200 && game.screen != OTPV_SCREEN_PLAY; ++i) {
    press(0);
    game_prepare(&game);  // which dresses the other Don
  }
  if (!until(OTPV_SCREEN_PLAY)) return 31;
  for (int at = 0; game.screen == OTPV_SCREEN_PLAY && at < 90000; at += 500) {
    while (game.screen == OTPV_SCREEN_PLAY && game.song_ms < at) {
      press(0);
      game_prepare(&game);
    }
    snprintf(name, sizeof name, "%s_%05d.png", who, at);
    shot(name);
  }
  settle();
  const OtpvSeat* const p2 = &game.seats[1];
  printf("theirs: score=%d good=%d ok=%d bad=%d rolls=%d max_combo=%d\n", p2->score, p2->good, p2->ok, p2->bad, p2->rolls, p2->max_combo);
  if (game.screen != OTPV_SCREEN_RESULT) return 32;
  if (strcmp(who, "ghost")) return 0;
  static const double AT[] = {1500, 3500, 6000, 9000, 14000};
  for (size_t i = 0; i < sizeof AT / sizeof *AT; ++i) {
    while (game.res_ms < AT[i]) press(0);
    snprintf(name, sizeof name, "boards_%05d.png", (int)AT[i]);
    shot(name);
  }
  press(OTPV_BTN_RIGHT);
  run(4);
  shot("boards_turning.png");
  run(30);
  shot("boards_timing.png");
  return game.seats[0].res_page && game.seats[1].res_page ? 0 : 33;
}

int main(int argc, char** argv) {
  if (argc > 1) out_dir = argv[1];
  const char* lang = getenv("OTPV_LANG");  // the pictures in "en" or "ja"; what is checked by a text is Chinese
  if (lang) lang_set_system(!strcmp(lang, "en") ? LANG_EN : !strcmp(lang, "ja") ? LANG_JA : LANG_ZH);
  const char* skin_dir = (argc > 2) ? argv[2] : "ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics";
  const char* font_dir = (argc > 3) ? argv[3] : "build/assets/fonts";
  skin_set_root(skin_dir);
  don3d_set_root(skin_dir);
  if (getenv("OTPV_DON") && don3d_guest_wears(getenv("OTPV_DON")) && (don3d_read(), don3d_ready()))  // there before anything is seen
    for (int i = 0; i < 2000 && (i < 10 || !don3d_dressed()); ++i) {
      don3d_prepare();
      usleep(1000);
    }
  stage_set_root(argc > 4 ? argv[4] : "ref/OurTaikoPlay/Assets/OurTaiko/Resources/Stage");
  if (getenv("OTPV_DATA")) stage_library_start(getenv("OTPV_DATA"));  // a player's Stage folder and the fetched files are in it
  char fpath[600];
  snprintf(fpath, sizeof fpath, "%s/ui.ttf", font_dir);
  gfx_font_load(GFX_FONT_UI, fpath);
  snprintf(fpath, sizeof fpath, "%s/title.ttf", font_dir);
  gfx_font_load(GFX_FONT_TITLE, fpath);
  snprintf(fpath, sizeof fpath, "%s/zh.ttf", font_dir);
  gfx_font_load(GFX_FONT_ZH, fpath);
  snprintf(fpath, sizeof fpath, "%s/faces.bin", font_dir);
  ui_font_load_table(fpath);
  char path[512];

  OtpvCallbacks cb = {noop_action, NULL};
  const char* songs_dir = (argc > 5) ? argv[5] : NULL;
  pictures_at_once();
  game_init(&game, songs_dir, NULL, NULL, cb);

  if (getenv("OTPV_SECOND")) return second_lane(getenv("OTPV_SECOND"));

  // 1) Entry: the credit rows, the join, the mode list
  press(OTPV_BTN_CIRCLE);
  if (game.entry_joined) return 12;  // not under the cover
  run(4);
  shot("credit_open.png");  // under the opening cover
  while (game.cover) run(1);
  run(20);
  shot("credit.png");
  {
    const double now = game.entry_ms;
    static const char* const FIREWORKS[4] = {"entry_firework0.png", "entry_firework0_wide.png", "entry_firework2.png", "entry_firework2_wide.png"};
    static const double AT[4] = {36, 62, 126, 152};  // of the backdrop's 360 frames
    for (int i = 0; i < 4; ++i) {
      game.entry_ms = AT[i] / 0.06;
      shot(FIREWORKS[i]);
    }
    game.entry_ms = now;
  }
  game.expired_at = game.entry_ms - 1000;
  shot("entry_expired.png");
  game.expired_at = -1;
  press(OTPV_BTN_CIRCLE);
  if (!game.entry_joined || game.screen != OTPV_SCREEN_ENTRY) return 12;
  press(OTPV_BTN_CROSS);
  if (game.entry_joined) return 13;
  run(10);
  press(OTPV_BTN_CIRCLE);
  run(9);
  shot("entry_join.png");
  press(OTPV_BTN_DOWN);
  if (game.entry_focus) return 11;  // the list is not up yet
  run(75);
  shot("entry_open.png");
  run(40);
  shot("entry.png");
  press(OTPV_BTN_DOWN);
  if (game.entry_focus != 1) return 11;
  run(12);
  shot("entry_slide.png");
  run(30);
  shot("entry_auto.png");
  press(OTPV_BTN_DOWN);
  if (game.entry_focus != 2) return 11;
  run(40);
  shot("entry_dan.png");
  press(OTPV_BTN_DOWN);
  run(40);
  shot("entry_practice.png");
  press(OTPV_BTN_DOWN);
  run(40);
  shot("entry_ghost.png");
  press(OTPV_BTN_DOWN);
  run(40);
  shot("entry_multi.png");
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_DOWN);  // the end of the list
  if (game.entry_focus != 6) return 11;
  run(40);
  shot("entry_settings.png");
  press(OTPV_BTN_CIRCLE);
  run(15);
#define EXPECT(what) if (!(what)) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 16
  EXPECT(game.overlay.open && game.overlay.zone == ZONE_RAIL);
  shot("settings_rail.png");
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);  // 演奏
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_LEFT);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_RIGHT);
  EXPECT(game.settings.audio_offset_ms == -3 && game.settings.auto_offset && game.settings.judge_offset_ms == 1);
  press(OTPV_BTN_UP);
  run(30);
  shot("settings_play.png");
  press(OTPV_BTN_CIRCLE);
  EXPECT(!game.settings.auto_offset);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);
  EXPECT(game.settings.judge_custom);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 5; ++i) press(OTPV_BTN_R);
  run(30);
  shot("settings_custom.png");
  EXPECT(game.settings.judge_ms[0] == 25);  // not before it is confirmed
  press(OTPV_BTN_CROSS);
  press(OTPV_BTN_UP);
  press(OTPV_BTN_LEFT);
  EXPECT(!game.settings.judge_custom && game.settings.judge_ms[0] == 25);
  for (int i = 0; i < 4; ++i) press(OTPV_BTN_DOWN);
  run(40);
  shot("settings_pad.png");
  press(OTPV_BTN_CROSS);
  static const char* const PAGE_SHOTS[] = {"settings_display.png", "settings_sound.png", "settings_accounts.png", "settings_personal.png",
                                           "settings_sidebar.png"};
  for (int i = 0; i < 5; ++i) {
    press(OTPV_BTN_DOWN);
    press(OTPV_BTN_CIRCLE);
    run(30);
    shot(PAGE_SHOTS[i]);  // a frame that fills the characters' sheet leaves some to the next
    shot(PAGE_SHOTS[i]);
    if (i == 0) {
      press(OTPV_BTN_CIRCLE);
      run(40);
      shot("settings_language.png");
      press(OTPV_BTN_CROSS);
      run(20);
    }
    if (i == 3) {
      for (int k = 0; k < 4; ++k) press(OTPV_BTN_DOWN);
      press(OTPV_BTN_CIRCLE);
      press(OTPV_BTN_DOWN);
      run(40);
      shot("settings_list.png");
      press(OTPV_BTN_CIRCLE);
      press(0);
      EXPECT(game.settings.neiro == 1 && p1->opt_neiro == 1);
      run(20);
      shot("settings_personal_low.png");
    }
    press(OTPV_BTN_CROSS);
  }
  for (int i = 0; i < 7; ++i) press(OTPV_BTN_UP);
  press(OTPV_BTN_CIRCLE);  // 按键
  run(30);
  shot("settings_keys.png");
  press(OTPV_BTN_CIRCLE);
  run(30);
  shot("settings_keys_sheet.png");
  press(OTPV_BTN_CIRCLE);
  shot("settings_capture.png");
  press(OTPV_BTN_SELECT);
  EXPECT(game.settings.keys[KEY_LEFT_DON] & OTPV_BTN_SELECT);
  press(OTPV_BTN_CROSS);
  press(OTPV_BTN_DOWN);
  run(30);
  shot("settings_scheme_rail.png");
  press(OTPV_BTN_CIRCLE);  // 操作类型, on these keys that are none of them
  EXPECT(game.overlay.row == SCHEME_CUSTOM);
  settings_set_key(&game.settings, KEY_LEFT_DON, OTPV_BTN_DOWN | OTPV_BTN_LS_DOWN | OTPV_BTN_SELECT);
  settings_set_key(&game.settings, KEY_RIGHT_KA, OTPV_BTN_R | OTPV_BTN_TRI | OTPV_BTN_RS_UP | OTPV_BTN_START);
  settings_set_key(&game.settings, KEY_RESTART, OTPV_BTN_RS_LEFT);  // which D to G need
  run(30);
  shot("settings_scheme_custom.png");
  while (game.overlay.row) press(OTPV_BTN_UP);
  for (int i = 0; i < SCHEMES; ++i) {
    static const char* const SCHEME_SHOTS[SCHEMES] = {
        "settings_scheme_a.png", "settings_scheme_b.png", "settings_scheme_c.png", "settings_scheme_d.png",
        "settings_scheme_e.png", "settings_scheme_f.png", "settings_scheme_g.png"};
    run(30);
    if (i == SCHEME_D) press(OTPV_BTN_CIRCLE);  // from here on it is the one in use
    run(30);
    shot(SCHEME_SHOTS[i]);
    press(OTPV_BTN_DOWN);
  }
  EXPECT(keyscheme_of(game.settings.keys) == SCHEME_D && !game.settings.keys[KEY_RESTART]);
  run(30);
  shot("settings_scheme_own.png");  // on one's own again
  // The keycaps: D's stick whole, one's own of many kinds, and more than there is room for in a line.
  press(OTPV_BTN_CROSS);
  press(OTPV_BTN_UP);
  press(OTPV_BTN_CIRCLE);
  settings_set_key(&game.settings, KEY_RIGHT_DON, OTPV_BTN_SQUARE | OTPV_BTN_LS_LEFT | OTPV_BTN_LS_UP | OTPV_BTN_RS_LEFT | OTPV_BTN_RS_DOWN);
  settings_set_key(&game.settings, KEY_LEFT_KA, OTPV_BTN_ALL & ~(0xF | 0xFF << 12 | OTPV_BTN_SQUARE | OTPV_BTN_R) | OTPV_BTN_RS_UP | OTPV_BTN_RS_RIGHT | OTPV_BTN_LS_DOWN | OTPV_BTN_LS_RIGHT);
  run(30);
  shot("settings_keys_many.png");
  settings_defaults(&game.settings);
  press(OTPV_BTN_CROSS);
  press(OTPV_BTN_CROSS);
  EXPECT(!game.overlay.open);
  run(20);  // it fades
  // The login panel as a player with two accounts sees it; the network stays out of this program.
  game.login.open = 1;
  game.login.account_count = 2;
  snprintf(game.login.accounts[0].nickname, 64, "太鼓玩家");
  snprintf(game.login.accounts[0].username, 64, "player_one");
  snprintf(game.login.accounts[1].nickname, 64, "Second");
  snprintf(game.login.accounts[1].username, 64, "second");
  game.login.cursor = LOGIN_ACCOUNTS;
  game.login.turned = LOGIN_ACCOUNTS;
  game.login.shown_sec = 1;
  for (int i = 0; i < 20; ++i) {  // the ring's Dons come one by one
    game_update(&game, 0, 0, 0, 0);
    game_prepare(&game);
  }
  shot("login.png");
  game.login.cursor = LOGIN_GUEST;
  game.login.turned = LOGIN_GUEST;
  shot("login_guest.png");
  game.login.cursor = LOGIN_ACCOUNTS + 1;
  game.login.turned = LOGIN_ACCOUNTS + 1;
  game.login.accounts[1].once = 1;
  game.login.discs = 1;
  shot("login_once.png");
  game.login.accounts[1].once = game.login.discs = 0;
  game.login.cursor = LOGIN_NEW;
  game.login.turned = LOGIN_NEW;
  shot("login_empty.png");
  snprintf(game.login.message, sizeof game.login.message, "%s", tr("授权已过期，请重新发起。"));
  shot("login_new.png");
  game.login.stage = LOGIN_WAITING;
  game.login.login.state = ONLINE_LOGIN_ASKING;
  shot("login_waiting.png");
  game.login.login.state = ONLINE_LOGIN_CODE;
  snprintf(game.login.login.user_code, sizeof game.login.login.user_code, "ABCD2345");
  snprintf(game.login.login.page, sizeof game.login.login.page, "https://sso.ourtaiko.org/game/authorize/?code=ABCD2345&lang=%s", lang ? lang : "zh-Hans");
  EXPECT(qr_encode(&game.login.qr, game.login.login.page));
  shot("login_code.png");
  game.login.stage = LOGIN_ASK_SAVE;
  game.login.save = 1;
  game.login.login.who = game.login.accounts[0];
  shot("login_save.png");
  game.login.stage = LOGIN_WORKING;
  game.login.cursor = LOGIN_ACCOUNTS;
  game.login.turned = LOGIN_ACCOUNTS;
  snprintf(game.login.login.message, sizeof game.login.login.message, tr("正在下载 %s 的 3D 咚酱… %s / %s MB"), "1P", "1.25", "3.40");
  shot("login_working.png");
  memset(&game.login, 0, sizeof game.login);
  tap(1844, 80);
  run(20);
  if (!game.page_card.open) return 11;
  shot("entry_page.png");
  press(OTPV_BTN_CIRCLE);
  run(20);
  if (game.page_card.visible) return 11;
  while (game.entry_focus) press(OTPV_BTN_UP);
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
  press(OTPV_BTN_R);  // it skips from rest
  run(2);
  shot("wheel_skip.png");
  run(20);
  if (game.wheel.focused == first) return 5;
  press(OTPV_BTN_L);
  if (game.wheel.focused != first) return 5;
  run(60);
  shot("select.png");

  // A search from this folder: the dialog, a keyword, its results, and back.
  {
    const int source = game.wheel.open[0], home = wheel_current_folder(&game.wheel);
    for (int guard = 0; guard < 400 && wheel_focus(&game.wheel)->kind != WHEEL_SEARCH; ++guard) press(OTPV_BTN_LEFT), run(8);
    if (wheel_focus(&game.wheel)->kind != WHEEL_SEARCH) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    run(40);
    shot("search_board.png");
    press(OTPV_BTN_CIRCLE);
    run(15);
    if (!game.search.open) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    press(OTPV_BTN_UP);  // it opens on the difficulty
    press(OTPV_BTN_CIRCLE);
    if (!game.search.typing) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    game_typed(&game, " ");
    game_typed(&game, NULL);
    press(OTPV_BTN_DOWN);
    for (int i = 0; i < 4; ++i) press(OTPV_BTN_RIGHT);
    if (game.search.query.difficulty != 4) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    shot("search.png");
    for (int guard = 0; guard < 8 && game.search.row != SEARCH_ROW_APPLY; ++guard) press(OTPV_BTN_DOWN);
    press(OTPV_BTN_CIRCLE);
    if (game.search.open || !game.searching || !game.found_count) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    run(60);
    shot("search_results.png");
    press(OTPV_BTN_CROSS);  // closes the source; the next one leaves the search
    run(40);
    shot("search_sources.png");
    press(OTPV_BTN_CIRCLE);
    run(40);
    // A finger drags the wheel a few rows, throws it, and stops it.
    const int from = game.wheel.focused;
    game_pointer(&game, OTPV_POINTER_DOWN, 960, 800);
    for (int i = 1; i <= 12; ++i) {
      game_pointer(&game, OTPV_POINTER_MOVE, 960, 800 - 40 * i);
      press(0);
      if (i == 6) shot("swipe.png");
    }
    game_pointer(&game, OTPV_POINTER_UP, 960, 320);
    run(120);
    if (wheel_swiping(&game.wheel) || (game.wheel.count > 3 && game.wheel.focused == from)) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 18;
    shot("swiped.png");
    for (int i = 0; i < 2 && game.searching; ++i) press(OTPV_BTN_CROSS), run(20);  // the source, then the results
    if (game.searching || wheel_focus(&game.wheel)->kind != WHEEL_SEARCH || game.wheel.open[0] != source) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    run(40);
    shot("search_left.png");
    if (wheel_current_folder(&game.wheel) != home && wheel_current_folder(&game.wheel) != source) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 17;
    for (int guard = 0; guard < 400 && (wheel_focus(&game.wheel)->kind != WHEEL_SONG); ++guard) {
      press(wheel_focus(&game.wheel)->kind == WHEEL_FOLDER ? OTPV_BTN_CIRCLE : OTPV_BTN_RIGHT);
      run(20);
    }
    run(60);
  }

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
  if (p1->diff_focus != -2) return 6;  // no course was decided on yet
  shot("select_back.png");
  press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_CIRCLE);
  if (!p1->option_open) return 6;
  run(22);
  press(OTPV_BTN_DOWN);
  press(OTPV_BTN_RIGHT);
  run(4);
  shot("option.png");
  for (int i = 0; i < 5; ++i) press(OTPV_BTN_DOWN);
  run(4);
  shot("option_last.png");
  for (int i = 0; i < 5; ++i) press(OTPV_BTN_UP);
  press(OTPV_BTN_LEFT);  // back to x1.0
  press(OTPV_BTN_CROSS);
  run(10);
  shot("option_closing.png");
  run(20);
  if (p1->option_open || p1->opt_speed != 10) return 6;
  for (int guard = 0; guard < 5 && p1->diff_focus < 3; ++guard) {
    const int before = p1->diff_focus;
    press(OTPV_BTN_RIGHT);
    if (p1->diff_focus == before) break;
  }
  run(5);
  shot("select_diff.png");
  {
    const double now = game.sel_ms;
    game.sel_ms = (double)(long)(now / 15000) * 15000 + 14000;  // the background's strip has run out and starts anew
    shot("select_late.png");
    game.sel_ms = now;
  }
  if (p1->diff_focus == 3) {
    press(OTPV_BTN_RIGHT);
    if (game.diff_ura_at >= 0) {
      run(20);
      shot("ura_change.png");
      run(75);
      shot("select_ura.png");
      press(OTPV_BTN_RIGHT);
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
  for (int i = 0; i < 60 && game.intro_curtain && game.intro_curtain_t < 0.25f; ++i) press(0);
  shot("curtain_open.png");
  for (int i = 0; i < 1400; ++i) {
    game_update(&game, 1.0f / 60.0f, 0.0, 0, 0);
    if (game.song_ms >= 20500.0 && p1->gogo_active) break;
  }
  {
    int pending = 0, vis = 0;
    for (int i = 0; i < p1->chart.note_count; ++i) {
      const OtpvNote* n = &p1->chart.notes[i];
      if (n->state == 0) ++pending;
      double x = 618.0 + n->scroll * (n->time_ms - game.song_ms) * n->bpm / 240000.0 * 1440.0;
      if (n->state == 0 && x > -240 && x < 2160) ++vis;
    }
    printf("dbg play: song_ms=%.1f notes=%d pending=%d visible=%d gogo=%d combo=%d score=%d good=%d ok=%d bad=%d\n",
           game.song_ms, p1->chart.note_count, pending, vis, p1->gogo_active,
           p1->combo, p1->score, p1->good, p1->ok, p1->bad);
  }
  snprintf(path, sizeof path, "%s/play.png", out_dir);
  save_frame(&game, path);
  static const struct { int sides, size; const char* name; } DRUMS[] = {
      {0, 50, "play_drum_50.png"}, {0, 150, "play_drum_150.png"}, {1, 50, "play_drum_sides_50.png"},
      {1, 100, "play_drum_sides.png"}, {1, 150, "play_drum_sides_150.png"}};
  p1->auto_play = 0;  // which has no drum
  for (int i = 0; i < (int)(sizeof DRUMS / sizeof *DRUMS); ++i) {
    game.settings.drum_pad_sides = DRUMS[i].sides;
    game.settings.drum_pad_size = DRUMS[i].size;
    shot(DRUMS[i].name);
  }
  game.settings.drum_pad_sides = 0;
  game.settings.drum_pad_size = 100;
  p1->auto_play = 1;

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
    shot("result_open.png");
    // The reveal, second by second (ResultSequence.cs): a full gauge fills at 4.17, the rows land from
    // 5.0, the score at 7.5, the rank at 9.17, the crown at 10.46 and the message at 11.71.
    static const struct { double at; const char* name; } SHOTS[] = {
        {0.25, "result_fade.png"},  {2.5, "result_gauge.png"},  {4.4, "result_full.png"},
        {6.05, "result_rows.png"},  {7.6, "result_score.png"},  {9.6, "result_rank.png"},
        {10.8, "result_crown.png"}, {11.78, "result_message.png"}, {14.0, "result.png"}};
    const double stopped = game.song_ms;
    static OtpvGame filling;
    for (int i = 0; i < (int)(sizeof SHOTS / sizeof *SHOTS); ++i) {
      for (int f = 0; f < 60 * 20 && game.end_timer < SHOTS[i].at; ++f) game_update(&game, 1.f / 60, 0, 0, 0);
      shot(SHOTS[i].name);
      if (i == 1) filling = game;
    }
    if (game.screen != OTPV_SCREEN_RESULT || game.song_ms != stopped || !p1->res_seq.message_done) return 9;
    press(OTPV_BTN_RIGHT);
    run(4);
    shot("result_turn.png");
    run(15);
    if (p1->res_page != 1) return 14;
    shot("result_detail.png");
    // A don while the gauge fills lands everything and stays; so does turning the page.
    const OtpvGame settled = game;
    game = filling;
    press(OTPV_BTN_CIRCLE);
    if (!p1->res_seq.message_done || game.cover || game.screen != OTPV_SCREEN_RESULT) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 15;
    run(60);
    shot("result_skip.png");
    // A play by hand that failed with a new best: its bubble, its plate and its timing page.
    game = settled;
    p1->auto_play = 0;
    p1->opt_speed = 20;
    p1->opt_display = 1;
    p1->res_clear = p1->res_crown = 0;
    p1->res_high_diff = 1234;
    p1->gauge = 2500;
    p1->res_success_at = game.res_fuji_at = -1;
    p1->res_page = 0;
    for (int i = 0; i < 200; ++i)
      p1->hit_offsets[i] = (float)((i * 37 % 61) + (i * 17 % 43) - 58);
    p1->hit_offset_count = 200;
    result_seq_begin(&p1->res_seq, 12, 0, 0, 1, 1);
    game.res_reveal_at = -1;
    for (int f = 0; f < 60 * 20 && !p1->res_seq.message_done; ++f) press(0);
    run(60);
    shot("result_failed.png");
    press(OTPV_BTN_RIGHT);
    run(15);
    double sum = 0;
    for (int i = 0; i < 200; ++i) sum += p1->hit_offsets[i];
    calibration_begin(&p1->calibration, &p1->played, 200, sum / 200);
    shot("result_timing.png");
    const int suggested = calibration_recommended(&p1->calibration, CALIBRATE_JUDGE);
    press(OTPV_BTN_SQUARE);
    if (!suggested || game.settings.judge_offset_ms != suggested) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 19;
    press(OTPV_BTN_SQUARE);  // once a play
    tap(272, 904);
    if (game.settings.judge_offset_ms != suggested || !game.settings.audio_offset_ms) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 19;
    shot("result_adjusted.png");
    settings_defaults(&game.settings);
    rating_open(&game.rating, game.songs[game.sel_song].title);
    static const char* const ANSWERS[] = {"rating_good.png", "rating_skip.png", "rating_bad.png"};
    for (int i = 0; i < 3; ++i) {
      shot(ANSWERS[i]);
      press(OTPV_BTN_RIGHT);
    }
    // A play that just cleared and a full combo, on both pages and with the question over the second.
    for (int crown = 1; crown <= 2; ++crown) {
      char name[40];
      game = settled;
      p1->res_crown = crown;
      p1->res_seq.full = 0;
      p1->good -= 20;
      p1->ok = crown == 1 ? 17 : 20;
      p1->bad = crown == 1 ? 3 : 0;
      press(OTPV_BTN_LEFT);
      run(15);
      snprintf(name, sizeof name, "result_%s.png", crown == 1 ? "clear" : "combo");
      shot(name);
      press(OTPV_BTN_RIGHT);
      run(15);
      if (p1->res_page != 1) return fprintf(stderr, "main_host.c:%d\n", __LINE__), 14;
      snprintf(name, sizeof name, "result_%s_detail.png", crown == 1 ? "clear" : "combo");
      shot(name);
      rating_open(&game.rating, game.songs[game.sel_song].title);
      snprintf(name, sizeof name, "result_%s_rating.png", crown == 1 ? "clear" : "combo");
      shot(name);
    }
    game = settled;
    press(OTPV_BTN_LEFT);
    run(15);
    if (p1->res_page != 0) return 14;
  } else fprintf(stderr, "Expected Result, got screen %d\n", game.screen);

  printf("songs=%d  final_screen=%d  score=%d  good=%d ok=%d bad=%d rolls=%d max_combo=%d\n",
         game.song_count, (int)game.screen, p1->score, p1->good, p1->ok, p1->bad,
         p1->rolls, p1->max_combo);

  if (finished) {
    press(OTPV_BTN_CIRCLE);
    settle();
    if (game.screen != OTPV_SCREEN_SELECT || game.select_phase != 1 ||
        wheel_focus(&game.wheel)->song != game.sel_song) return 10;
    run(60);
    shot("select_after.png");
    printf("Result -> wheel OK\n");
    if (!practise()) return 17;
    printf("practice OK\n");
    if (!title_page(songs_dir, cb)) return 20;
    printf("title -> Entry OK\n");
  }
  game_fini(&game);
  don3d_shutdown();
  stage_shutdown();
  skin_shutdown();
  return finished ? 0 : 8;
}
