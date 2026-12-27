// What the backdrop draws of its files, and when (stage.c), by what upstream's tests expect (DancerTests,
// StageBandTests). The draws are taken down here in place of being drawn.
//   stage_test <empty folder> <stage dir>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/otanim.h"

typedef struct { const Otanim* of; int clip; double seconds; float x, y, alpha, shade; } Drawn;
static Drawn s_drawn[512];
static int s_count;
static void take_down(Otanim* a, int clip, double seconds, float x, float y, float w, float h, float alpha, float shade, const float (*cuts)[4], int ncuts) {
  (void)w, (void)h, (void)cuts, (void)ncuts;
  if (a && alpha > 0.0f && s_count < 512) s_drawn[s_count++] = (Drawn){a, clip, seconds, x, y, alpha, shade};
}
#define otanim_draw_clip take_down
#include "../src/stage.c"

static int s_fail;
static void want(const char* what, double got, double expected) {
  if (fabs(got - expected) < 1e-4) return;
  printf("FAIL %s: %g (want %g)\n", what, got, expected);
  s_fail = 1;
}

// ---------------------------------------------------------------- the troupe

static void troupe(int frames, int dance, int leave, int lead_first, int movie) {
  g_dn_members = movie ? 1 : 5;
  for (int i = 0; i < 5; ++i) g_dn_frames[i] = frames, g_dn_leave[i] = leave;
  g_dn_dance = dance;
  g_dn_least = lead_first ? 1 : 3;
  dn_restart();
}
static void they(const char* what, int a, int b, int c, int d, int e) {
  const int expected[5] = {a, b, c, d, e};
  for (int i = 0; i < 5; ++i) want(what, dn_frame_of(i), expected[i]);
}
static double troupe_at_100(void) {
  troupe(800, 80, 720, 0, 0);
  dn_advance(0, 150);
  dn_advance(0.7, 150);
  return 0.7;
}

static void dancers(void) {
  troupe(800, 80, 720, 0, 0);
  dn_advance(10, 150);
  they("on stage from the start", 0, 0, 0, -1, -1);
  dn_advance(10.495, 150);
  they("hopping in", 79, 79, 79, -1, -1);
  dn_advance(10.505, 150);
  they("landed", 80, 80, 80, -1, -1);
  dn_advance(17.005, 150);
  want("the dance loops without the hop", dn_frame_of(0), 90);
  for (double bpm = 75; bpm <= 300; bpm *= 2) {
    troupe(800, 80, 720, 1, 0);
    dn_assemble(2);
    dn_advance(0, bpm);
    dn_advance(0.25, bpm);
    want("half a second in at any tempo", dn_frame_of(1), 40);
    double time = 1;
    dn_advance(time, bpm);
    dn_assemble(1);
    for (int i = 0; i < 10000 && dn_frame_of(1) < 720; ++i) dn_advance(time += 0.001, bpm);
    dn_advance(time + 0.25, bpm);
    want("and out", dn_frame_of(1), 760);
    dn_advance(time + 0.501, bpm);
    want("gone", dn_frame_of(1), -1);
    want("the lead stays", dn_frame_of(0) >= 80, 1);
  }
  double t = troupe_at_100();
  dn_assemble(4);
  dn_advance(t + 0.095, 150);
  they("the fourth waits for the phrase", 109, 109, 109, -1, -1);
  dn_advance(t + 0.605, 150);
  they("and joins on the shared frame", 160, 160, 160, 160, -1);
  dn_advance(t + 1.505, 150);
  dn_assemble(3);
  dn_advance(t + 2.195, 150);
  want("leaving, it finishes the phrase", dn_frame_of(3), 319);
  dn_advance(t + 2.305, 150);
  want("then goes", dn_frame_of(3), 736);
  t = troupe_at_100();
  dn_assemble(5);
  dn_advance(t + 0.3, 150);
  want("the fifth is on its way", dn_frame_of(4), 32);
  dn_assemble(3);
  they("lost before it lands", 130, 130, 130, -1, -1);
  // No way in: there from the start, or on a phrase.
  troupe(380, 0, 380, 1, 0);
  dn_advance(0, 150);
  want("no way in", dn_frame_of(0), 0);
  dn_advance(1.005, 150);
  dn_assemble(2);
  want("earned amid a phrase", dn_frame_of(1), -1);
  dn_advance(1.605, 150);
  want("there on the next", dn_frame_of(1), 160);
  // The way out of each may start elsewhere (memberLeave).
  troupe(480, 80, 400, 1, 0);
  g_dn_leave[1] = 240;
  dn_assemble(2);
  dn_advance(0, 150);
  dn_advance(0.5 + 1.75, 150);
  want("the lead dances on", dn_frame_of(0), 255);
  want("its fellow is round again", dn_frame_of(1), 95);
}

