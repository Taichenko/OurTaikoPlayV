// The front touch panel: its fingers from sample to sample (touch_panel.c), and the touch drum they strike
// (DrumPad, InputManager; after DrumPadLayoutTests.cs and PauseMenuFlowTests.cs). Arguments: a folder to write to.
#include "pictures.h"
#include "play_test.h"
#include "../src/touch_panel.h"

static TouchPanel panel;
static int s_dons, s_kas;

static int hear(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  s_dons += a == OTPV_ACT_SFX_DON;
  s_kas += a == OTPV_ACT_SFX_KA;
  return 0;
}

static void step(double sec, uint32_t pressed) { game_update(&g, (float)sec, 0, 0, pressed); }
static void at(double ms) { while (g.song_ms < ms) step(0.001, 0); }
static void frame(uint32_t pressed) { step(1.0 / 60, pressed); }
static int struck(void) { return p1->good + p1->ok + p1->bad; }

// "id x y" of each finger.
static TouchSample fingers(int count, const int (*f)[3]) {
  TouchSample s = {.count = count};
  for (int i = 0; i < count; ++i) s.finger[i].id = f[i][0], s.finger[i].x = f[i][1], s.finger[i].y = f[i][2];
  return s;
}
#define SAMPLE(...) fingers((int)(sizeof((const int[][3]){__VA_ARGS__}) / sizeof(int[3])), (const int[][3]){__VA_ARGS__})
static const TouchSample NONE;
static void seen(TouchSample s) { touch_panel_read(&panel, &g, &s, 1, 1); }

#define DON_L 860, 980
#define DON_R 1060, 980
#define KA_L 200, 900
#define KA_R 1700, 900
#define BIT(key) (1 << (key))

static void open_drum(const char* body, int sides) {
  open_chart("", body, 0);
  memset(&panel, 0, sizeof panel);
  g.settings.drum_pad_sides = sides;
  g.cb.on_action = hear;
  begin();
  s_dons = s_kas = 0;
}

// The points of DrumPadLayoutTests, in design widths from the bottom left.
static int zone(int sides, int size, double x, double y) {
  return settings_drum_pad_zone(sides, size, (int)lround(x * 1920), (int)lround(1080 - y * 1920));
}
static void zones(void) {
  static const struct { int sides, size; double x, y; int face; } POINTS[] = {
      {0, 100, .45, .03, KEY_LEFT_DON},  {0, 100, .55, .2, KEY_RIGHT_DON},  {0, 100, .23, .01, KEY_LEFT_KA},
      {0, 100, .02, .02, KEY_LEFT_KA},   {0, 100, .98, .02, KEY_RIGHT_KA},  {0, 100, .25, .4, KEY_LEFT_KA},
      {1, 100, .02, .02, KEY_LEFT_DON},  {1, 100, .98, .02, KEY_RIGHT_DON}, {1, 100, .2, .1, KEY_LEFT_DON},
      {1, 100, .8, .1, KEY_RIGHT_DON},   {1, 100, .255, .01, KEY_LEFT_DON}, {1, 100, .27, .01, KEY_LEFT_KA},
      {1, 100, .73, .01, KEY_RIGHT_KA},  {1, 100, .01, .235, KEY_LEFT_DON}, {1, 100, .01, .25, KEY_LEFT_KA},
      {1, 100, .45, .03, KEY_LEFT_KA},   {1, 100, .55, .03, KEY_RIGHT_KA},  {1, 100, .25, .4, KEY_LEFT_KA},
      {0, 110, .23, .01, KEY_LEFT_DON},  {0, 50, .3, .01, KEY_LEFT_KA},     {0, 50, .38, .01, KEY_LEFT_DON},
      {0, 150, .51, .35, KEY_RIGHT_DON}, {0, 150, .51, .37, KEY_RIGHT_KA},  {1, 150, .38, .01, KEY_LEFT_DON},
      {1, 150, .45, .01, KEY_LEFT_KA},   {1, 50, .86, .01, KEY_RIGHT_KA},   {1, 50, .88, .01, KEY_RIGHT_DON}};
  int right = 0;
  const int n = (int)(sizeof POINTS / sizeof *POINTS);
  for (int i = 0; i < n; ++i) {
    const int face = zone(POINTS[i].sides, POINTS[i].size, POINTS[i].x, POINTS[i].y);
    if (face == POINTS[i].face) ++right;
    else printf("     point %d: %d, not %d\n", i, face, POINTS[i].face);
  }
  want("every point of upstream's layout tests strikes its face", right, n);
}

