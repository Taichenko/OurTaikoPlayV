// Practice (PracticeMode.cs, PlaySession.PracticeAt), the pause menu's focus, values and touches, and
// Entry's corner (EntryAbout.cs).
//   practice_test <empty folder>
#include "pictures.h"
#include "play_test.h"

static int s_seeks, s_resumes, s_ka, s_don;
static double s_seek_ms;
static int s_seek_tenths;
static int note_act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc, int cr, int r) {
  (void)u; (void)o; (void)s; (void)c; (void)cr; (void)r;
  if (a == OTPV_ACT_SEEK_SONG) { ++s_seeks; s_seek_ms = f; s_seek_tenths = sc; }
  s_resumes += a == OTPV_ACT_RESUME_SONG;
  s_ka += a == OTPV_ACT_SFX_MOVE;
  s_don += a == OTPV_ACT_SFX_OK;
  return 0;
}
static void frames(int n) { while (n-- > 0) game_update(&g, 1.f / 60, 0, 0, 0); }
static void press(uint32_t b) { game_update(&g, 1.f / 60, 0, 0, b); }
static int focus_row(PauseRow row) {
  for (int i = 0; i < 2 * PAUSE_ROWS && g.pause.focus != (int)row; ++i) press(OTPV_BTN_UP);
  for (int i = 0; i < 2 * PAUSE_ROWS && g.pause.focus != (int)row; ++i) press(OTPV_BTN_DOWN);
  return g.pause.focus == (int)row;
}
static void open_practice(const char* headers, const char* body, int automatic) {
  g.practice_mode = 0;
  open_chart(headers, body, automatic);
  g.cb.on_action = note_act;
  g.practice_mode = 1;
  begin();
}
static void run_until(double ms) {
  for (int i = 0; i < 60 * 120 && g.song_ms < ms && !g.paused; ++i) frames(1);
}

