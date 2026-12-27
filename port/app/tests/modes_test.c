// The modes that are not announced (modes.h): what the star button and the codes do for every set of modes that can
// be entered, that it is there after a restart, and which boards Entry has. Arguments: a folder to write to, the
// staged skin, the fonts.
#include "../src/game.h"
#include "../src/modes.h"
static const int COMPILED[2] = {REMOTE_TWO_PLAYER_SCREEN, WORLD_MODE_SCREEN};
static int s_remote_screen = -1, s_world_screen = -1;
#undef REMOTE_TWO_PLAYER_SCREEN
#undef WORLD_MODE_SCREEN
#define REMOTE_TWO_PLAYER_SCREEN s_remote_screen
#define WORLD_MODE_SCREEN s_world_screen
#include "../src/modes.c"
#include "play_test.h"

static int s_dons, s_kas;
static int note_act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  s_dons += a == OTPV_ACT_SFX_OK;
  s_kas += a == OTPV_ACT_SFX_MOVE;
  return 0;
}
static char s_kept[600];

static void frames(int n) { while (n-- > 0) game_update(&g, 1.f / 60, 0, 0, 0); }
static void press(uint32_t b) { game_update(&g, 1.f / 60, 0, 0, b); frames(1); }
static void tap_at(int x, int y) {
  game_pointer(&g, OTPV_POINTER_DOWN, x, y);
  game_pointer(&g, OTPV_POINTER_UP, x, y);
}

// These bits of modes can be entered. The screens stand for those the modes will have.
static void can_enter(int modes) {
  s_remote_screen = modes & MODE_REMOTE_TWO_PLAYER ? OTPV_SCREEN_DAN_SELECT : -1;
  s_world_screen = modes & MODE_WORLD ? OTPV_SCREEN_SELECT : -1;
}
static int flags(const OtpvSettings* s) { return (s->remote_two_player ? 1 : 0) | (s->world_mode ? 2 : 0); }

static void start(void) {
  const OtpvCallbacks cb = {note_act, NULL};
  game_init(&g, s_dir, NULL, s_kept, cb);
  frames(120);
}
static void restart(void) {
  game_fini(&g);
  start();
}
// The card holds these flags when the game starts.
static void start_with(int on) {
  OtpvSettings s;
  settings_defaults(&s);
  s.remote_two_player = on & 1;
  s.world_mode = on >> 1;
  settings_save(&s, s_kept);
  start();
}
static int on_card(void) {
  OtpvSettings s;
  save_waiting(NULL);
  settings_load(&s, s_kept);
  return flags(&s);
}
static int boards_are(int modes) {
  int n = 0;
  const int want_boards[ENTRY_BOARDS] = {1, 1, 1, 1, 1, 1, modes & 1, modes >> 1, 1};
  for (int board = 0; board < ENTRY_BOARDS; ++board)
    if (want_boards[board] && (n >= g.entry_board_count || g.entry_boards[n++] != board)) return 0;
  return n == g.entry_board_count;
}
static void join(void) {
  if (!g.entry_joined) press(OTPV_BTN_CIRCLE);
  frames(120);
}

static void compiled(void) {
#ifdef OTPV_ROOMS
  want("remote two-player play has its screen", COMPILED[0], OTPV_SCREEN_REMOTE);
#else
  want("remote two-player play cannot be entered in this build", COMPILED[0], -1);
#endif
  want("world mode has none in any", COMPILED[1], -1);
}

static int s_star_x, s_star_y;
static void find_star(void) {
  for (s_star_y = 0; s_star_y < 300; s_star_y += 4)
    for (s_star_x = 1900; s_star_x > 1200; s_star_x -= 4)
      if (about_at(s_star_x, s_star_y, online_stars()) == ABOUT_STARS) return;
}

static void star(void) {
  char what[96];
  int right = 0, all = 0;
  for (int modes = 0; modes < 4; ++modes)
    for (int on = 0; on < 4; ++on, ++all) {
      can_enter(modes);
      start_with(on);
      s_dons = 0;
      int ok = boards_are(on & modes);
      tap_at(s_star_x, s_star_y);
      ok = ok && g.page_card.open && g.page_card.part == ABOUT_STARS && s_dons == 1 && !g.cover && !g.overlay.status[0];
      ok = ok && flags(&g.settings) == (on | modes) && on_card() == (on | modes);  // nothing is turned off
      ok = ok && boards_are(on & modes);                                         // not before the page is closed
      press(OTPV_BTN_CIRCLE);
      ok = ok && !g.page_card.open && (g.cover == 1) == ((on & modes) != modes);
      frames(240);
      ok = ok && !g.cover && g.screen == OTPV_SCREEN_ENTRY && !g.entry_joined && boards_are(modes);
      restart();
      ok = ok && flags(&g.settings) == (on | modes) && boards_are(modes);
      tap_at(s_star_x, s_star_y);  // again: only the page
      press(OTPV_BTN_CIRCLE);
      ok = ok && !g.cover && flags(&g.settings) == (on | modes);
      game_fini(&g);
      if (!ok) printf("the star button: modes %d, on %d\n", modes, on);
      right += ok;
    }
  snprintf(what, sizeof what, "the star button, of %d cases", all);
  want(what, right, all);
}