// The panel's thread has the drum sound before the frame comes: the very sound, once, and none where the frame has none.
static void sounds(void) {
  static const int AT[][2] = {{DON_L}, {DON_R}, {KA_L}, {KA_R}, {700, 1000}, {5, 1075}, {1900, 5}};
  int same = 0, tried = 0;
  for (int sides = 0; sides < 2; ++sides)
    for (int size = 50; size <= 150; size += 50)
      for (int i = 0; i < (int)(sizeof AT / sizeof *AT); ++i, ++tried) {
        open_drum("1111,\n1111,", sides);
        g.settings.drum_pad_size = size;
        const int early = game_drum_sound(game_drum_now(&g), AT[i][0], AT[i][1]);
        seen(SAMPLE({1, AT[i][0], AT[i][1]}));
        frame(0);
        same += early == (s_dons ? 1 : s_kas ? 2 : 0) && s_dons + s_kas == 1;
      }
  want("it sounds as the frame would have it", same, tried);
  open_drum("1111,\n1111,", 0);
  p1->pad_sounded = game_drum_sound(game_drum_now(&g), DON_L);
  seen(SAMPLE({1, DON_L}));
  frame(0);
  want("what sounded is not heard again", s_dons + s_kas, 0);
  want("but it is judged", p1->input_count == 0 && p1->flash_l_don > 0, 1);
  seen(SAMPLE({1, DON_L}, {2, DON_R}));
  frame(0);
  want("the next one is", s_dons, 1);
  p1->pad_sounded = 2;
  frame(0);
  frame(OTPV_BTN_L);
  want("a sound that no frame took silences no other", s_kas, 1);
  want("the pause button is silent", game_drum_sound(game_drum_now(&g), 60, 36), 0);
  p1->played.input_delay_ms = 20;
  want("with an input delay it waits for the frame", game_drum_now(&g), 0);
  p1->played.input_delay_ms = 0;
  p1->opt_neiro = -1;
  want("without a drum sound it is silent", game_drum_now(&g), 0);
  p1->opt_neiro = 0;
  pause_play(&g);
  want("in the pause menu as well", game_drum_now(&g), 0);
  open_drum("1111,\n1111,", 0);
  p1->auto_play = 1;
  want("and while AUTO plays", game_drum_now(&g), 0);
}

static void strikes(void) {
  open_drum("1111,\n1111,", 0);
  seen(SAMPLE({1, 60, 36}));
  want("the pause button is its own", p1->pad_faces == 0 && g.pointer.down, 1);
  frame(0);
  seen(NONE);
  want("and pauses", g.paused, 1);

  // a finger is one strike however long it stays and wherever it goes
  open_drum("1111,\n1111,", 0);
  at(0);
  seen(SAMPLE({7, DON_L}));
  want("a finger is no pointer on the drum", g.pointer.down, 0);
  frame(0);
  want("it strikes in the same frame", p1->good == 1 && s_dons == 1 && s_kas == 0, 1);
  want("the lane's drum lights up on its side", p1->flash_l_don > 0 && p1->flash_r_don == 0, 1);
  for (int i = 0; i < 28; ++i) seen(SAMPLE({7, 860 + 20 * i, 980 - 10 * i})), frame(0);
  want("and only once", p1->good == 1 && s_dons + s_kas == 1, 1);
  at(500);
  seen(SAMPLE({7, KA_L}, {39, DON_R}));  // 32 apart: a thumb that rests must not hide the other's taps
  frame(0);
  want("another does while the first rests", p1->good == 2 && s_dons == 2, 1);
  want("on the other side", p1->flash_r_don > 0, 1);
  seen(SAMPLE({7, KA_L}));
  frame(0);
  at(1000);
  seen(SAMPLE({7, KA_L}, {39, DON_R}));
  frame(0);
  want("and again with an id that was used before", p1->good, 3);

  // what the frames did not see
  open_drum("1111,\n1111,", 0);
  at(0);
  const TouchSample tap[] = {SAMPLE({1, DON_L}), NONE};
  touch_panel_read(&panel, &g, tap, 2, 1);
  frame(0);
  want("a tap that is over before the frame", p1->good == 1 && panel.count == 0, 1);
  at(500);
  const TouchSample again[] = {SAMPLE({2, DON_L}), NONE, SAMPLE({3, DON_L})};
  touch_panel_read(&panel, &g, again, 3, 1);
  want("two of one face in a frame are both seen", panel.count == 1 && panel.finger[0].id == 3 && p1->pad_faces, 1);
  frame(0);
  want("and one is judged (HitFirstDrumPress)", p1->good == 2 && struck() == 2 && s_dons == 2, 1);
  want("none is left over", p1->pad_faces, 0);
}

