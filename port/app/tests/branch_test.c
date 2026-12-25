// Branch routes, played by the game's own code (this file includes game.c for its statics).
//   (objects of gfx_soft skin stage otanim don3d branch songlib tja)
//   branch_test <empty folder for a chart> [<skin> <stage> <fonts> <folder for pictures>]
// The cases and the values wanted are upstream's: Tests/Finished/EditMode/BranchTests.cs,
// Tests/Finished/PlayMode/BranchLaneFlowTests.cs and TJAParser's LaneAlphaTests.cs.
#include "pictures.h"
#include "play_test.h"
#include "ui_font.h"

#define ROUTES "\n#N\n1000,\n#E\n2200,\n#M\n3434,\n#BRANCHEND\n"
#define LEAD "1111,\n0000,\n0000,"

static int s_history[16], s_decided;
static double s_value;

static void want_routes(const char* what, const char* expected) {
  char got[17] = {0};
  for (int i = 0; i < s_decided; ++i) got[i] = "NEM"[s_history[i]];
  const int ok = !strcmp(got, expected);
  printf("%s %-58s %s%s%s\n", ok ? "ok  " : "FAIL", what, got, ok ? "" : " want ", ok ? "" : expected);
  s_fail |= !ok;
}

// A chart ready to be played, with nothing decided.
static void open_branches(const char* headers, const char* body, int automatic) {
  open_chart(headers, body, automatic);
  s_decided = 0;
}
static void go(double ms, unsigned press) {
  const int before = p1->branch.next_event;
  game_update(&g, 1.0f / 60.0f, ms, 1, press);
  for (int i = before; i < p1->branch.next_event; ++i)
    if (p1->chart.events[i].kind == OTPV_EVENT_BRANCH && s_decided < 16)
      s_history[s_decided++] = p1->chart.branches[p1->chart.events[i].branch].selected;
  s_value = p1->branch.last_value;
}
static double chart_end(void) { return p1->chart.duration_ms + 1000.0; }
static void play(double step) {
  for (double t = -2000.0; t < chart_end(); t += step) go(t, 0);
  go(chart_end(), 0);
}
static double decision(int branch) {
  for (int i = 0; i < p1->chart.event_count; ++i)
    if (p1->chart.events[i].kind == OTPV_EVENT_BRANCH && p1->chart.events[i].branch == branch)
      return (p1->chart.events[i].time_ms - p1->chart.offset_ms) / 1000.0;
  return 1e9;
}
static const OtpvNote* on_route(int route) {
  for (int i = 0; i < p1->chart.note_count; ++i)
    if (p1->chart.notes[i].branch == 0 && p1->chart.notes[i].route == route) return &p1->chart.notes[i];
  return NULL;
}
static double alpha_at(double s) { return branch_lane_alpha_at(&p1->chart, s * 1000.0); }

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);

