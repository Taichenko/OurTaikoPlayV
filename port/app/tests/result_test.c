// Result under a finger: a tap anywhere but on the page switch and 判定详情's two buttons is a don, a swipe
// anywhere turns the page, and what is neither does nothing.
//   result_test <empty folder>
#include "../src/online.h"
static int s_vote = -99;
static int voted_nothing(void) { return 0; }
static void keep_vote(const OtpvSongEntry* song, int vote) { (void)song; s_vote = vote; }
#define online_my_vote voted_nothing
#define online_vote keep_vote
#include "play_test.h"
#include "../src/touch_panel.h"

static void press(uint32_t b) { game_update(&g, 1.f / 60, 0, 0, b); }
static void frames(int n) { while (n-- > 0) game_update(&g, 1.f / 60, 0, 0, 0); }
// Down at one place, over to the other in `n` frames, and off there.
static void finger(int x, int y, int to_x, int to_y, int n) {
  game_pointer(&g, OTPV_POINTER_DOWN, x, y);
  for (int i = 1; i <= n; ++i) {
    frames(1);
    game_pointer(&g, OTPV_POINTER_MOVE, x + (to_x - x) * i / n, y + (to_y - y) * i / n);
  }
  game_pointer(&g, OTPV_POINTER_UP, to_x, to_y);
}
static void open_result(int landed) {
  open_chart("", "1111,", 1);
  g.cover = 0;
  g.screen = OTPV_SCREEN_RESULT;
  g.rating.open = p1->res_page = 0;
  p1->res_page_t = 1;
  g.res_ms = 0;
  g.res_reveal_at = -1;
  result_seq_begin(&p1->res_seq, 50, 1, 0, 1, 1);
  for (int i = 0; i < 60 * 20 && (landed ? !p1->res_seq.message_done : p1->res_seq.now < RESULT_FADE_END_MS + 100); ++i) frames(1);
  want(landed ? "all has landed" : "the gauge still fills", p1->res_seq.message_done, landed);
}
static int leaves(void) { return g.cover != 0; }

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];

  static const int PLACES[][2] = {{960, 1028}, {1500, 500}, {300, 400}, {5, 5}, {1915, 1075}, {960, 80}, {300, 1040}, {800, 1028}};
  for (int i = 0; i < (int)(sizeof PLACES / sizeof *PLACES); ++i) {
    char what[64];
    open_result(1);
    finger(PLACES[i][0], PLACES[i][1], PLACES[i][0] + 6, PLACES[i][1] - 6, 5);
    snprintf(what, sizeof what, "a tap at %d, %d leaves", PLACES[i][0], PLACES[i][1]);
    want(what, leaves() && !p1->res_page, 1);
  }

  open_result(0);
  finger(1500, 500, 1500, 500, 3);
  want("the first tap lands the reveal and stays", p1->res_seq.message_done && !leaves(), 1);
  finger(1500, 500, 1500, 500, 3);
  want("the next one leaves", leaves(), 1);

  open_result(1);
  finger(1500, 500, 1300, 520, 8);
  want("a swipe turns the page, off the board too", p1->res_page == 1 && !leaves(), 1);
  frames(30);
  finger(300, 500, 500, 480, 40);
  want("a slow one back", p1->res_page == 0 && !leaves(), 1);
  frames(30);
  finger(960, 300, 970, 800, 8);
  want("one up or down does nothing", !p1->res_page && !leaves(), 1);
  finger(960, 500, 1000, 500, 8);
  want("nor one too short to be one", !p1->res_page && !leaves(), 1);
  game_pointer(&g, OTPV_POINTER_DOWN, 960, 500);
  game_pointer(&g, OTPV_POINTER_MOVE, 1200, 500);
  game_pointer(&g, OTPV_POINTER_MOVE, 960, 500);
  game_pointer(&g, OTPV_POINTER_UP, 960, 500);
  want("nor one that comes back to where it began", !p1->res_page && !leaves(), 1);
  game_pointer(&g, OTPV_POINTER_DOWN, 960, 500);
  game_pointer(&g, OTPV_POINTER_UP, 1100, 500);
  want("one of a single frame is a swipe as well", p1->res_page == 1 && !leaves(), 1);
  frames(30);
  finger(1500, 500, 1500, 500, 60);
  want("a finger that rests is no tap", !leaves(), 1);

  want("判定详情 is shown", p1->res_page, 1);
  finger(482, 904, 482, 904, 3);
  finger(272, 904, 272, 904, 3);
  finger(692, 948, 692, 948, 3);
  want("on and beside its buttons a tap does not leave", !leaves(), 1);
  finger(489, 990, 489, 990, 3);
  want("the page switch turns it", p1->res_page == 0 && !leaves(), 1);
  frames(30);
  finger(489, 1027, 489, 1027, 3);
  want("the page that is shown stays", !p1->res_page && !leaves(), 1);
  finger(745, 1050, 745, 1050, 3);
  want("its arrow turns it", p1->res_page == 1 && !leaves(), 1);
  frames(30);
  finger(1400, 300, 1400, 300, 3);
  want("and from there a tap leaves as well", leaves(), 1);

  // The question about an online chart, under a finger that taps on.
  for (int k = 0; k < 3; ++k) {
    open_result(0);
    g.rating_due = 1;
    for (int i = 0; i < 3; ++i) { finger(620 + 340 * k, 600, 620 + 340 * k, 600, 3); frames(8); }
    want("three quick taps answer nothing", g.rating.open && s_vote == -99 && !leaves(), 1);
    press(OTPV_BTN_CIRCLE);
    want("nor does a button at once", g.rating.open && s_vote == -99, 1);
    frames(40);
    finger(620 + 340 * k, 600, 620 + 340 * k, 600, 3);
    want("a tap after a look does", !g.rating.open && s_vote == (k == 1 ? -99 : 1 - k) && leaves(), 1);
    s_vote = -99;
  }

  // ... with the buttons: from the first answer on, round the ends; a don gives the focused one, × none.
  static const struct { uint32_t moves[3], gives; int vote; } KEYS[] = {
      {{0}, OTPV_BTN_CIRCLE, 1},
      {{OTPV_BTN_RIGHT}, OTPV_BTN_CIRCLE, 0},
      {{OTPV_BTN_RIGHT, OTPV_BTN_R}, OTPV_BTN_START, -1},
      {{OTPV_BTN_LEFT}, OTPV_BTN_CIRCLE, -1},
      {{OTPV_BTN_L, OTPV_BTN_L}, OTPV_BTN_CIRCLE, 0},
      {{OTPV_BTN_RIGHT, OTPV_BTN_RIGHT, OTPV_BTN_RIGHT}, OTPV_BTN_CIRCLE, 1},
      {{0}, OTPV_BTN_CROSS, 0},
      {{OTPV_BTN_LEFT}, OTPV_BTN_CROSS, 0}};
  // Whatever the crown, and over the page that was left.
  for (int i = 0; i < (int)(sizeof KEYS / sizeof *KEYS); ++i) {
    char what[64];
    open_result(1);
    p1->res_crown = i % 4;
    p1->res_clear = p1->res_crown > 0;
    g.rating_due = 1;
    if (i % 2) { press(OTPV_BTN_RIGHT); frames(30); }
    press(OTPV_BTN_CIRCLE);
    snprintf(what, sizeof what, "question %d comes up over its page", i);
    want(what, g.rating.open && g.rating.focus == 0 && p1->res_page == i % 2 && !leaves(), 1);
    frames(40);
    for (int k = 0; k < 3 && KEYS[i].moves[k]; ++k) press(KEYS[i].moves[k]);
    snprintf(what, sizeof what, "question %d is open still, on the same page", i);
    want(what, g.rating.open && s_vote == -99 && p1->res_page == i % 2, 1);
    press(KEYS[i].gives);
    snprintf(what, sizeof what, "answer %d", i);
    want(what, s_vote, KEYS[i].vote ? KEYS[i].vote : -99);  // none: nothing is sent
    want("and it is left, not asked again", !g.rating.open && !g.rating_due && leaves(), 1);
    s_vote = -99;
  }
  // A plate is 300 x 330 about its centre; a finger may move on it, but not off it.
  static const struct { int from[2], to[2], vote; } FINGERS[] = {
      {{471, 458}, {471, 458}, 1},    {{769, 786}, {769, 786}, 1},    {{468, 600}, {468, 600}, -99}, {{772, 600}, {772, 600}, -99},
      {{620, 455}, {620, 455}, -99},  {{620, 789}, {620, 789}, -99},  {{1151, 458}, {1151, 458}, -1}, {{1449, 786}, {1449, 786}, -1},
      {{500, 500}, {740, 740}, 1},    {{620, 600}, {1300, 600}, -99}, {{620, 600}, {620, 900}, -99}, {{960, 1028}, {960, 1028}, -99}};
  for (int i = 0; i < (int)(sizeof FINGERS / sizeof *FINGERS); ++i) {
    char what[64];
    open_result(1);
    g.rating_due = 1;
    press(OTPV_BTN_CIRCLE);
    frames(40);
    finger(FINGERS[i].from[0], FINGERS[i].from[1], FINGERS[i].to[0], FINGERS[i].to[1], 10);
    snprintf(what, sizeof what, "a finger at %d, %d to %d, %d", FINGERS[i].from[0], FINGERS[i].from[1], FINGERS[i].to[0], FINGERS[i].to[1]);
    want(what, s_vote, FINGERS[i].vote);
    want("which leaves when it is an answer", leaves() && !g.rating.open, FINGERS[i].vote != -99);
    s_vote = -99;
  }

  // Two fingers, and one from the play.
  static TouchPanel panel;
  const TouchSample two = {2, {{1, 1300, 500}, {2, 1500, 500}}}, moved = {2, {{1, 1100, 500}, {2, 1300, 500}}}, one = {1, {{2, 1300, 500}}}, none = {0};
  open_result(1);
  const TouchSample* const SWIPE[] = {&two, &moved, &one, &none};
  for (int i = 0; i < 4; ++i) { touch_panel_read(&panel, &g, SWIPE[i], 1, 1); frames(12); }
  want("two fingers turn the page once and do not leave", p1->res_page == 1 && !leaves(), 1);
  touch_panel_read(&panel, &g, &two, 1, 1);
  frames(120);
  touch_panel_read(&panel, &g, &one, 1, 1);
  frames(3);
  touch_panel_read(&panel, &g, &none, 1, 1);
  want("two that rested and go one by one do not leave", !leaves(), 1);
  touch_panel_read(&panel, &g, &one, 1, 1);
  frames(3);
  touch_panel_read(&panel, &g, &none, 1, 1);
  want("one by itself does", leaves(), 1);

  open_chart("", "1111,", 1);
  g.res_ms = 30000;  // the song before was looked at for long
  g.settings.drum_pad = 0;
  game_pointer(&g, OTPV_POINTER_DOWN, 300, 700);
  finish_song(&g);
  want("a finger that rested through the play is none on Result", g.pointer.down, 0);
  return s_fail;
}