static void order(void) {
  // of two in a frame the first is judged, whichever colour it is
  open_drum("1111,\n1111,", 0);
  at(0);
  const TouchSample don_first[] = {SAMPLE({1, DON_R}), SAMPLE({1, DON_R}, {2, KA_L})};
  touch_panel_read(&panel, &g, don_first, 2, 1);
  want("both are struck", p1->pad_faces & 15, BIT(KEY_RIGHT_DON) | BIT(KEY_LEFT_KA));
  frame(0);
  want("a don before a ka", p1->good == 1 && s_dons == 1 && s_kas == 0 && p1->flash_r_don > 0, 1);
  seen(NONE);
  at(500);
  const TouchSample ka_first[] = {SAMPLE({3, KA_L}), SAMPLE({3, KA_L}, {4, DON_R})};
  touch_panel_read(&panel, &g, ka_first, 2, 1);
  frame(0);
  want("a ka before a don", p1->good == 1 && s_kas == 1, 1);
  // buttons have no order: ka goes first, as before
  at(1000);
  frame(OTPV_BTN_CIRCLE | OTPV_BTN_L);
  want("of buttons the ka", s_kas == 2 && s_dons == 1, 1);

  // both hands: a big note takes one of them, and the other hits nothing
  open_drum("3040,\n1111,", 0);
  at(0);
  seen(SAMPLE({1, DON_L}, {2, DON_R}));
  frame(0);
  want("both hands on a big don", p1->good == 1 && struck() == 1 && s_dons == 1, 1);
  seen(NONE);
  at(1000);
  seen(SAMPLE({3, KA_R}, {4, KA_L}));
  frame(0);
  want("on a big ka", p1->good == 2 && struck() == 2 && s_kas == 1 && p1->flash_r_ka > 0, 1);

  // the exception: both colours of a Kadon
  for (int ka = 0; ka < 2; ++ka) {
    open_drum("G000,\n1111,", 0);
    at(0);
    const TouchSample both[] = {ka ? SAMPLE({1, KA_L}) : SAMPLE({1, DON_L}), ka ? SAMPLE({1, KA_L}, {2, DON_R}) : SAMPLE({1, DON_L}, {2, KA_R})};
    touch_panel_read(&panel, &g, both, 2, 1);
    frame(0);
    want(ka ? "a Kadon, ka first" : "a Kadon, don first", p1->good == 1 && s_dons == 1 && s_kas == 1, 1);
  }
}

static void same_path(void) {
  open_drum("1111,\n1111,", 0);
  g.settings.input_delay_ms = 50;
  begin();
  g.songs[0].server = 1;  // such a play is recorded
  at(-60);
  seen(SAMPLE({1, DON_R}));
  want("the drum squeezes at once", g.real_ms - g.pad_at_ms[0] < 1, 1);
  frame(0);
  want("the input delay holds a touch as well", p1->good == 0 && p1->press_count == 1 && !s_dons, 1);
  at(-2);
  want("not a moment early", p1->press_count, 1);
  at(12);
  want("until it is due", p1->good == 1 && s_dons == 1, 1);
  want("it is in the record", p1->input_count == 1 && p1->inputs[0].type == 2, 1);
  seen(NONE);
  seen(SAMPLE({2, DON_R}));
  frame(0);
  frame(OTPV_BTN_START);
  want("a pause drops one that waits", g.paused && p1->press_count == 0 && p1->pad_faces == 0, 1);
  g.songs[0].server = 0;

  open_drum("1111,\n1111,", 1);
  at(0);
  seen(SAMPLE({1, 100, 1000}));
  want("a drum in each corner: the left one's", g.pad_at_ms[0] == g.real_ms && g.pad_at_ms[1] < 0, 1);
  seen(SAMPLE({1, 100, 1000}, {2, 1800, 1000}));
  want("the right one's", g.pad_at_ms[1], g.real_ms);
}

