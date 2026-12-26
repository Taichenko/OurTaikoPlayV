// Song select's buttons: L and R skip boards (SongSelectManager.Ka, SkipBoards), once a press, the sticks are the
// directional buttons, and what the hints along the bottom say of every button.
//   select_test <empty folder>
#include "play_test.h"

static int s_skips, s_moves, s_dons, s_flips;
static int note_act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  s_skips += a == OTPV_ACT_SFX_SKIP;
  s_moves += a == OTPV_ACT_SFX_MOVE;
  s_dons += a == OTPV_ACT_SFX_OK;
  s_flips += a == OTPV_ACT_SFX_URA_SWITCH;
  return 0;
}
static void frames(int n) { while (n-- > 0) game_update(&g, 1.f / 60, 0, 0, 0); }
static void press(uint32_t b) { game_update(&g, 1.f / 60, 0, 0, b); }
// Pressed in the first of `n` frames, down in all of them.
static void hold(uint32_t b, int n) {
  g.held = b;
  press(b);
  frames(n - 1);
}
static void let_go(void) { g.held = 0; frames(30); }
static int steps(int from) {  // from there to the focus, the short way round
  int d = g.wheel.focused - from;
  if (d > g.wheel.count / 2) d -= g.wheel.count;
  if (d < -g.wheel.count / 2) d += g.wheel.count;
  return d;
}
static void finger(int x, int y, int to_x, int to_y) {  // down at one place, off at the other
  game_pointer(&g, OTPV_POINTER_DOWN, x, y);
  game_pointer(&g, OTPV_POINTER_MOVE, to_x, to_y);
  game_pointer(&g, OTPV_POINTER_UP, to_x, to_y);
}
static void forget(void) { s_skips = s_moves = s_dons = s_flips = 0; }

static void open_select(void) {
  const OtpvCallbacks cb = {note_act, NULL};
  char path[600];
  for (int i = 0; i < 40; ++i) {
    snprintf(path, sizeof path, "%s/song%02d.tja", s_dir, i);
    FILE* f = fopen(path, "wb");
    if (!f) { printf("cannot write %s\n", path); exit(2); }
    fprintf(f, "TITLE:Song %02d\nBPM:120\nCOURSE:Easy\nLEVEL:1\n#START\n1,\n#END\nCOURSE:Oni\nLEVEL:8\n#START\n1,\n#END\nCOURSE:Edit\nLEVEL:9\n#START\n1,\n#END\n", i);
    fclose(f);
  }
  game_init(&g, s_dir, NULL, NULL, cb);
  g.cover = 0;
  g.screen = OTPV_SCREEN_SELECT;
  enter_select(&g, -1);
  press(OTPV_BTN_CIRCLE);
  frames(60);
}
static void to_kind(int kind) {
  for (int i = 0; i < g.wheel.count && wheel_focus(&g.wheel)->kind != kind; ++i) { press(OTPV_BTN_RIGHT); frames(10); }
  frames(30);
}

static void skipping(void) {
  want("a wheel of many boards", g.wheel.count > 40, 1);
  int from = g.wheel.focused;
  forget();
  press(OTPV_BTN_R);
  want("R from rest: seven on", steps(from), 7);
  want("with the skip's sound", s_skips, 1);
  want("and no other", s_moves + s_dons, 0);
  want("the wheel slides there", wheel_scrolling(&g.wheel, g.sel_ms), 1);
  frames(60);
  want("once a press", steps(from), 7);
  press(OTPV_BTN_L);
  want("L: seven back", steps(from), 0);
  press(OTPV_BTN_L);
  want("again, while it slides", steps(from), -7);
  frames(30);
  press(OTPV_BTN_L | OTPV_BTN_R);
  want("both at once: L", steps(from), -14);
  frames(30);

  from = g.wheel.focused;
  forget();
  press(OTPV_BTN_DOWN);
  want("the directional buttons: one", steps(from), 1);
  frames(30);
  press(OTPV_BTN_LEFT);
  want("and one back", steps(from), 0);
  want("with the ka", s_moves == 2 && !s_skips, 1);
  frames(30);

  // All the way round, and back.
  from = g.wheel.focused;
  for (int i = 0; i < g.wheel.count; ++i) press(OTPV_BTN_R);
  want("round the wheel to where it began", g.wheel.focused, from);
  frames(30);
}