// ---------------------------------------------------------------- the play

static int count(int file, int clip) {
  int n = 0;
  for (int i = 0; i < s_count; ++i) n += s_drawn[i].of == g_files[file] && (clip < 0 || s_drawn[i].clip == clip);
  return n;
}
static const Drawn* one(int file, int is) {
  static const Drawn NONE;
  for (int i = 0; i < s_count; ++i)
    if (s_drawn[i].of == g_files[file] && g_for[file][s_drawn[i].clip] == is) return &s_drawn[i];
  return &NONE;
}
static void show(StageView* v, double now, float clear, int full) {
  s_count = 0;
  v->now = now;
  v->song = now;
  v->is_clear = clear > 0;
  v->clear_alpha = clear;
  v->gauge_full = full;
  stage_draw(v);
}

static uint32_t taken(void) {
  uint32_t all = 0;
  for (int i = 0; i < FILES; ++i) all += g_files[i] ? otanim_texture_bytes(g_files[i]) : 0;
  return all;
}

static void play(const char* root) {
  stage_set_root(root);
  StagePlan plan;
  stage_choose_here(NULL, 0, STAGE_SINGLE, 0, &plan);
  stage_use(&plan);
  StageView v = {.running = 1, .bpm = 150, .header_shade = 1};
  show(&v, 1000, 0, 0);
  want("every file is there", g_files[FILE_HEADER] && g_files[FILE_SCENE] && g_files[FILE_CLEAR] && g_files[FILE_DANCERS + 4] && g_files[FILE_FOOTER] && g_files[FILE_CROWD] && g_files[FILE_RENDA], 1);
  want("the bands start at 0", one(FILE_HEADER, FOR_NORMAL)->seconds, 0);
  want("a scene", count(FILE_SCENE, -1), 1);
  want("no clear one yet", count(FILE_CLEAR, -1), 0);
  want("nothing was thrown", count(FILE_RENDA, -1), 0);
  want("no crowd", count(FILE_CROWD, -1), 0);

  show(&v, 1010.1, 0.4f, 0);
  want("the clear scene starts as the line is crossed", one(FILE_CLEAR, FOR_CLEAR)->seconds, 0);
  want("fading in", one(FILE_CLEAR, FOR_CLEAR)->alpha, 0.4);
  want("over the other", count(FILE_SCENE, -1), 1);
  want("the header's own keeps the header's time", one(FILE_HEADER, FOR_CLEAR)->seconds, plan.sync_clear ? 10.1 : 0);
  show(&v, 1010.5, 1, 0);
  want("then it runs", one(FILE_CLEAR, FOR_CLEAR)->seconds, 0.4);
  want("alone", count(FILE_SCENE, -1), 0);
  show(&v, 1020, 0, 0);
  want("gone below the line", count(FILE_CLEAR, -1), 0);
  show(&v, 1021, 0.1f, 0);
  want("starts over", one(FILE_CLEAR, FOR_CLEAR)->seconds, 0);

  // The crowd: at a full gauge, by the song's beats, and out by its release.
  show(&v, 1022, 1, 1);
  want("the crowd is there at once", one(FILE_CROWD, FOR_FULL)->alpha, 1);
  want("from its start", one(FILE_CROWD, FOR_FULL)->seconds, 0);
  show(&v, 1022.4, 1, 1);
  want("a beat on", one(FILE_CROWD, FOR_FULL)->seconds, 1);
  show(&v, 1022.5, 1, 0);
  want("it leaves", count(FILE_CROWD, -1) == 1 && one(FILE_CROWD, FOR_RELEASE)->of != NULL, 1);
  show(&v, 1030, 1, 0);
  show(&v, 1030.1, 1, 0);
  want("and is gone", count(FILE_CROWD, -1), 0);

  // A drumroll's hits, at most one a frame, each within its clip's spread, for as long as the clip lasts.
  for (int i = 0; i < 40; ++i) {
    show(&v, 1040 + i / 60.0, 1, 0);
    stage_renda_hit(0);
    stage_renda_hit(0);
  }
  show(&v, 1040 + 40 / 60.0, 1, 0);
  want("a hit a frame", count(FILE_RENDA, -1), 40);
  float reach = 0;
  for (int i = 0; i < s_count; ++i)
    if (s_drawn[i].of == g_files[FILE_RENDA]) reach = fmaxf(reach, fabsf(s_drawn[i].x - WHOLE_AREA.x));
  want("within the spread", reach > 0 && reach <= plan.spread[0][0] * 0.5f, 1);
  show(&v, 1050, 1, 0);
  want("all over", count(FILE_RENDA, -1), 0);

  // Judged notes, where the set has chibi: here the drumroll's clips stand for them.
  stage_judged(0, 0, 150);
  g_files[FILE_CHIBI] = g_files[FILE_RENDA];
  for (int i = 0; i < OTANIM_MOST_CLIPS; ++i) g_for[FILE_CHIBI][i] = i ? FOR_GOOD : FOR_BAD;
  g_files[FILE_RENDA] = NULL;
  stage_judged(0, 1, 240);
  show(&v, 1050.25, 1, 0);
  want("a miss", count(FILE_CHIBI, 0), 1);
  want("at the song's tempo", one(FILE_CHIBI, FOR_BAD)->seconds, 0.5);
  stage_judged(0, 0, 0);
  show(&v, 1050.5, 1, 0);
  want("a hit", count(FILE_CHIBI, -1) - count(FILE_CHIBI, 0), 1);
  want("without one, as it is", one(FILE_CHIBI, FOR_GOOD)->seconds, 0.25);

  stage_restart();
  show(&v, 1060, 0, 0);
  want("restarted, the bands start over", one(FILE_HEADER, FOR_NORMAL)->seconds, 0);
  want("and nothing is in the air", count(FILE_CHIBI, -1), 0);
  want("the same plan keeps its files", (stage_use(&plan), g_made), FILES);

  // What the player's Don wears comes off the backdrop, of which every picture that is not small gets smaller.
  const uint32_t whole = taken();
  want("measured as it is", g_wants >= whole && g_wants - whole < 4096, 1);
  stage_leave(1);
  want("there is room beside a small look", g_made, FILES);
  stage_leave(TEXTURES_MOST - (whole > TEXTURES_LEAST ? whole : TEXTURES_LEAST) + (1u << 20));
  want("beside a large one it is read anew", whole > TEXTURES_LEAST + (1u << 20) ? g_made : 0, 0);
  g_most = whole / 2;
  stage_shutdown();
  show(&v, 1065, 0, 0);
  want("and takes no more than it may", taken() <= whole / 2 + whole / 50 && taken() > whole / 3, 1);
  want("all of it still there", g_files[FILE_HEADER] && g_files[FILE_SCENE] && g_files[FILE_DANCERS + 4] && g_files[FILE_FOOTER], 1);
  stage_leave(0);
  want("the plain Don's gives it back", g_made == 0 && g_most == TEXTURES_MOST, 1);
  show(&v, 1066, 0, 0);
  want("whole again", taken(), whole);
  stage_leave(200u << 20);
  want("some is always left", g_most, TEXTURES_LEAST);
  stage_leave(0);
  StagePlan dan;
  stage_choose_here(NULL, 0, STAGE_DAN, 0, &dan);
  stage_use(&dan);
  want("another lets them go", g_made, 0);
  show(&v, 1070, 1, 1);
  want("the dojo has no troupe, clear or crowd", g_files[FILE_DANCERS] || g_files[FILE_CLEAR] || g_files[FILE_CROWD] || g_files[FILE_RENDA], 0);
  want("its scene stays", count(FILE_SCENE, -1), 1);
  want("its header has five layers", count(FILE_HEADER, -1), 5);
  stage_shutdown();
}