static void states(void) {
  open_chart("", "1111,\n1111,", 0);
  memset(&panel, 0, sizeof panel);
  start_song(&g);
  g.cb.on_action = hear;
  s_dons = s_kas = 0;
  g.intro_curtain = 1;
  want("behind the curtain it squeezes and strikes nothing", game_touch_drum(&g, DON_L) && g.pad_at_ms[0] == g.real_ms && !p1->pad_faces, 1);

  open_drum("1111,\n1111,", 0);
  at(100);
  seen(SAMPLE({1, DON_L}));
  frame(0);
  frame(OTPV_BTN_START);
  want("paused", g.paused, 1);
  const double before = g.pad_at_ms[0];
  const int sounds = s_dons + s_kas;
  want("a paused play's drum takes nothing", game_touch_drum(&g, DON_R) == 0 && g.pad_at_ms[0] == before && !p1->pad_faces, 1);
  seen(SAMPLE({1, DON_L}));
  want("a finger from before the pause is no pointer in it", g.pointer.down, 0);
  seen(SAMPLE({1, DON_L}, {2, 1000, 1070}));
  want("a new one is", g.pointer.down, 1);
  seen(NONE);
  for (int i = 0; i < 30; ++i) frame(0);
  frame(OTPV_BTN_CIRCLE);  // go on
  for (int i = 0; i < 60 && g.paused; ++i) frame(0);
  want("nothing sounded meanwhile", !g.paused && s_dons + s_kas == sounds, 1);
  want("and it is back", game_touch_drum(&g, DON_R), 1);
  frame(0);

  g.cover = 1;
  want("not while the play is being left", game_touch_drum(&g, DON_R), 0);
  g.cover = 0;
  while (!g.ending_active && g.screen == OTPV_SCREEN_PLAY) frame(0);
  want("nor under the ending", g.ending_active && !game_touch_drum(&g, DON_R), 1);
  g.ending_active = 0;
  g.screen = OTPV_SCREEN_SELECT;
  want("nor anywhere else", game_touch_drum(&g, DON_R), 0);

  // AUTO has none, and only what is chosen before a song or in practice's menu turns it on
  open_drum("1111,\n1111,", 0);
  p1->auto_play = 1;
  begin();
  at(100);
  seen(SAMPLE({1, DON_R}));
  want("AUTO: a finger is a pointer", g.pointer.down && g.pad_at_ms[0] < 0 && !p1->pad_faces, 1);
  seen(NONE);
  want("whose tap does nothing there", !g.pointer.down && !g.paused, 1);
  frame(OTPV_BTN_SELECT);
  want("SELECT leaves AUTO on", p1->auto_play && p1->auto_used && !g.paused, 1);
  const TouchSample tap[] = {SAMPLE({1, 60, 36}), NONE};
  touch_panel_read(&panel, &g, tap, 2, 1);
  want("the pause button still takes one", g.paused, 1);

  open_drum("1111,\n1111,", 0);
  frame(OTPV_BTN_SELECT);
  want("SELECT by hand does nothing", !p1->auto_play && !p1->auto_used && !g.paused && !g.cover && !struck() && !s_dons && !s_kas, 1);

  // the keyboard has the panel
  open_drum("1111,\n1111,", 0);
  at(0);
  const TouchSample s = SAMPLE({1, DON_L});
  touch_panel_read(&panel, &g, &s, 1, 0);
  want("a finger on the keyboard strikes nothing", p1->pad_faces == 0 && !g.pointer.down, 1);
  seen(s);
  want("nor as it goes", p1->pad_faces == 0 && !g.pointer.down, 1);
  seen(NONE);
  seen(s);
  want("the next one does", p1->pad_faces != 0, 1);
}

// In practice's menu, and then an attempt.
static void switch_auto(void) {
  frame(OTPV_BTN_START);
  for (int i = 0; i < 30; ++i) frame(0);
  for (int i = 0; i < PAUSE_ROWS && g.pause.focus != PAUSE_OPT_AUTO; ++i) frame(OTPV_BTN_DOWN);
  frame(OTPV_BTN_RIGHT);
  frame(OTPV_BTN_START);
  for (int i = 0; i < 240 && g.paused; ++i) frame(0);
}