// Held down they are the one press they began with.
static void holding(void) {
  static const uint32_t BUTTONS[2] = {OTPV_BTN_L, OTPV_BTN_R};
  for (int k = 0; k < 2; ++k) {
    const int from = g.wheel.focused, by = k ? 7 : -7;
    forget();
    hold(BUTTONS[k], 240);
    want("held for four seconds: one skip", s_skips == 1 && steps(from) == by, 1);
    let_go();
    want("none as it is let go", s_skips, 1);
    press(BUTTONS[k]);
    want("pressed again: another", s_skips == 2 && steps(from) == 2 * by, 1);
    frames(30);
  }
  // Held while × leaves the folder, it is as over.
  want("in a folder", g.wheel.open_count, 1);
  hold(OTPV_BTN_L, 30);
  forget();
  g.held = OTPV_BTN_L | OTPV_BTN_CROSS;
  press(OTPV_BTN_CROSS);
  want("× closes it", g.wheel.open_count, 0);
  const int at = g.wheel.focused;
  g.held = OTPV_BTN_L;
  frames(90);
  want("and the held L skips nothing", s_skips == 0 && g.wheel.focused == at, 1);
  let_go();
  press(OTPV_BTN_CIRCLE);
  frames(60);
  want("open once more", g.wheel.open_count, 1);
}

// How far a direction held for a second goes, from where nothing is pressed.
static int held_for_a_second(uint32_t b) {
  const int from = g.wheel.focused;
  hold(b, 60);
  let_go();
  return steps(from);
}

// Either stick is the directional buttons.
static void sticks(void) {
  static const uint32_t ON[4] = {OTPV_BTN_LS_RIGHT, OTPV_BTN_LS_DOWN, OTPV_BTN_RS_RIGHT, OTPV_BTN_RS_DOWN},
                        BACK[4] = {OTPV_BTN_LS_LEFT, OTPV_BTN_LS_UP, OTPV_BTN_RS_LEFT, OTPV_BTN_RS_UP};
  int from = g.wheel.focused;
  for (int i = 0; i < 4; ++i) {
    forget();
    hold(ON[i], 5);
    let_go();
    want("a push goes one on, with the ka", steps(from) == 1 && s_moves == 1 && !s_skips, 1);
    hold(BACK[i], 5);
    let_go();
    want("and the other way one back", steps(from), 0);
  }
  const int pad = held_for_a_second(OTPV_BTN_RIGHT);
  want("a button held goes on", pad >= 4, 1);
  want("the left stick as far", held_for_a_second(OTPV_BTN_LS_RIGHT), pad);
  want("the right one too", held_for_a_second(OTPV_BTN_RS_DOWN), pad);
  want("both no further", held_for_a_second(OTPV_BTN_LS_RIGHT | OTPV_BTN_RS_RIGHT), pad);
  want("nor one with the button", held_for_a_second(OTPV_BTN_LS_RIGHT | OTPV_BTN_RIGHT), pad);
  want("and back", held_for_a_second(OTPV_BTN_LS_LEFT), -pad);

  // Over before the cover was gone: nothing until it has been to the middle.
  static const uint32_t OVER[2] = {OTPV_BTN_LS_RIGHT, OTPV_BTN_RIGHT};
  for (int i = 0; i < 2; ++i) {
    g.held = OVER[i];
    g.cover = 1;
    g.cover_t = 0;
    g.cover_to = OTPV_SCREEN_SELECT;
    frames(1);
    g.cover = 0;
    from = g.wheel.focused;
    frames(60);
    want("held since before the cover opened: nothing", steps(from), 0);
    if (!i) {
      g.held = OTPV_BTN_LS_DOWN;
      press(OTPV_BTN_LS_DOWN);
      frames(60);
      want("nor over to another side", steps(from), 0);
    }
    let_go();
    hold(OVER[i], 5);
    let_go();
    want("let go, and once more: one", steps(from), 1);
  }

  // The course panel and the options.
  to_kind(WHEEL_SONG);
  press(OTPV_BTN_CIRCLE);
  frames(90);
  want("on the course panel", g.select_phase == 2 && p1->diff_focus == -2, 1);
  hold(OTPV_BTN_RS_RIGHT, 60);
  let_go();
  want("a push goes one on, held or not", p1->diff_focus, -1);
  press(OTPV_BTN_CIRCLE);
  frames(30);
  const int speed = p1->opt_speed;
  press(OTPV_BTN_LS_DOWN);
  press(OTPV_BTN_LS_RIGHT);
  want("in the options: a row, and its value", p1->option_open && p1->option_row == 1 && p1->opt_speed == speed + 1, 1);
  press(OTPV_BTN_RS_LEFT);
  want("and back", p1->opt_speed, speed);
  press(OTPV_BTN_CROSS);
  frames(30);
  press(OTPV_BTN_LS_LEFT);
  want("the courses again", p1->diff_focus, -2);
  press(OTPV_BTN_CROSS);
  frames(60);
  want("and the wheel", g.select_phase, 1);
}