// Pictures of the lane through a level up and a level down, over the chart's own BGIMAGE (back.png in
// the chart's folder), and with #LANE_ALPHA.
static void pictures(const char* out) {
  open_branches("BGIMAGE:back.png\n",
             "1122,\n#BRANCHSTART p,-1,0\n#N\n1000,\n#E\n2000,\n#M\n3040,\n#BRANCHEND\n1212,\n1212,\n"
             "#BRANCHSTART p,0,101\n#N\n1000,\n#E\n2211,\n#M\n3000,\n#BRANCHEND\n#LANE_ALPHA 50 0\n1212,\n1212,", 1);
  static const int at[] = {1900, 2050, 2116, 2180, 2232, 2600, 3330, 4050, 4180, 4600, 8180, 8600, 11000};
  double t = 0.0;
  for (int i = 0; i < (int)(sizeof at / sizeof *at); ++i) {
    for (; t < at[i]; t += 1000.0 / 60) go(t, 0);
    go(at[i], 0);
    char path[600];
    snprintf(path, sizeof path, "%s/lane_%05d.png", out, at[i]);
    game_prepare(&g);
    gfx_soft_clear(OTPV_RGB(18, 22, 42));
    game_render(&g);
    if (!gfx_soft_save_png(path)) printf("cannot write %s\n", path);
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  pictures_at_once();  // nothing of it is left to a thread

  printf("RoutesShareStartAndRestoreTiming, EachRouteReadsItsOwnBalloonList\n");
  const char* timing = "7008,\n#BRANCHSTART p,50,80\n#N\n#BPMCHANGE 240\n#SCROLL 2\n#MEASURE 3/4\n#DELAY 0.25\n"
                       "#BARLINEOFF\n7008,\n#E\n7008,\n#M\n7008,\n#BRANCHEND\n7008,";
  open_branches("BALLOON:2,3,4\n", timing, 1);
  want("normal route: time", on_route(0)->time_ms, 2250);
  want("normal route: bpm", on_route(0)->bpm, 240);
  want("normal route: scroll", on_route(0)->scroll, 2);
  want("expert route: time", on_route(1)->time_ms, 2000);
  want("expert route: bpm", on_route(1)->bpm, 120);
  want("master route: time", on_route(2)->time_ms, 2000);
  want("balloons N", on_route(0)->balloon_hits, 3);
  want("balloons E", on_route(1)->balloon_hits, 5);
  want("balloons M", on_route(2)->balloon_hits, 5);
  want("after the branch: time", p1->chart.notes[p1->chart.note_count - 1].time_ms, 4000);
  want("after the branch: balloon", p1->chart.notes[p1->chart.note_count - 1].balloon_hits, 4);
  open_branches("BALLOONNOR:10,20,23\nBALLOONEXP:11,21,24\nBALLOONMAS:12,22,25\n",
             "7008,\n#BRANCHSTART p,50,80\n#N\n7008,\n#E\n7008,\n#M\n7008,\n#BRANCHEND\n7008,", 1);
  want("lists: common", p1->chart.notes[0].balloon_hits, 10);
  want("lists: N", on_route(0)->balloon_hits, 20);
  want("lists: E", on_route(1)->balloon_hits, 21);
  want("lists: M", on_route(2)->balloon_hits, 22);
  want("lists: common, after", p1->chart.notes[p1->chart.note_count - 1].balloon_hits, 23);
  want("no judged note: 良 is worth", p1->base_good_score, 1000000);

  printf("LevelHold\n");
#define BACK "0000,\n0000,\n#BRANCHSTART p,101,102" ROUTES
  open_branches("", LEAD "\n#BRANCHSTART p,50,80\n#N\n1000,\n#E\n2200,\n#M\n#LEVELHOLD\n3434,\n#BRANCHEND\n" BACK, 1);
  play(1000.0 / 60);
  want_routes("in the route chosen, it stays", "MM");
  open_branches("", LEAD "\n#BRANCHSTART p,50,80\n#N\n#LEVELHOLD\n1000,\n#E\n2200,\n#M\n3434,\n#BRANCHEND\n" BACK, 1);
  play(1000.0 / 60);
  want_routes("in a route not chosen, nothing", "MN");
  open_branches("", "1111,\n#LEVELHOLD\n0000,\n0000,\n#BRANCHSTART p,50,80" ROUTES, 1);
  play(1000.0 / 60);
  want_routes("before the first decision, Normal is kept", "N");
  open_branches("", "1111,\n0000,\n#LEVELHOLD\n0000,\n#BRANCHSTART p,50,80" ROUTES, 1);
  play(1000.0 / 60);
  want_routes("at the decision's own time it comes first", "N");
  open_branches("", LEAD "\n#BRANCHSTART p,50,80\n#LEVELHOLD" ROUTES BACK, 1);
  play(1000.0 / 60);
  want_routes("between #BRANCHSTART and #N it holds from there", "MM");

  printf("Decision times\n");
  open_branches("", "0000,\n0000,\n#BARLINEOFF\n0000,\n#BRANCHSTART p,50,80\n#N\n1000,\n#E\n2000,\n#M\n#BARLINEOFF\n#SCROLL 2\n,\n#BRANCHEND", 1);
  want("the last bar line, hidden or not", decision(0), 4);
  open_branches("OFFSET:1\n", "#BRANCHSTART p,50,80" ROUTES, 1);
  want("no bar line before it", decision(0), -3);
  open_branches("", "1111,\n#BRANCHSTART p,50,80\n#N\n1000,\n#E\n2000,\n#M\n#MEASURE 2/4\n3000,\n3000,\n#BRANCHSTART p,50,80" ROUTES, 1);
  want("the latest bar line of any route", decision(1), 3);
#define ROLL "1111,\n0000,\n0500,\n0800,\n#BRANCHSTART "
  open_branches("", ROLL "r,1,2" ROUTES, 1);
  want("r waits for a roll's end", decision(0), 6.5);
  open_branches("", ROLL "rb,1,2" ROUTES, 1);
  want("rb too", decision(0), 6.5);
  open_branches("", ROLL "p,1,2" ROUTES, 1);
  want("p does not", decision(0), 6);
  open_branches("", "5008,\n0000,\n0000,\n#BRANCHSTART r,1,2" ROUTES, 1);
  want("a roll that ended before that bar line", decision(0), 4);

  printf("Conditions\n");
#define FORCED LEAD "\n#BRANCHSTART p,-1,101" ROUTES "0000,\n#BRANCHSTART p,101,102" ROUTES
  for (int automatic = 0; automatic < 2; ++automatic) {
    open_branches("", FORCED, automatic);
    play(1000.0 / 60);
    want_routes(automatic ? "unreachable thresholds, autoplay" : "unreachable thresholds, no input", "EN");
  }
  open_branches("", "5008,\n0000,\n0000,\n#BRANCHSTART r,3,5" ROUTES, 0);
  for (int i = 0; i < 5; ++i) go(100, i & 1 ? OTPV_BTN_L : OTPV_BTN_SQUARE);
  go(4000, 0);
  want_routes("five drumroll hits", "M");
  want("the value it measured", s_value, 5);
  open_branches("", LEAD "\n#BRANCHSTART p,50,80" ROUTES, 0);
  go(0, OTPV_BTN_SQUARE); go(500, OTPV_BTN_SQUARE); go(1000, OTPV_BTN_SQUARE);
  go(4000, 0);
  want_routes("three of four hit", "E");
  want("p", s_value, 75);
  open_branches("", LEAD "\n#BRANCHSTART p,50,80,l" ROUTES, 0);
  go(0, OTPV_BTN_SQUARE); go(500, OTPV_BTN_SQUARE); go(1000, OTPV_BTN_SQUARE);
  go(4000, 0);
  want_routes("the same with l: 75 < 80", "M");

  printf("UnselectedNotesCannotConsumeInputMissOrInflateScore\n");
  open_branches("", LEAD "\n#BRANCHSTART p,50,80" ROUTES, 0);
  go(4000, 0);
  go(6000, OTPV_BTN_L);
  want("a ka where only the unplayed route has one: good", p1->good, 0);
  go(6000, OTPV_BTN_SQUARE);
  want("the played route's don: good", p1->good, 1);
  const int score = p1->score;
  go(8900, 0);
  want("good", p1->good, 1);
  want("bad", p1->bad, 4);
  want("score", p1->score, 125000);
  want("score, before the end", score, 125000);

  printf("ConsecutiveBranchesAndCoarseAutoplayMatchSmallSteps\n");
#define BLOCK "\n#N\n1000,\n1000,\n#E\n2000,\n2000,\n#M\n1100,\n0000,"
  open_branches("", LEAD "\n#BRANCHSTART p,50,80" BLOCK "\n#BRANCHSTART p,50,80" BLOCK, 1);
  go(chart_end(), 0);
  want_routes("one step", "MM");
  int active = 0;
  for (int i = 0; i < p1->chart.note_count; ++i) active += branch_active(&p1->chart, p1->chart.notes[i].branch, p1->chart.notes[i].route);
  want("good: every note played", p1->good, active);
  want("bad", p1->bad, 0);
  const int coarse = p1->score;
  open_branches("", LEAD "\n#BRANCHSTART p,50,80" BLOCK "\n#BRANCHSTART p,50,80" BLOCK, 1);
  play(1000.0 / 120);
  want_routes("small steps", "MM");
  want("the same score", p1->score, coarse);

  printf("DecisionsKeepCountingAndASectionOnAnyRouteResets\n");
#define EMPTY "\n#BRANCHEND\n0000,\n0000,\n#BRANCHSTART p,50,80" ROUTES
  open_branches("", LEAD "\n#BRANCHSTART p,50,80\n#N\n0000,\n#E\n0000,\n#M\n0000," EMPTY, 1);
  play(1000.0 / 60);
  want_routes("counts carry over a decision", "MM");
  open_branches("", LEAD "\n#BRANCHSTART p,50,80\n#N\n#SECTION\n0000,\n#E\n0000,\n#M\n1000," EMPTY, 1);
  play(1000.0 / 60);
  want_routes("a #SECTION on an unplayed route clears them", "MN");

  printf("ARollStaysOnItsRouteAcrossTheOthers\n");
  open_branches("", "#BRANCHSTART p,50,80\n#N\n5000,\n#E\n0008,", 1);
  want("notes", p1->chart.note_count, 1);
  want("its route", p1->chart.notes[0].route, 0);
  want("it runs to #END", p1->chart.notes[0].end_ms, 2000);

  printf("CommonMeasuresRestoreNormalLabelAndBackground\n");
#define ONE "\n#N\n1000,\n#E\n2000,\n#M\n3000,\n#BRANCHEND\n"
  open_branches("", "0000,\n#BRANCHSTART p,-1,0" ONE "0000,\n0000,\n#BRANCHSTART p,0,101" ONE "0000,", 1);
  const double at[] = {1000, 2100, 3900, 4100, 7900, 8100, 9900, 10100};
  const int shown[] = {0, 2, 2, 0, 0, 1, 1, 0};
  for (int i = 0; i < 8; ++i) {
    char what[64];
    go(at[i], 0);
    snprintf(what, sizeof what, "the lane at %.1f s", at[i] / 1000);
    want(what, p1->lane_route, shown[i]);
  }

  printf("LaneAlphaTests\n");
  open_branches("", "1000,\n#LANE_ALPHA 0 100\n1000,\n#LANE_ALPHA 100% -500\n1000,\n#LANE_ALPHA 101\n1000,", 1);
  want("before", alpha_at(1.9), 1);
  want("half way", alpha_at(2.05), 0.5);
  want("faded", alpha_at(3), 0);
  want("fading up to the command", alpha_at(3.75), 0.5);
  want("after", alpha_at(4), 1);
  want("an unreadable one is dropped", p1->chart.lane_alpha_count, 2);

  // The servers' own hashes of charts with branches check the numbers themselves (tja_golden.py --served).
  printf("The notes turned by random, as a replay names them\n");
  open_branches("", "#BRANCHSTART p,50,80\n#N\n1212121212121212,\n1212,\n#E\n2222222222222222,\n1111,\n#M\n1122112211221122,\n1221,\n#BRANCHEND\n1212,", 1);
  p1->opt_random = 2;
  apply_modifiers(&g, p1);
  submit_play(&g, p1, 0, 0);
  {
    const OtpvNote* by_place[256] = {0};
    int turned = 0, named = 0, rising = 1, placed = 0, own_order = 1;
    for (int i = 0; i < p1->chart.note_count; ++i) {
      const OtpvNote* n = &p1->chart.notes[i];
      if (n->number >= 0 && n->number < 256 && !by_place[n->number]) { by_place[n->number] = n; ++placed; }
      own_order &= n->number == i;
      turned += n->kind != n->plain_kind;
    }
    for (int i = 0; i < s_turned_count; ++i) {
      named += by_place[s_turned[i]] && by_place[s_turned[i]]->kind != by_place[s_turned[i]]->plain_kind;
      rising &= i == 0 || s_turned[i] > s_turned[i - 1];
    }
    for (int i = 1; i < placed; ++i) rising &= by_place[i]->time_ms >= by_place[i - 1]->time_ms;
    want("every note has a place", placed, p1->chart.note_count);
    want("not the port's own order", own_order, 0);
    want("the inputs go with it", s_recorded, 1);
    want("some are turned", turned > 0, 1);
    want("all of them are named", named, turned);
    want("and no other", s_turned_count, turned);
    want("in upstream's order", rising, 1);
  }

  if (argc > 5) {
    char path[600];
    skin_set_root(argv[2]);
    don3d_shutdown();
    don3d_set_root(argv[2]);
    stage_set_root(argv[3]);
    snprintf(path, sizeof path, "%s/ui.ttf", argv[4]);
    gfx_font_load(GFX_FONT_UI, path);
    snprintf(path, sizeof path, "%s/title.ttf", argv[4]);
    gfx_font_load(GFX_FONT_TITLE, path);
    snprintf(path, sizeof path, "%s/zh.ttf", argv[4]);
    gfx_font_load(GFX_FONT_ZH, path);
    snprintf(path, sizeof path, "%s/faces.bin", argv[4]);
    ui_font_load_table(path);
    pictures(argv[5]);
  }
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