static void practice(void) {
  open_drum("1111,\n1111,", 0);
  g.practice_mode = 1;
  begin();
  for (int i = 0; i < 30; ++i) frame(0);
  want("practice opens paused", g.paused && !game_touch_drum(&g, DON_L), 1);
  frame(OTPV_BTN_START);
  for (int i = 0; i < 240 && g.paused; ++i) frame(0);
  at(0);
  s_dons = 0;
  seen(SAMPLE({1, DON_L}));
  frame(0);
  want("an attempt is played on it", !g.paused && s_dons == 1 && p1->good == 1, 1);

  // AUTO turned on in the menu, and off again: the drum goes and comes. The finger that struck is none in between.
  switch_auto();
  want("AUTO by the menu", p1->auto_play && p1->auto_used && !g.paused, 1);
  want("the finger from before is no pointer", panel.finger[0].taken && !g.pointer.down, 1);
  seen(NONE);
  seen(SAMPLE({2, DON_R}));
  want("the next one is, and strikes nothing", g.pointer.down && !p1->pad_faces, 1);
  frame(0);
  switch_auto();
  want("off again", !p1->auto_play && !p1->auto_used && !g.paused, 1);
  seen(SAMPLE({2, DON_R}));
  want("the pointer's finger stays one", g.pointer.down && !p1->pad_faces, 1);
  seen(SAMPLE({2, DON_R}, {3, DON_L}));
  want("a new one strikes", p1->pad_faces & 15, BIT(KEY_LEFT_DON));

  // To normal play from an attempt with AUTO: by hand, with the drum.
  switch_auto();
  frame(OTPV_BTN_START);
  for (int i = 0; i < 30; ++i) frame(0);
  for (int i = 0; i < PAUSE_ROWS && g.pause.focus != PAUSE_MODE; ++i) frame(OTPV_BTN_DOWN);
  frame(OTPV_BTN_CIRCLE);
  for (int i = 0; i < 60 * 8 && !(g.screen == OTPV_SCREEN_PLAY && !g.practice_mode && g.song_running); ++i) frame(0);
  want("the player's own options are back", !g.practice_mode && !p1->auto_play && !p1->auto_used && game_touch_drum(&g, DON_L), 1);
}

// Without the drum the panel is a pointer, as it is on every other screen.
static void pointer(void) {
  open_drum("1111,\n1111,", 0);
  g.settings.drum_pad = 0;
  seen(SAMPLE({5, 300, 400}));
  want("a pointer goes down", g.pointer.down && g.pointer.x == 300, 1);
  const TouchSample moves[] = {SAMPLE({5, 310, 400}), SAMPLE({6, 900, 900}, {5, 340, 420})};
  touch_panel_read(&panel, &g, moves, 2, 1);
  want("it is followed past another", g.pointer.x == 340 && g.pointer.y == 420 && g.pointer.dragging, 1);
  seen(SAMPLE({6, 900, 900}));
  want("comes off", g.pointer.down, 0);
  seen(SAMPLE({6, 900, 900}));
  want("and the other is the pointer, though no tap", g.pointer.down && g.pointer.x == 900 && g.pointer.spent, 1);
  seen(NONE);
  const TouchSample tap[] = {SAMPLE({9, 60, 36}), NONE};
  touch_panel_read(&panel, &g, tap, 2, 1);
  want("a tap between two frames still pauses", g.paused, 1);
  const TouchSample a = SAMPLE({1, 0, 0}, {2, 5, 5}), b = SAMPLE({2, 9, 9}, {1, 4, 4}), c = SAMPLE({1, 0, 0}, {3, 5, 5});
  want("the same fingers", touch_same_fingers(&a, &b) && !touch_same_fingers(&a, &c) && !touch_same_fingers(&a, &NONE), 1);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  pictures_at_once();  // its frames wait for no thread
  zones();
  sounds();
  strikes();
  order();
  same_path();
  states();
  practice();
  pointer();
  game_fini(&g);
  printf(s_fail ? "touch: FAILED\n" : "touch: all as wanted\n");
  return s_fail;
}