// The boards go on under the hints; a tap there is on the hints.
static void under_the_hints(void) {
  want("the strip's edge", !hints_bar_covers(1009) && hints_bar_covers(1010), 1);
  // A board that is not chosen and shows a little of itself above that edge.
  const WheelBoard* b = NULL;
  for (int tries = 0; tries < 20 && !b; ++tries) {
    for (int k = 0; k < g.wheel.near_count; ++k) {
      const WheelBoard* c = &g.wheel.boards[g.wheel.near_rows[k]];
      if (g.wheel.near_rows[k] != g.wheel.focused && c->y - 64 < 1003 && c->y + 64 > 1020) b = c;
    }
    if (!b) press(OTPV_BTN_RIGHT), frames(30);
  }
  want("a board half under it", b != NULL, 1);
  if (!b) return;
  const int x = (int)b->x, from = g.wheel.focused;
  finger(x, 1020, x, 1020);
  want("a tap on the hints is not on it", g.wheel.focused, from);
  finger(x, 1012, x, 1003);
  want("nor one that comes from there", g.wheel.focused, from);
  finger(x, 1003, x, 1012);
  want("nor one that ends there", g.wheel.focused, from);
  finger(x, 1003, x, 1003);
  want("one above them is", g.wheel.focused != from, 1);
  frames(60);
  const int now = g.wheel.focused;
  game_pointer(&g, OTPV_POINTER_DOWN, x, 1050);
  for (int y = 1040; y >= 600; y -= 10) { game_pointer(&g, OTPV_POINTER_MOVE, x, y); frames(1); }
  want("a finger from there turns the wheel", g.wheel.focused != now, 1);
  frames(20);
  game_pointer(&g, OTPV_POINTER_UP, x, 600);
  frames(90);

  // PlayOptions' panel stands over them.
  to_kind(WHEEL_SONG);
  press(OTPV_BTN_CIRCLE);
  frames(90);
  press(OTPV_BTN_R);
  press(OTPV_BTN_CIRCLE);
  frames(30);
  want("the options", p1->option_open, 1);
  finger(100, 1020, 100, 1020);
  want("their last row lies there and takes taps", p1->option_row, 6);
  press(OTPV_BTN_CROSS);
  frames(30);
  press(OTPV_BTN_CROSS);
  frames(60);
  want("back at the wheel", g.select_phase, 1);
}