static const uint32_t UP = OTPV_BTN_UP, DOWN = OTPV_BTN_DOWN, LEFT = OTPV_BTN_LEFT, RIGHT = OTPV_BTN_RIGHT, A = OTPV_BTN_CIRCLE, B = OTPV_BTN_CROSS;
static void open_settings(void) {
  join();
  while (entry_focused(&g) != ENTRY_SETTINGS) { press(DOWN); frames(20); }
  press(A);
  frames(5);
}
static void enter_presses(const uint32_t* row, int n) { for (int i = 0; i < n; ++i) press(row[i]); }

static void codes(void) {
  const uint32_t CODE[2][12] = {{UP, UP, DOWN, DOWN, LEFT, RIGHT, LEFT, RIGHT, A, B, A, B},
                                {DOWN, DOWN, UP, UP, RIGHT, LEFT, RIGHT, LEFT, B, A, B, A}};
  int right = 0, all = 0;
  for (int modes = 0; modes < 4; ++modes)
    for (int on = 0; on < 4; ++on)
      for (int code = 0; code < 2; ++code, ++all) {
        const int bit = 1 << code, works = (modes & bit) != 0, after = works ? on ^ bit : on;
        can_enter(modes);
        start_with(on);
        open_settings();
        int ok = g.overlay.open && g.overlay.zone == ZONE_RAIL;
        enter_presses(CODE[code], 8);
        ok = ok && g.overlay.zone == ZONE_RAIL && flags(&g.settings) == on;
        s_dons = 0;
        if (works) {
          enter_presses(CODE[code] + 8, 3);
          ok = ok && g.overlay.open && g.overlay.zone == ZONE_RAIL && !s_dons && !g.overlay.status[0];
          press(CODE[code][11]);
          ok = ok && s_dons == 1 && !strcmp(g.overlay.status, tr(SAID[code][!(on & bit)]));
          ok = ok && flags(&g.settings) == after && on_card() == after && !g.cover;
          press(DOWN);
          ok = ok && !g.overlay.status[0];  // the next thing clears it
          press(B);
          ok = ok && !g.overlay.open && g.cover == 1;
        } else {  // ○ and × are only what they always are: into the page, or out of the settings
          press(CODE[code][8]);
          ok = ok && (code ? !g.overlay.open : g.overlay.zone == ZONE_ROWS) && !g.overlay.status[0];
          ok = ok && flags(&g.settings) == on && on_card() == on && !g.cover;
          while (g.overlay.open) press(B);
          ok = ok && !g.cover;
        }
        frames(240);
        ok = ok && !g.cover && boards_are(after & modes);
        restart();
        ok = ok && flags(&g.settings) == after && boards_are(after & modes);
        game_fini(&g);
        if (!ok) printf("code %d: modes %d, on %d\n", code, modes, on);
        right += ok;
      }
  want("the codes, of 32 cases", right, all);

  // SecretCode.Enter
  can_enter(3);
  start_with(0);
  open_settings();
  press(UP);
  enter_presses(CODE[0], 12);
  want("a third up at its beginning does not spoil it", flags(&g.settings), 1);
  enter_presses(CODE[0], 12);
  want("the same code turns it off", flags(&g.settings), 0);
  enter_presses(CODE[0], 8);
  press(B);
  want("a wrong letter is the code's too", g.overlay.open && !flags(&g.settings), 1);
  press(A);
  want("after it a letter is a button again", g.overlay.zone, ZONE_ROWS);
  press(B);
  enter_presses(CODE[1], 4);
  press(A);
  press(B);
  enter_presses(CODE[1] + 4, 4);
  press(B);
  want("the rows forget what was entered", !g.overlay.open && !flags(&g.settings), 1);
  want("closed as it was opened: the same Entry", g.cover, 0);
  frames(30);
  press(A);
  enter_presses(CODE[1], 8);
  game_update(&g, 1.f / 60, 0, 0, 0);
  g.overlay.open = 0;
  press(A);
  press(B);
  want("and so does opening them", !g.overlay.open && !flags(&g.settings), 1);
  frames(30);
  // held arrows go on through the sidebar, and are one press for the code
  press(A);
  g.held = UP;
  game_update(&g, 1.f / 60, 0, 0, UP);
  frames(60);
  g.held = 0;
  frames(2);
  enter_presses(CODE[0] + 1, 11);
  want("a held arrow is one press", flags(&g.settings), 1);
  // on and off again before they are closed: the boards are those there are
  enter_presses(CODE[0], 12);
  while (g.overlay.open) press(B);
  want("on and off again: the same Entry", g.cover, 0);
  game_fini(&g);
}