// Play.Double: two headers, each with its own player, and what each one's drumrolls throw.
static const Drawn* at_y(int file, int is, float y) {
  for (int i = 0; i < s_count; ++i)
    if (s_drawn[i].of == g_files[file] && g_for[file][s_drawn[i].clip] == is && s_drawn[i].y == y) return &s_drawn[i];
  return NULL;
}
static void play_two(const char* root) {
  stage_set_root(root);
  StagePlan plan;
  stage_choose_here(NULL, 0, STAGE_DOUBLE, 0, &plan);
  want("two lanes have no scene, dancers, stand or crowd", plan.two && plan.sets[STAGE_HEADER][0] && plan.sets[STAGE_RENDA][0] && !plan.sets[STAGE_SCENE][0] &&
       !plan.sets[STAGE_CLEAR][0] && !plan.members && !plan.sets[STAGE_FOOTER][0] && !plan.sets[STAGE_CROWD][0], 1);
  stage_use(&plan);
  StageView v = {.running = 1, .bpm = 150, .header_shade = 1, .two = 1, .below = {1, 0.4f, 0.55f}};
  show(&v, 1000, 0, 0);
  const float upper = HEADER_AREA.y, lower = HEADER_AREA.y + 402;  // 804 of the design
  want("the upper header", at_y(FILE_HEADER, FOR_NORMAL, upper) != NULL && !at_y(FILE_HEADER, FOR_CLEAR, upper), 1);
  want("the lower one clears by itself", at_y(FILE_HEADER, FOR_CLEAR, lower) ? at_y(FILE_HEADER, FOR_CLEAR, lower)->alpha : -1, 0.4);
  want("nothing else", count(FILE_HEADER, -1), s_count);
  v.below.clear_alpha = 0, v.below.is_clear = 0;
  show(&v, 1010, 1, 1);
  want("the upper one, too", at_y(FILE_HEADER, FOR_CLEAR, upper) != NULL && !at_y(FILE_HEADER, FOR_CLEAR, lower), 1);
  want("a full gauge brings nobody", count(FILE_HEADER, -1), s_count);
  stage_renda_hit(1);
  stage_renda_hit(1);
  show(&v, 1010.01, 0, 0);
  want("a roll of the lower lane", count(FILE_RENDA, -1), 1);
  stage_renda_hit(0);
  stage_renda_hit(1);
  show(&v, 1010.03, 0, 0);
  want("and of both in one frame", count(FILE_RENDA, -1), 3);
  int high = 0, low = 0;  // they reach 40 px of their places at most, which are 402 apart
  for (int i = 0; i < s_count; ++i) {
    if (s_drawn[i].of != g_files[FILE_RENDA]) continue;
    high += fabsf(s_drawn[i].y - RENDA_AREAS[0].y) <= plan.spread[0][1];
    low += fabsf(s_drawn[i].y - RENDA_AREAS[1].y) <= plan.spread[0][1];
  }
  want("each about its own lane", high == 1 && low == 2, 1);
  // A set with a header of 2P's own.
  g_files[FILE_HEADER_2P] = g_files[FILE_RENDA];
  for (int i = 0; i < OTANIM_MOST_CLIPS; ++i) g_for[FILE_HEADER_2P][i] = FOR_NORMAL;
  g_files[FILE_RENDA] = NULL;
  show(&v, 1020, 0, 0);
  want("2P's own header takes the place of the other", at_y(FILE_HEADER_2P, FOR_NORMAL, lower) && !at_y(FILE_HEADER, FOR_NORMAL, lower) && at_y(FILE_HEADER, FOR_NORMAL, upper), 1);
  stage_shutdown();
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  dancers();
  play(argv[2]);
  play_two(argv[2]);
  puts(s_fail ? "FAILED" : "all is well");
  return s_fail;
}