// The column Oni and Ura share: one press of right flips it, for a second and a half.
static void flipping(void) {
  to_kind(WHEEL_SONG);
  press(OTPV_BTN_CIRCLE);
  frames(90);
  for (int i = 0; i < 6 && p1->diff_focus != 3; ++i) press(OTPV_BTN_RIGHT);
  forget();
  frames(10);
  want("coming to Oni does not flip it", p1->diff_focus == 3 && !p1->diff_ura && !s_flips, 1);
  press(OTPV_BTN_RIGHT);
  want("one press more does", p1->diff_focus == 4 && p1->diff_ura && s_flips == 1, 1);
  want("and it is seen at once", g.diff_ura_frame, 0);
  press(OTPV_BTN_RIGHT);
  frames(10);
  press(OTPV_BTN_RIGHT);
  want("a hasty press does not turn it back", p1->diff_ura && s_flips == 1, 1);
  int last = g.diff_ura_frame, whole = 1;
  for (int i = 0; i < 200; ++i) {
    frames(1);
    if (g.diff_ura_at < 0) break;
    whole &= g.diff_ura_frame - last <= 1 && g.diff_ura_frame >= last;
    last = g.diff_ura_frame;
  }
  want("every picture of it is shown", whole && last == 89, 1);
  want("then it is over", g.diff_ura_frame, -1);
  g.held = OTPV_BTN_RIGHT;
  press(OTPV_BTN_RIGHT);
  frames(200);
  want("held down it flips once", !p1->diff_ura && p1->diff_focus == 3 && s_flips == 2, 1);
  let_go();
  press(OTPV_BTN_RIGHT);
  frames(40);  // the card has changed
  press(OTPV_BTN_RIGHT);
  want("it can be turned back on its way", !p1->diff_ura && s_flips == 4 && g.diff_ura_frame == 0, 1);
  frames(5);
  press(OTPV_BTN_CROSS);
  frames(60);
  want("leaving in the middle of it", g.select_phase == 1, 1);
  press(OTPV_BTN_CIRCLE);
  want("ends it", g.diff_ura_at < 0 && g.diff_ura_frame < 0, 1);
  frames(60);
  press(OTPV_BTN_CROSS);
  frames(60);
}

