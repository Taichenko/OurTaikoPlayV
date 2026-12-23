// The mine (C), the Ad-Lib (F) and the Kadon (G), played by the game's own code.
//   (objects of gfx_soft skin stage otanim don3d branch songlib tja) note_kinds_test <empty folder> [<IrohaUta.txt>]
// The cases and the values wanted are upstream's: Tests/Finished/EditMode/MineTests.cs, AdLibTests.cs
// and KadonTests.cs.
#include "play_test.h"

#define DON 0
#define KA 1
#define BOTH 2
#define NONE 0
#define GOOD 1
#define OK 2
#define BAD 3
// A measure of 32 slots: a note every 62.5 ms.
#define T32(head, zeros) head zeros ","
#define Z30 "000000000000000000000000000000"
#define Z29 "00000000000000000000000000000"

// PlaySession.Hit through the buttons: the judgment of the press, NONE for an empty one.
static int hit(int colour, double ms) {
  int before[64], n = g.chart.note_count < 64 ? g.chart.note_count : 64;
  for (int i = 0; i < n; ++i) before[i] = g.chart.notes[i].state;
  const unsigned press = colour == DON ? OTPV_BTN_SQUARE : colour == KA ? OTPV_BTN_L : OTPV_BTN_SQUARE | OTPV_BTN_L;
  game_update(&g, 1.0f / 60.0f, ms, 1, press);
  for (int i = 0; i < n; ++i)
    if (g.chart.notes[i].state != before[i] && g.chart.notes[i].state != 4) return g.chart.notes[i].state;
  return NONE;
}
static void go(double ms) { game_update(&g, 1.0f / 60.0f, ms, 1, 0); }
static int state(int i) { return g.chart.notes[i].state; }
static void open_body(const char* body, int automatic) { open_chart("", body, automatic); }

static void mines(void) {
  printf("MineTests\n");
  for (int ka = 0; ka < 2; ++ka) {
    open_body("1C00,", 0);
    want("a don first", hit(DON, 0), GOOD);
    const double gauge = g.gauge;
    want(ka ? "a ka explodes it" : "a don explodes it", hit(ka, 550), BAD);
    want("mines", g.mines, 1);
    want("combo", g.combo, 0);
    want("max combo", g.max_combo, 1);
    want("no bad", g.bad, 0);
    want("no score lost", g.score, g.base_good_score);
    want("the gauge", g.gauge, gauge - 400 > 0 ? gauge - 400 : 0);
  }
  open_body("1C1C,", 0);
  hit(DON, 0); hit(DON, 500); hit(DON, 1000);
  g.gauge = 10000;
  finish_song(&g);
  want("a hit loses the full combo", g.res_crown, 1);
  open_body("1C1C,", 0);
  hit(DON, 0); hit(DON, 1000); go(3000);
  g.gauge = 10000;
  finish_song(&g);
  want("avoided: donderful", g.res_crown, 3);
  open_body("1000,", 0);
  const int plain = g.base_good_score;
  open_body("1C00,", 0);
  want("it is not a note", g.base_good_score, plain);
  open_body("1C10,", 0);
  hit(DON, 0); go(700);
  want("left alone: gone", state(1), 4);
  want("left alone: next", hit(DON, 1000), GOOD);
  want("left alone: combo", g.combo, 2);
  want("left alone: bad", g.bad + g.mines, 0);
  open_body("C000,", 0);
  want("a press in its bad range", hit(DON, -90), NONE);
  open_body(T32("C1", Z30), 0);
  want("nearer the mine", hit(DON, 20), BAD);
  want("nearer the mine: the don", state(1), 0);
  open_body(T32("C1", Z30), 0);
  want("nearer the don", hit(DON, 40), GOOD);
  want("nearer the don: the mine", state(0), 0);
  open_body(T32("C1", Z30), 0);
  want("not in the lanes", hit(DON, -90), NONE);
  want("not in the lanes: the don", hit(DON, 90), OK);
  want("not in the lanes: no mine", g.mines, 0);
  open_body("1C2C,", 1);
  go(2000);
  want("autoplay leaves it: good", g.good, 2);
  want("autoplay leaves it: mines", g.mines, 0);
  want("autoplay leaves it: combo", g.combo, 2);
  open_body("1E2E,", 0);
  want("E is a blank", g.chart.note_count, 2);
}