// PracticeProgress alone.
static void progress(void) {
  PracticeProgress p = {.speed = 10};
  const double times[] = {4000, 0, 2000, 2000, 6000};
  practice_set_bars(&p, times, 5);
  want("bars: sorted, once each", p.count, 4);
  practice_pause_at(&p, 2500, 0);
  want("between bars: the measure it lies in", p.measure, 1);
  practice_move(&p, -1, 0);
  want("back from between bars: that measure's start", p.target, 2000);
  practice_update(&p, 100);
  want("half the scroll", p.position, 2250);
  practice_move(&p, 1, 100);
  practice_update(&p, 300);
  want("the next one", p.position, 4000);
  practice_move(&p, 1, 300);
  practice_move(&p, 1, 300);
  want("stops at the last", p.measure, 3);
  practice_change_speed(&p, -30);
  want("speed at least a tenth", p.speed, 1);
  practice_change_speed(&p, 99);
  want("and at most three", p.speed, 30);
  want("fraction of the song", practice_fraction(&p, 3000, 6000), 0.5);
  practice_set_bars(&p, NULL, 0);
  want("no bars: one at 0", p.count == 1 && p.bars[0] == 0, 1);
  practice_free(&p);
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  pictures_at_once();  // its frames wait for no thread
  progress();

  // Four measures of 2 s: a don each beat, then a roll through the third.
  open_practice("", "1111,\n1111,\n5008,\n1111,", 1);
  want("opens paused, with the menu", g.paused && g.pause.open, 1);
  want("at the first measure", g.song_ms, 0);
  want("the focus on the measure", g.pause.focus, PAUSE_MEASURE);
  want("four measures", g.practice.at.count, 4);
  want("nothing plays", s_resumes, 0);
  frames(20);
  s_ka = 0;
  press(OTPV_BTN_LEFT);
  want("before the first: no ka", s_ka, 0);
  press(OTPV_BTN_RIGHT);
  want("a step: ka", s_ka, 1);
  frames(20);
  want("the lane scrolled there", g.song_ms, 2000);
  focus_row(PAUSE_SPEED);
  for (int i = 0; i < 5; ++i) press(OTPV_BTN_LEFT);
  want("half speed", g.practice.at.speed, 5);
  press(OTPV_BTN_START);
  frames(12);
  want("begun: sought while it stands", s_seeks == 1 && g.paused && s_resumes == 0, 1);
  want("two real seconds before", s_seek_ms, 1000);
  want("at half speed", s_seek_tenths, 5);
  want("what lies before is skipped", p1->chart.notes[3].skipped && !p1->chart.notes[4].skipped, 1);
  frames(20);
  want("it plays", !g.paused && s_resumes == 1, 1);
  {
    const double at = g.song_ms;
    frames(60);
    want("a second of it is half a chart second", fabs(g.song_ms - at - 500) < 0.01, 1);
  }
  run_until(3990);
  want("AUTO struck the measure alone", p1->good, 4);
  want("whose times show", p1->chart.notes[5].timed && p1->chart.notes[5].offset_ms == 0, 1);
  press(OTPV_BTN_START);
  want("the pause key stops it", g.paused && g.pause.open, 1);
  want("the review is kept", g.practice.review[5].timed && !g.practice.review[1].timed && !g.practice.review[1].missed, 1);
  want("the counts stay", p1->good, 4);
  want("the notes are fresh", p1->chart.notes[12].state == 0 && p1->chart.notes[4].skipped, 1);
  want("in the second measure", g.practice.at.measure, 1);
  frames(20);
  // From inside the roll: only the rest of it is struck.
  press(OTPV_BTN_RIGHT);
  frames(20);
  g.practice.at.target = g.practice.at.position = g.practice.at.to = 5000;
  focus_row(PAUSE_SPEED);
  for (int i = 0; i < 5; ++i) press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_START);
  frames(30);
  want("the counts begin anew", p1->good, 0);
  run_until(4980);
  want("not struck before practice begins", p1->rolls, 0);
  run_until(5900);
  want("half a second of roll at 30 a second", p1->rolls, 16);
  run_until(1e9);
  want("the song's end reopens the menu", g.screen == OTPV_SCREEN_PLAY && g.paused && g.pause.open, 1);
  want("at the first measure", g.practice.at.target, 0);
  want("all of it was seen", g.practice.furthest, 1);
  frames(20);
  focus_row(PAUSE_RESTART);
  s_don = 0;
  press(OTPV_BTN_CIRCLE);
  want("restart: the menu stays, back on the measure",
       g.pause.open && !g.pause.closing && g.pause.focus == PAUSE_MEASURE && s_don == 1, 1);
  want("nothing seen", g.practice.furthest == 0 && p1->rolls == 0 && !g.practice.review, 1);

  // A player's presses: windows, offsets and their review at half speed.
  open_practice("", "1111,\n1111,", 0);
  frames(20);
  p1->played.judge_offset_ms = 20;
  p1->played.audio_offset_ms = 30;
  focus_row(PAUSE_SPEED);
  for (int i = 0; i < 5; ++i) press(OTPV_BTN_LEFT);
  s_seeks = 0;
  press(OTPV_BTN_START);
  frames(12);
  want("the music's offset at half speed", s_seek_ms, -1000 + 15);
  frames(20);
  run_until(-20);
  g.song_ms = 10 + 12;
  handle_drum_hit(&g, p1, 0, 0);
  want("12 ms late at half speed: good", p1->good, 1);
  want("chart time, the judge offset taken off", fabs(p1->chart.notes[0].offset_ms - 12) < 1e-3, 1);
  g.song_ms = 500 + 10 + 20;
  handle_drum_hit(&g, p1, 0, 0);
  want("20 ms late is 40 of the player's: ok", p1->ok, 1);
  run_until(1400);
  press(OTPV_BTN_START);
  want("missed ones are marked", g.practice.review[2].missed, 1);
  want("those not reached are not", g.practice.review[3].missed, 0);

  // Options are remade in place, and put back.
  open_practice("", "1212,\n1212,", 1);
  frames(20);
  press(OTPV_BTN_RIGHT);
  focus_row(PAUSE_OPT_INVERSE);
  press(OTPV_BTN_CIRCLE);
  want("adjusting", g.pause.adjusting, 1);
  press(OTPV_BTN_R);
  want("inverse turns the colours", p1->chart.notes[0].kind, OTPV_NOTE_KA);
  want("the cursor stays", g.practice.at.target, 2000);
  press(OTPV_BTN_START);
  want("the pause key puts it back", p1->chart.notes[0].kind == OTPV_NOTE_DON && !p1->opt_inverse && !g.pause.adjusting, 1);
  want("and starts nothing", g.pause.closing, 0);
  focus_row(PAUSE_OPT_RANDOM);
  press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_RIGHT);
  want("shuffled", p1->opt_random, 2);
  {
    int before[8], same = 1;
    for (int i = 0; i < 8; ++i) before[i] = p1->chart.notes[i].kind;
    focus_row(PAUSE_OPT_SPEED);
    press(OTPV_BTN_RIGHT);
    for (int i = 0; i < 8; ++i) same &= before[i] == p1->chart.notes[i].kind;
    want("another option keeps the shuffle", same, 1);
  }
  focus_row(PAUSE_MODE);
  press(OTPV_BTN_CIRCLE);
  frames(60);
  want("the switch goes behind the curtain", g.screen, OTPV_SCREEN_LOADING);
  frames(60 * 6);
  want("to normal play, with the player's options", !g.practice_mode && !g.paused && p1->opt_random == 0 && p1->opt_speed == 10, 1);
  want("at its own pace", g.song_rate, 1);

  // Touches: a row's first gives the focus, the next acts; an arrow acts as it is pressed.
  open_practice("", "1111,\n1111,\n1111,", 1);
  frames(30);