static void elsewhere(void) {
  Hint h[HINTS_MAX];
  // R is down as the courses open and is still down as they close.
  to_kind(WHEEL_SONG);
  const int from = g.wheel.focused;
  press(OTPV_BTN_CIRCLE);
  forget();
  g.held = OTPV_BTN_R;
  press(OTPV_BTN_R);
  frames(90);
  want("nothing while the panel fades in", s_skips + s_moves, 0);
  g.held = 0;
  press(OTPV_BTN_R);
  want("on the course panel R goes one on", p1->diff_focus, -1);
  press(OTPV_BTN_L);
  want("and L one back", p1->diff_focus, -2);
  want("with the ka", s_moves == 2 && !s_skips, 1);
  want("Back is what a don does there", hints_courses(&g, h) == 4 && !strcmp(h[1].text, "返回"), 1);
  press(OTPV_BTN_R);
  want("then the options", !strcmp((hints_courses(&g, h), h[1].text), "选项"), 1);
  press(OTPV_BTN_CIRCLE);
  want("the options open", p1->option_open, 1);
  frames(30);
  press(OTPV_BTN_DOWN);
  forget();
  const int speed = p1->opt_speed;
  press(OTPV_BTN_R);
  want("in the options R changes a value", p1->opt_speed, speed + 1);
  press(OTPV_BTN_L);
  want("and L takes it back", p1->opt_speed, speed);
  want("without skipping", !s_skips && g.wheel.focused == from, 1);
  want("four buttons in the options", hints_courses(&g, h) == 4 && h[0].icon == HINT_UP_DOWN && h[1].icon == HINT_LEFT_RIGHT, 1);
  for (int i = 0; i < 4; ++i) press(OTPV_BTN_DOWN);
  want("the greyed row: none for its value", hints_courses(&g, h) == 3 && h[1].icon == HINT_CIRCLE, 1);
  press(OTPV_BTN_DOWN);
  want("the last row: a don is done with them", !strcmp((hints_courses(&g, h), h[2].text), "完成"), 1);
  g.held = OTPV_BTN_L;
  press(OTPV_BTN_CROSS);
  frames(30);
  want("closed", p1->option_open, 0);
  press(OTPV_BTN_CROSS);
  want("back to the wheel", g.select_phase, 1);
  forget();
  frames(60);
  want("which an L held since before does not turn", s_skips == 0 && g.wheel.focused == from, 1);
  let_go();

  // Ura beside Oni: the tenth press on the last column turns it.
  press(OTPV_BTN_CIRCLE);
  frames(90);
  want("four on the first columns", hints_courses(&g, h), 4);
  for (int i = 0; i < 3; ++i) press(OTPV_BTN_RIGHT);
  want("Oni", p1->diff_focus, 3);
  want("and how to come to Ura", hints_courses(&g, h) == 5 && h[3].icon == HINT_RIGHT, 1);
  press(OTPV_BTN_CIRCLE);
  want("decided: nothing more", hints_courses(&g, h), 0);
  g.select_phase = 2;
  press(OTPV_BTN_CROSS);
  frames(60);

  // A random draw is not disturbed.
  to_kind(WHEEL_RANDOM);
  want("a random board", !strcmp((hints_wheel(&g, h), h[2].text), "随机"), 1);
  press(OTPV_BTN_CIRCLE);
  const int drawn = g.wheel.focused;
  want("no hints while it draws", g.select_drawing && !hints_wheel(&g, h), 1);
  press(OTPV_BTN_R);
  want("R changes nothing", g.wheel.focused, drawn);
  frames(120);
  want("its courses open", g.select_phase, 2);
  press(OTPV_BTN_CROSS);
  frames(60);

  // Under the cover, and in the search dialog.
  forget();
  g.cover = 1;
  g.cover_t = 0;
  g.cover_to = OTPV_SCREEN_SELECT;
  g.held = OTPV_BTN_R;
  press(OTPV_BTN_R);
  want("nothing under the cover", s_skips, 0);
  g.cover = 0;
  frames(60);
  want("nor by a button held since", s_skips, 0);
  let_go();
  to_kind(WHEEL_SEARCH);
  want("a search board", !strcmp((hints_wheel(&g, h), h[2].text), "搜索"), 1);
  press(OTPV_BTN_CIRCLE);
  const int board = g.wheel.focused;
  forget();
  press(OTPV_BTN_R);
  want("in the search dialog it is the dialog's", g.search.open && !s_skips && g.wheel.focused == board, 1);
  want("which has hints of its own", hints_wheel(&g, h), 0);
}

// All 40 songs of a search, its folders alone, and the root: fewer boards than a skip takes.
static void small_wheels(void) {
  Hint h[HINTS_MAX];
  search_act(&g, SEARCH_SUBMIT);
  frames(60);
  want("results", g.searching && g.wheel.open_count == 1, 1);
  int from = g.wheel.focused;
  forget();
  press(OTPV_BTN_R);
  want("among them R skips seven too", steps(from) == 7 && s_skips == 1, 1);
  frames(30);
  want("a back key that closes", hints_wheel(&g, h) == 5 && !strcmp(h[3].text, "返回"), 1);
  press(OTPV_BTN_CROSS);
  frames(60);
  want("and then leaves the search", !strcmp((hints_wheel(&g, h), h[3].text), "退出搜索"), 1);
  want("three boards", g.wheel.count, 3);
  from = g.wheel.focused;
  forget();
  press(OTPV_BTN_R);
  want("of which R goes to the next", steps(from) == 1 && s_skips == 1, 1);
  press(OTPV_BTN_L);
  want("and L back", steps(from), 0);
  press(OTPV_BTN_CROSS);
  frames(60);
  want("the search is over", g.searching, 0);
  want("SELECT says how it stands", !strcmp((hints_wheel(&g, h), h[4].text), "自动：关"), 1);
  press(OTPV_BTN_SELECT);
  want("and after a press", !strcmp((hints_wheel(&g, h), h[4].text), "自动：开"), 1);
}