static void picture(const char* name) {
  extern void gfx_soft_clear(uint32_t color);
  extern int gfx_soft_save_png(const char* path);
  char path[600];
  gfx_soft_clear(0xFF000000);
  skin_frame();
  text_frame();
  game_render(&g);
  snprintf(path, sizeof path, "%s/%s", s_dir, name);
  gfx_soft_save_png(path);
}

static void boards(void) {
  can_enter(3);
  start_with(3);
  join();
  want("nine boards, the settings last", g.entry_board_count == 9 && g.entry_boards[8] == ENTRY_SETTINGS, 1);
  for (int i = 0; i < 10; ++i) { press(DOWN); frames(20); }
  want("the list ends at the settings", entry_focused(&g), ENTRY_SETTINGS);
  for (int i = 0; i < 2; ++i) { press(UP); frames(30); }
  want("remote two-player play before world mode", entry_focused(&g), ENTRY_REMOTE);
  picture("remote.png");
  float at[2];
  entry_board_at(&g, 7, at);
  tap_at(960 + (int)at[0], 535 + (int)at[1]);
  frames(30);
  want("a tap moves to world mode", entry_focused(&g), ENTRY_WORLD);
  picture("world.png");
  for (int i = ENTRY_REMOTE; i <= ENTRY_WORLD; ++i)
    for (int open = 0; open < 2; ++open) {
      char path[96];
      snprintf(path, sizeof path, "entry/mode_select/%s_board_%s.png", i == ENTRY_REMOTE ? "remote" : "world", open ? "open" : "closed");
      GfxTexture* t = skin_get(path);
      want(path, t ? gfx_texture_width(t) : 0, 580);
    }
  press(A);
  frames(60);
  want("world mode's board opens its screen", g.cover_to, s_world_screen);
  game_fini(&g);
  start();
  join();
  for (int i = 0; i < 6; ++i) { press(DOWN); frames(20); }
  press(A);
  frames(60);
  want("and the other its own", g.cover_to, s_remote_screen);
  want("neither practises nor lets AUTO play", g.practice_mode || p1->auto_play, 0);
  game_fini(&g);
}

// Play together online: a board like the others, between the recordings' and remote two-player play's (Entry.unity).
static void rooms(void) {
  static const char* const BOARD[] = {"multi/entry_board_closed.png", "multi/entry_board_open.png"};
  can_enter(1);
  start_with(1);
  join();
  for (int i = 0; i < 5; ++i) { press(DOWN); frames(20); }
  frames(30);
  want("after the recordings'", entry_focused(&g) == ENTRY_MULTI && g.entry_boards[4] == ENTRY_GHOST && g.entry_boards[6] == ENTRY_REMOTE, 1);
  for (int i = 0; i < 2; ++i) want(BOARD[i], skin_get(BOARD[i]) ? gfx_texture_width(skin_get(BOARD[i])) : 0, 580);
  picture("multi.png");
  press(A);
  frames(240);
  want("its board opens the rooms", !g.cover && g.screen == OTPV_SCREEN_ROOM && g.room.up && g.room.view == ROOM_VIEW_MENU, 1);
  want("neither practises nor lets AUTO play", g.practice_mode || p1->auto_play, 0);
  want("Entry's pictures are gone", skin_cached("multi/entry_board"), 0);
  press(A);  // nobody is signed in here
  want("a guest is asked to sign in", g.login.open, 1);
  while (g.login.open) { press(B); frames(30); }
  want("and stays at the menu without", g.screen == OTPV_SCREEN_ROOM && g.room.view == ROOM_VIEW_MENU && g.room.message[0], 1);
  press(B);
  frames(240);
  want("back to Entry", !g.cover && g.screen == OTPV_SCREEN_ENTRY && !g.entry_joined, 1);
  game_fini(&g);
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  s_dir = argv[1];
  snprintf(s_kept, sizeof s_kept, "%s/settings.txt", s_dir);
  skin_set_root(argv[2]);
  char path[600];
  static const char* const FONTS[] = {"ui.ttf", "title.ttf", "zh.ttf"};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s", argv[3], FONTS[i]);
    gfx_font_load(i ? (i == 1 ? GFX_FONT_TITLE : GFX_FONT_ZH) : GFX_FONT_UI, path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[3]);
  ui_font_load_table(path);
  pictures_at_once();
  find_star();
  compiled();
  star();
  codes();
  boards();
  rooms();
  text_free();
  skin_shutdown();
  printf(s_fail ? "modes: FAILED\n" : "modes: ok\n");
  return s_fail;
}
