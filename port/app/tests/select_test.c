// Song select's buttons: L and R skip boards (SongSelectManager.Ka, SkipBoards), once a press and at a steady
// pace while they are held, and what the hints along the bottom say of every button.
//   select_test <empty folder>
#include "play_test.h"

static int s_skips, s_moves, s_dons;
static int note_act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  s_skips += a == OTPV_ACT_SFX_SKIP;
  s_moves += a == OTPV_ACT_SFX_MOVE;
  s_dons += a == OTPV_ACT_SFX_OK;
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
static void forget(void) { s_skips = s_moves = s_dons = 0; }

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

static void holding(void) {
  int from = g.wheel.focused;
  forget();
  hold(OTPV_BTN_R, 23);
  want("held: still one before 400 ms", s_skips, 1);
  frames(3);
  want("then the next", s_skips, 2);
  int at_rest = 0, turns = 0;
  for (int i = 0; i < 60; ++i) {
    const int before = g.wheel.focused, slid = wheel_scrolling(&g.wheel, g.sel_ms + 1000.0 / 60);
    frames(1);
    if (g.wheel.focused == before) continue;
    ++turns;
    at_rest += !slid;
  }
  want("five a second, or a frame less", turns >= 4 && turns <= 5, 1);
  want("each once the wheel has come to rest", at_rest, turns);
  want("all of them of seven", steps(from), ((s_skips * 7 + g.wheel.count / 2) % g.wheel.count) - g.wheel.count / 2);
  let_go();
  forget();
  frames(120);
  want("let go: no more", s_skips, 0);

  // A long frame does not make up for the ones it missed.
  g.held = OTPV_BTN_L;
  press(OTPV_BTN_L);
  g.sel_ms += 5000;
  forget();
  frames(2);
  want("after a pause one, not many", s_skips, 1);
  forget();
  press(OTPV_BTN_UP);
  frames(60);
  want("another button ends it", s_skips, 0);
  let_go();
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
  want("on the course panel R goes one on", g.diff_focus, -1);
  press(OTPV_BTN_L);
  want("and L one back", g.diff_focus, -2);
  want("with the ka", s_moves == 2 && !s_skips, 1);
  want("Back is what a don does there", hints_courses(&g, h) == 4 && !strcmp(h[1].text, "返回"), 1);
  press(OTPV_BTN_R);
  want("then the options", !strcmp((hints_courses(&g, h), h[1].text), "选项"), 1);
  press(OTPV_BTN_CIRCLE);
  want("the options open", g.option_open, 1);
  frames(30);
  press(OTPV_BTN_DOWN);
  forget();
  const int speed = g.opt_speed;
  press(OTPV_BTN_R);
  want("in the options R changes a value", g.opt_speed, speed + 1);
  press(OTPV_BTN_L);
  want("and L takes it back", g.opt_speed, speed);
  want("without skipping", !s_skips && g.wheel.focused == from, 1);
  want("four buttons in the options", hints_courses(&g, h) == 4 && h[0].icon == HINT_UP_DOWN && h[1].icon == HINT_LEFT_RIGHT, 1);
  for (int i = 0; i < 4; ++i) press(OTPV_BTN_DOWN);
  want("the greyed row: none for its value", hints_courses(&g, h) == 3 && h[1].icon == HINT_CIRCLE, 1);
  press(OTPV_BTN_DOWN);
  want("the last row: a don is done with them", !strcmp((hints_courses(&g, h), h[2].text), "完成"), 1);
  g.held = OTPV_BTN_L;
  press(OTPV_BTN_CROSS);
  frames(30);
  want("closed", g.option_open, 0);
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
  want("Oni", g.diff_focus, 3);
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
  want("Entry: one button", hints_entry(&g, h) == 1 && h[0].icon == HINT_CIRCLE, 1);
  frames(20);
  press(OTPV_BTN_CIRCLE);
  want("none until the list is up", g.entry_joined && !hints_entry(&g, h), 1);
  frames(90);
  want("three with the list", hints_entry(&g, h), 3);
  g.overlay.visible = 1;
  want("none beside the settings'", hints_entry(&g, h), 0);
  g.overlay.visible = 0;
}

int main(int argc, char** argv) {
  s_dir = argc > 1 ? argv[1] : ".";
  open_select();
  skipping();
  holding();
  elsewhere();
  small_wheels();
  entry();
  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
