// Result under a finger: a tap anywhere but on the page switch and 判定详情's two buttons is a don, a swipe
// anywhere turns the page, and what is neither does nothing.
//   result_test <empty folder>
#include "play_test.h"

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
  g.rating.open = g.res_page = 0;
  g.res_page_t = 1;
  g.res_ms = 0;
  g.res_reveal_at = -1;
  result_seq_begin(&g.res_seq, 50, 1, 0, 1, 1);
  for (int i = 0; i < 60 * 20 && (landed ? !g.res_seq.message_done : g.res_seq.now < RESULT_FADE_END_MS + 100); ++i) frames(1);
  want(landed ? "all has landed" : "the gauge still fills", g.res_seq.message_done, landed);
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
    want(what, leaves() && !g.res_page, 1);
  }

  open_result(0);
  finger(1500, 500, 1500, 500, 3);
  want("the first tap lands the reveal and stays", g.res_seq.message_done && !leaves(), 1);
  finger(1500, 500, 1500, 500, 3);
  want("the next one leaves", leaves(), 1);

  open_result(1);
  finger(1500, 500, 1300, 520, 8);
  want("a swipe turns the page, off the board too", g.res_page == 1 && !leaves(), 1);
  frames(30);
  finger(300, 500, 500, 480, 40);
  want("a slow one back", g.res_page == 0 && !leaves(), 1);
  frames(30);
  finger(960, 300, 970, 800, 8);
  want("one up or down does nothing", !g.res_page && !leaves(), 1);
  finger(960, 500, 1000, 500, 8);
  want("nor one too short to be one", !g.res_page && !leaves(), 1);
  game_pointer(&g, OTPV_POINTER_DOWN, 960, 500);
  game_pointer(&g, OTPV_POINTER_MOVE, 1200, 500);
  game_pointer(&g, OTPV_POINTER_MOVE, 960, 500);
  game_pointer(&g, OTPV_POINTER_UP, 960, 500);
  want("nor one that comes back to where it began", !g.res_page && !leaves(), 1);
  game_pointer(&g, OTPV_POINTER_DOWN, 960, 500);
  game_pointer(&g, OTPV_POINTER_UP, 1100, 500);
  want("one of a single frame is a swipe as well", g.res_page == 1 && !leaves(), 1);
  frames(30);
  finger(1500, 500, 1500, 500, 60);
  want("a finger that rests is no tap", !leaves(), 1);

  want("判定详情 is shown", g.res_page, 1);
  finger(482, 904, 482, 904, 3);
  finger(272, 904, 272, 904, 3);
  finger(692, 948, 692, 948, 3);
  want("on and beside its buttons a tap does not leave", !leaves(), 1);
  finger(489, 990, 489, 990, 3);
  want("the page switch turns it", g.res_page == 0 && !leaves(), 1);
  frames(30);
  finger(489, 1027, 489, 1027, 3);
  want("the page that is shown stays", !g.res_page && !leaves(), 1);
  finger(745, 1050, 745, 1050, 3);
  want("its arrow turns it", g.res_page == 1 && !leaves(), 1);
  frames(30);
  finger(1400, 300, 1400, 300, 3);
  want("and from there a tap leaves as well", leaves(), 1);
  return s_fail;
}