static void adlibs(void) {
  printf("AdLibTests\n");
  open_body("F000,", 0);
  want("a don judges it", hit(DON, 10), GOOD);
  want("counted apart", g.adlib_good * 10 + g.good, 10);
  want("combo", g.combo, 1);
  want("its offset", g.last_offset_ms, 10);
  open_body("F000,", 0);
  want("a ka too", hit(KA, -50), OK);
  want("counted apart", g.adlib_ok * 10 + g.ok, 10);
  open_body("1000,", 0);
  const int plain = g.base_good_score;
  open_body("1F00,", 0);
  want("it scores on top", g.base_good_score, plain);
  hit(DON, 0); hit(KA, 500);
  want("both score", g.score, 2 * plain);
  open_body("1F10,", 0);
  hit(DON, 0); go(700);
  want("left alone: next", hit(DON, 1000), GOOD);
  go(2000);
  want("left alone: bad", g.bad, 0);
  want("left alone: missed", g.chart.notes[1].missed, 0);
  want("left alone: combo", g.combo, 2);
  open_body("F000,", 0);
  want("a press in its bad range", hit(DON, -90), NONE);
  open_body(T32("10F", Z29), 0);
  want("a late don, an Ad-Lib ahead", hit(DON, 101), GOOD);
  want("the Ad-Lib took it", state(1), GOOD);
  open_body(T32("F1", Z30), 0);
  hit(DON, 20);
  want("nearer the Ad-Lib", state(0) * 10 + state(1), 10);
  open_body(T32("F1", Z30), 0);
  hit(DON, 40);
  want("nearer the don", state(0) * 10 + state(1), 1);
  open_body(T32("F1", Z30), 0);
  hit(DON, 70);
  want("the don after it comes first", state(0) * 10 + state(1), 1);
  want("then the Ad-Lib", hit(DON, 72), OK);
  open_body(T32("1F", Z30), 0);
  hit(DON, 64);
  want("it hides the don before it", state(0) * 10 + state(1), 1);
  open_body("1F2F,", 1);
  go(2000);
  want("autoplay: good", g.good, 2);
  want("autoplay: Ad-Libs", g.adlib_good, 2);
  want("autoplay: combo", g.max_combo, 4);
  want("autoplay: score", g.score, 4 * g.base_good_score);
}

static void kadons(const char* iroha) {
  printf("KadonTests\n");
  open_body("G000,", 0);
  want("a don waits", hit(DON, 10), NONE);
  want("a ka completes it", hit(KA, 30), GOOD);
  want("judged at the first hit", g.last_offset_ms, 10);
  want("combo", g.combo, 1);
  open_body("G000,", 0);
  want("a ka waits", hit(KA, -40), NONE);
  want("a don completes it", hit(DON, -10), OK);
  open_body("G000,", 0);
  want("both in one frame", hit(BOTH, 0), GOOD);
  open_body("G000,", 0);
  hit(DON, 0); go(500);
  want("one colour alone: bad", g.bad, 1);
  want("one colour alone: missed", g.chart.notes[0].missed, 1);
  open_body("G000,", 0);
  hit(DON, 0);
  want("the same colour again", hit(DON, 10), NONE);
  want("not resolved", state(0), 0);
  open_body("G000,", 0);
  hit(DON, 0);
  want("a wait that ran out starts over", hit(KA, 60), NONE);
  want("and is completed", hit(DON, 70), OK);
  want("at its own first hit", g.last_offset_ms, 60);
  open_body("G000,", 0);
  want("a bad first hit is judged at once", hit(KA, 90), BAD);
  open_body("1G2G,", 1);
  want("it counts for the score", g.chart.total_hittable, 4);
  go(2000);
  want("autoplay hits it", g.good, 4);
  if (!iroha) return;
  static char text[1 << 20];
  char path[600];
  FILE* f = fopen(iroha, "rb");
  if (!f) { want("IrohaUta.txt opens", 0, 1); return; }
  const size_t n = fread(text, 1, sizeof text, f);
  fclose(f);
  snprintf(path, sizeof path, "%s/branch.tja", s_dir);
  f = fopen(path, "wb");
  fwrite(text, 1, n, f);
  fclose(f);
  for (int automatic = 0; automatic < 2; ++automatic) {
    const OtpvCallbacks cb = {act, NULL};
    game_fini(&g);
    game_init(&g, s_dir, NULL, NULL, cb);
    g.sel_song = 0;
    g.auto_play = automatic;
    for (int i = 0; i < g.songs[0].num_courses; ++i) if (g.songs[0].courses[i].course_id == 3) g.sel_course = i;
    start_song(&g);
    int kadon = 0;
    for (int i = 0; i < g.chart.note_count; ++i) kadon += g.chart.notes[i].kind == OTPV_NOTE_KADON;
    want("IrohaUta: Kadons", kadon, 4);
    if (!automatic)
      for (int i = 0; i < g.chart.note_count; ++i) {
        const OtpvNote* note = &g.chart.notes[i];
        if (note_is_long(note)) continue;
        const double t = note->time_ms;
        if (note->kind == OTPV_NOTE_KADON) {
          game_update(&g, 1.0f / 60.0f, t, 1, OTPV_BTN_SQUARE);
          game_update(&g, 1.0f / 60.0f, t + 10, 1, OTPV_BTN_L);
        } else {
          game_update(&g, 1.0f / 60.0f, t, 1, note_is_ka(note) ? OTPV_BTN_L : OTPV_BTN_SQUARE);
        }
      }
    go(g.chart.duration_ms + 1000);
    want(automatic ? "IrohaUta on auto: good" : "IrohaUta by hand: good", g.good, g.chart.total_hittable);
    want("IrohaUta: bad", g.bad, 0);
    want("IrohaUta: max combo", g.max_combo, g.chart.total_hittable);
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  mines();
  adlibs();
  kadons(argc > 2 ? argv[2] : NULL);
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