#define TOUCH(x, y) (game_pointer(&g, OTPV_POINTER_DOWN, x, y), game_pointer(&g, OTPV_POINTER_UP, x, y))
  TOUCH(415, 226);  // the measure's next
  want("an arrow of the focused row", g.practice.at.measure, 1);
  want("once", g.pause.adjusting, 0);
  TOUCH(415, 334);  // the speed's
  want("of another: the focus alone", g.pause.focus == PAUSE_SPEED && g.practice.at.speed == 10, 1);
  game_pointer(&g, OTPV_POINTER_DOWN, 415, 334);
  want("pressed", g.practice.at.speed, 11);
  frames(40);
  want("held: more of them", g.practice.at.speed > 12, 1);
  {
    const int speed = g.practice.at.speed;
    game_pointer(&g, OTPV_POINTER_UP, 415, 334);
    frames(30);
    want("let go", g.practice.at.speed, speed);
  }
  game_pointer(&g, OTPV_POINTER_DOWN, 200, 800);
  for (int y = 790; y >= 300; y -= 10) game_pointer(&g, OTPV_POINTER_MOVE, 200, y);
  game_pointer(&g, OTPV_POINTER_UP, 200, 300);
  want("a drag moves the list", g.pause.scroll > 300, 1);
  want("not the focus", g.pause.focus, PAUSE_SPEED);

  // Every branch takes the chosen route, whatever was played.
  open_practice("", "1111,\n#BRANCHSTART p,50,80\n#N\n1111,\n#E\n2222,\n#M\n11112222,\n#BRANCHEND\n1111,", 1);
  frames(20);
  want("three measures on a route", g.practice.at.count, 3);
  want("a row for it", g.pause.has_route, 1);
  focus_row(PAUSE_ROUTE);
  press(OTPV_BTN_RIGHT);
  want("expert", g.practice.route, OTPV_ROUTE_EXPERT);
  want("shown at once", branch_active(&p1->chart, 0, OTPV_ROUTE_EXPERT), 1);
  press(OTPV_BTN_START);
  frames(40);
  run_until(1e9);
  want("AUTO, all good, stayed on it: 4 + 4 + 4", p1->good, 12);
  want("the route is kept", g.practice.route, OTPV_ROUTE_EXPERT);
  frames(20);

  // One without #E and #M can be practised, but not played.
  open_practice("", "1111,\n#BRANCHSTART p,50,80\n#N\n1111,\n#BRANCHEND\n1111,", 1);
  want("the switch is greyed", g.pause.mode_offered, 0);
  frames(20);
  focus_row(PAUSE_RESTART);
  press(OTPV_BTN_DOWN);
  want("and passed over", g.pause.focus, PAUSE_OPT_AUTO);

  // Leaving a normal play for practice: in the measure it was in.
  g.practice_mode = 0;
  open_chart("", "1111,\n1111,\n1111,", 1);
  g.cb.on_action = note_act;
  run_until(3100);
  press(OTPV_BTN_START);
  frames(15);
  want("the normal menu", g.pause.open && !g.pause.practice && g.pause.focus == PAUSE_RESUME, 1);
  focus_row(PAUSE_MODE);
  press(OTPV_BTN_CIRCLE);
  frames(60 * 6);
  want("practice, in the second measure", g.practice_mode && g.paused && g.practice.at.target == 2000, 1);

  // Entry's corner: a button shows its page's address as the finger leaves it, and nobody joins by that.
  enter_entry(&g);
  g.cover = 0;
  TOUCH(1844, 80);
  want("GitHub", g.page_card.open && g.page_card.part == ABOUT_GITHUB && g.page_card.qr.size > 20 && !g.login.open && !g.entry_joined, 1);
  want("its address", strcmp(about_url(ABOUT_GITHUB), "https://github.com/OurTaiko/OurTaikoPlay"), 0);
  TOUCH(1750, 80);  // any tap closes it, a button's too
  want("closed", !g.page_card.open && !g.login.open && !g.entry_joined, 1);
  TOUCH(1750, 80);
  want("feedback", g.page_card.open && g.page_card.part == ABOUT_FEEDBACK, 1);
  want("its address", strcmp(about_url(ABOUT_FEEDBACK), "https://github.com/OurTaiko/OurTaikoPlay/issues"), 0);
  game_update(&g, 1.f / 60, 0, 0, OTPV_BTN_CROSS);
  want("closed by a button", !g.page_card.open && !g.login.open && !g.entry_joined, 1);
  game_pointer(&g, OTPV_POINTER_DOWN, 1870, 170);
  want("the pill", g.pointer.about, ABOUT_STARS);
  game_pointer(&g, OTPV_POINTER_UP, 1000, 700);
  want("left before it came off: nothing", !g.page_card.open && !g.login.open, 1);
  {
    char text[16];
    static const struct { int count; const char* text; } COUNTS[] = {{0, "0"}, {999, "999"}, {1000, "1k"}, {1299, "1.2k"}, {34567, "34.5k"}, {999999, "999.9k"}, {1200000, "1.2M"}};
    for (int i = 0; i < 7; ++i) {
      about_abbreviate(COUNTS[i].count, text);
      want(COUNTS[i].text, strcmp(text, COUNTS[i].text), 0);
    }
  }

  game_fini(&g);
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