static void entry(void) {
  Hint h[HINTS_MAX];
  enter_entry(&g);
  want("Entry: the credit row says it", hints_entry(&g, h), 0);
  frames(20);
  finger(960, 1050, 960, 1050);  // which a tap on it does as well
  want("none until the list is up", g.entry_joined && !hints_entry(&g, h), 1);
  frames(90);
  want("three with the list", hints_entry(&g, h), 3);

  // A board that reaches under the hints: only what shows of it takes a tap.
  float at[2];
  int low = -1;
  for (int i = 0; i < ENTRY_BOARDS; ++i) {
    entry_board_at(&g, i, at);
    if (i != g.entry_focus && 535 + at[1] - 78 < 1000 && 535 + at[1] + 78 > 1020) low = i;
  }
  want("one of the list's is half under them", low >= 0, 1);
  if (low >= 0) {
    entry_board_at(&g, low, at);
    const int x = 960 + (int)at[0], from = g.entry_focus;
    finger(x, 1015, x, 1015);
    frames(30);
    want("a tap on the hints does not choose it", g.entry_focus, from);
    finger(x, 1003, x, 1003);
    want("one above them does", g.entry_focus, low);
    frames(30);
  }

  const int row = g.entry_focus;
  press(OTPV_BTN_LS_UP);
  frames(30);
  want("a stick goes one up", (g.entry_focus + 1) % ENTRY_BOARDS, row);
  press(OTPV_BTN_RS_DOWN);
  frames(30);
  want("and down", g.entry_focus, row);

  // The settings, which take a stick for itself where a button is waited for.
  g.entry_focus = ENTRY_BOARDS - 3;  // without the two that are not announced
  press(OTPV_BTN_CIRCLE);
  frames(30);
  want("the settings", g.overlay.open, 1);
  press(OTPV_BTN_CIRCLE);
  const int first = g.overlay.row;
  press(OTPV_BTN_LS_DOWN);
  want("a stick goes a row on", g.overlay.zone == ZONE_ROWS && g.overlay.row == first + 1, 1);
  press(OTPV_BTN_RS_UP);
  want("and back", g.overlay.row, first);
  press(OTPV_BTN_CIRCLE);
  press(OTPV_BTN_CIRCLE);
  want("a button is waited for", g.overlay.zone, ZONE_CAPTURE);
  settings_set_key(&g.settings, KEY_LEFT_DON, OTPV_BTN_DOWN);
  g.held = OTPV_BTN_LS_UP;
  press(OTPV_BTN_LS_UP);
  want("a stick's side is one", g.settings.keys[KEY_LEFT_DON], OTPV_BTN_DOWN | OTPV_BTN_LS_UP);
  want("and it is waited for no more", g.overlay.zone, ZONE_ROWS);
  frames(60);
  want("which it does not go on to move", g.overlay.zone == ZONE_ROWS && g.overlay.row == first, 1);
  g.held = 0;
  g.overlay.open = 0;
  g.overlay.visible = 1;
  want("none beside the settings'", hints_entry(&g, h), 0);
  g.overlay.visible = 0;
}

int main(int argc, char** argv) {
  s_dir = argc > 1 ? argv[1] : ".";
  pictures_at_once();
  open_select();
  skipping();
  holding();
  sticks();
  under_the_hints();
  flipping();
  elsewhere();
  small_wheels();
  entry();
  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
