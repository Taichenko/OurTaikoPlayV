// Which backdrop a play gets, on every way there is to it: chosen at song select, switched to from practice and back,
// after practice was left, and after a loading that was left before its backdrop had been chosen.
//   stage_flow_test <empty folder> <stage dir>
// Upstream: Tests' StageFlowTests.cs (AFoldersScenePresetIsForTheSongsOpenedFromIt).
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/stage.h"
#include "../src/stage_downloads.h"

static StagePlan s_plan;  // what the play screen was last given
static int s_late;        // so many frames more a choice that is made is not yet seen to be
static void keep_plan(const StagePlan* plan) {
  s_plan = *plan;
  stage_use(plan);
}
static int done_late(StagePlan* plan) {
  if (s_late > 0) return --s_late, 0;
  return stage_choose_done(plan);
}
#define stage_use keep_plan
#define stage_choose_done done_late
#include "play_test.h"
#include "../src/second_demo.h"

static void write_text(const char* name, const char* text) {
  char path[700];
  snprintf(path, sizeof path, "%s/%s", s_dir, name);
  for (char* at = path + strlen(s_dir) + 1; (at = strchr(at, '/')); ++at) {
    *at = 0;
    mkdir(path, 0777);
    *at = '/';
  }
  FILE* f = fopen(path, "wb");
  if (!f) { printf("cannot write %s\n", path); exit(2); }
  fputs(text, f);
  fclose(f);
}

static void write_song(const char* name, const char* title, const char* header) {
  char text[400];
  snprintf(text, sizeof text, "TITLE:%s\nBPM:240\n%sCOURSE:Oni\nLEVEL:5\n#START\n1111,\n1111,\n1111,\n1111,\n1111,\n1111,\n#END\n", title, header);
  write_text(name, text);
}

static void press(uint32_t button) {
  g.voice_playing = 0;
  game_update(&g, 1.f / 60, 0, 0, button);
  // For the threads: song select too stays until its curtain has been read.
  if (g.screen == OTPV_SCREEN_LOADING || g.cover || (g.screen == OTPV_SCREEN_SELECT && g.select_phase == 3)) usleep(200);
}
static void frames(int n) {
  while (n-- > 0) press(0);
}
static int until(OtpvScreen screen) {
  for (int i = 0; i < 6000 && (g.screen != screen || g.cover || g.intro_curtain || (screen == OTPV_SCREEN_PLAY && !g.song_running)); ++i) press(0);
  return g.screen == screen;
}

static int folder_of(const char* title) {
  for (int f = 0; f < g.folder_count; ++f)
    if (!strcmp(g.folders[f].title, title)) return f;
  return -1;
}
// From Entry's board on, as one who chose it finds song select.
static void enter(int practice) {
  game_fini(&g);
  char songs[600];
  snprintf(songs, sizeof songs, "%s/songs", s_dir);
  const OtpvCallbacks cb = {act, NULL};
  game_init(&g, songs, NULL, NULL, cb);
  g.practice_mode = practice;
  g.cover = 0;
  enter_select(&g, -1);
  frames(30);
}
static int at_song(const char* title) {
  const WheelBoard* b = wheel_focus(&g.wheel);
  return b->kind == WHEEL_SONG && !strcmp(g.songs[b->song].title, title);
}
// The folder's, and before it those it is in.
static void open_folder(int f) {
  if (g.folders[f].parent >= 0) open_folder(g.folders[f].parent);
  for (int i = 0; i < 40 && (wheel_focus(&g.wheel)->kind != WHEEL_FOLDER || wheel_focus(&g.wheel)->folder != f); ++i) press(OTPV_BTN_RIGHT), frames(20);
  press(OTPV_BTN_CIRCLE);
  frames(80);
}
static void decide(const char* title) {
  for (int i = 0; i < 40 && !at_song(title); ++i) press(OTPV_BTN_RIGHT), frames(20);
  if (!at_song(title)) printf("FAIL no board of %s\n", title), exit(1);
  press(OTPV_BTN_CIRCLE);
  frames(60);
  for (int i = 0; i < 6 && p1->diff_focus < 3; ++i) press(OTPV_BTN_RIGHT), frames(5);
  for (int i = 0; i < 6 && g.screen == OTPV_SCREEN_SELECT; ++i) press(OTPV_BTN_CIRCLE), frames(10);
}
static void choose_row(PauseRow row) {
  if (!g.pause.open) press(OTPV_BTN_START);
  frames(30);
  for (int i = 0; i < 40 && g.pause.focus != row; ++i) press((int)g.pause.focus > (int)row ? OTPV_BTN_UP : OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE);
  frames(45);
}
// Whether the play's backdrop has the header and the scene of that set, and is a play of the mode.
static int plays_on(const char* set, int practice) {
  const int good = until(OTPV_SCREEN_PLAY) && g.practice_mode == practice && !strcmp(s_plan.sets[STAGE_HEADER], set) && !strcmp(s_plan.sets[STAGE_SCENE], set);
  if (!good) printf("     screen %d, practice %d, header %s, scene %s\n", g.screen, g.practice_mode, s_plan.sets[STAGE_HEADER], s_plan.sets[STAGE_SCENE]);
  return good;
}
// The parts that are the preset's: what it leaves out is drawn.
static int same_parts(const StagePlan* a, const StagePlan* b) {
  int same = a->two == b->two && a->clear_none == b->clear_none;
  for (int part = 0; part < STAGE_PARTS; ++part) same &= !strcmp(a->sets[part], b->sets[part]);
  return same;
}

static void switching(const char* title, const char* set) {
  char what[120];
  enter(0);
  open_folder(folder_of("Inner"));
  decide(title);
  snprintf(what, sizeof what, "%s played at once: %s", title, set);
  want(what, plays_on(set, 0), 1);
  const StagePlan direct = s_plan;

  enter(1);
  open_folder(folder_of("Inner"));
  decide(title);
  want("practice has its own", plays_on("practice", 1), 1);
  for (int round = 0; round < 3; ++round) {
    choose_row(PAUSE_MODE);
    snprintf(what, sizeof what, "%s switched to from practice: %s", title, set);
    want(what, plays_on(set, 0), 1);
    want("part for part as played at once", same_parts(&s_plan, &direct), 1);
    choose_row(PAUSE_MODE);
    want("and practice has its own again", plays_on("practice", 1), 1);
  }
  // Practice left for the songs, which stay practice's; normal play is another visit from Entry.
  choose_row(PAUSE_BACK);
  want("back at the songs", until(OTPV_SCREEN_SELECT), 1);
  g.practice_mode = 0;
  frames(30);
  decide(title);
  want("played after practice was left", plays_on(set, 0) && same_parts(&s_plan, &direct), 1);
  choose_row(PAUSE_RESTART);
  want("and begun again", plays_on(set, 0) && same_parts(&s_plan, &direct), 1);
}

static void pictures_kept(void) {
  enter(0);
  g.settings.picture = 0;
  open_folder(folder_of("Inner"));
  decide("Own picture");
  until(OTPV_SCREEN_PLAY);
  want("the chart's picture is off, as set", g.has_picture && !g.picture_on, 1);
  choose_row(PAUSE_MODE);
  until(OTPV_SCREEN_PLAY);
  while (g.pause.focus != PAUSE_PICTURE) press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE), press(OTPV_BTN_RIGHT), press(OTPV_BTN_CIRCLE);
  want("turned on in practice", g.picture_on, 1);
  choose_row(PAUSE_MODE);
  want("it is on in the play that is switched to", until(OTPV_SCREEN_PLAY) && !g.practice_mode && g.has_picture && g.picture_on, 1);
  choose_row(PAUSE_BACK);
  until(OTPV_SCREEN_SELECT);
  frames(30);
  decide("Own picture");
  want("and as set for the next song", until(OTPV_SCREEN_PLAY) && !g.picture_on, 1);
  g.settings.picture = 1;
}

// A loading that ends in an error (remote_play.c's cannot_be_played) while its backdrop is still being chosen.
static void left_early(int late) {
  enter(1);
  open_folder(folder_of("Inner"));
  s_late = 3;  // or it may be made within the frame that asks for it
  decide("Nothing of its own");
  for (int i = 0; i < 6000 && !stage_choosing(); ++i) press(0);
  want("practice's is being chosen", stage_choosing(), 1);
  g.loading_error = 0;
  want("the loading is left", until(OTPV_SCREEN_SELECT), 1);
  g.practice_mode = 0;
  s_late = late;
  frames(30);
  decide("Nothing of its own");
  want("the next play has its own, not what that one asked for", plays_on("toho", 0), 1);
  s_late = 0;
}

// Practice, then the plays that are not alone, and a normal one after each. The dojo asks without a song of the wheel.
static void other_modes(void) {
  enter(1);
  open_folder(folder_of("Inner"));
  decide("Nothing of its own");
  want("practice's before the others", plays_on("practice", 1), 1);
  choose_row(PAUSE_BACK);
  until(OTPV_SCREEN_SELECT);
  g.practice_mode = 0;
  frames(30);
  while (!at_song("Nothing of its own")) press(OTPV_BTN_RIGHT), frames(20);
  press(OTPV_BTN_CIRCLE);
  frames(60);
  for (int i = 0; i < 6 && p1->diff_focus < 3; ++i) press(OTPV_BTN_RIGHT), frames(5);
  second_demo(&g, SECOND_GHOST, 0, 0);
  for (int i = 0; i < 6 && g.screen == OTPV_SCREEN_SELECT; ++i) press(OTPV_BTN_CIRCLE), frames(10);
  want("a battle after practice", until(OTPV_SCREEN_PLAY) && g.second && s_plan.two && !strcmp(s_plan.sets[STAGE_HEADER], "toho") && !s_plan.sets[STAGE_SCENE][0], 1);
  switch_scene(&g, OTPV_SCREEN_SELECT);
  until(OTPV_SCREEN_SELECT);
  play_with(&g, NULL);
  frames(30);
  decide("Nothing of its own");
  want("alone after the battle", plays_on("toho", 0) && !s_plan.two, 1);
  choose_row(PAUSE_BACK);
  until(OTPV_SCREEN_SELECT);
  g.dan_mode = 1;
  g.stage_ask.count = 0;
  stage_ask_anew(&g);
  for (int i = 0; i < 6000 && stage_comes(&g); ++i) usleep(200);
  want("the dojo's own", !strcmp(s_plan.sets[STAGE_HEADER], "dojo"), 1);
  stage_ask_anew(&g);
  stage_comes(&g);  // and one that is left at once
  g.dan_mode = 0;
  frames(30);
  decide("Nothing of its own");
  want("a song after the dojo", plays_on("toho", 0), 1);
}

// The choice takes a while, and the player gives it up: what is here already is still the song's.
static void slow(void) {
  enter(0);
  open_folder(folder_of("Inner"));
  decide("Nothing of its own");
  until(OTPV_SCREEN_PLAY);
  for (int round = 0; round < 2; ++round) {
    s_late = 200;
    choose_row(PAUSE_MODE);
    want("practice's, late", plays_on("practice", 1), 1);
    s_late = 200;
    choose_row(PAUSE_MODE);
    for (int i = 0; i < 6000 && !stage_choosing(); ++i) press(0);
    frames(20);
    press(OTPV_BTN_CROSS);
    want("the song's, late and given up", plays_on("toho", 0) && s_late == 0, 1);
  }
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  s_dir = argv[1];
  write_text("songs/Outer/box.def", "#TITLE:Outer\n#SCENEPRESET:MIKU\n");
  write_text("songs/Outer/Inner/box.def", "#TITLE:Inner\n#SCENEPRESET:TOHO\n");
  write_song("songs/Outer/Inner/a.tja", "Nothing of its own", "");
  write_song("songs/Outer/Inner/b.tja", "Its own", "SCENEPRESET:GUMI\n");
  write_song("songs/Outer/Inner/c.tja", "One there is not", "SCENEPRESET:no such backdrop\n");
  write_song("songs/Outer/Inner/d.tja", "Own picture", "BGIMAGE:d.png\n");
  extern void gfx_soft_clear(uint32_t color);
  extern int gfx_soft_save_png(const char* path);
  char path[700];
  snprintf(path, sizeof path, "%s/songs/Outer/Inner/d.png", s_dir);
  gfx_soft_clear(0xFF336699u);
  gfx_soft_save_png(path);
  // A player's own sets, of files that need only be there.
  write_text("data/Stage/catalog.json",
             "{\"version\":1,\"presets\":{\"MIKU\":{\"header\":\"miku\",\"scene\":\"miku\"},\"TOHO\":{\"header\":\"toho\",\"scene\":\"toho\",\"clear\":\"-\"},"
             "\"GUMI\":{\"header\":\"gumi\",\"scene\":\"gumi\",\"dancers\":\"-\"}},\"sets\":{"
             "\"header\":{\"miku\":{\"random\":false},\"toho\":{\"random\":false},\"gumi\":{\"random\":false}},"
             "\"scene\":{\"miku\":{\"random\":false},\"toho\":{\"random\":false},\"gumi\":{\"random\":false}}}}");
  static const char* const SETS[] = {"miku", "toho", "gumi"};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "data/Stage/header/%s.otanim", SETS[i]), write_text(path, "none");
    snprintf(path, sizeof path, "data/Stage/scene/%s.otanim", SETS[i]), write_text(path, "none");
  }
  stage_set_root(argv[2]);
  snprintf(path, sizeof path, "%s/data", s_dir);
  stage_library_start(path);

  switching("Nothing of its own", "toho");
  switching("Its own", "gumi");
  switching("One there is not", "toho");
  pictures_kept();
  left_early(0);
  left_early(90);
  other_modes();
  slow();
  game_fini(&g);
  stage_choose_stop();
  printf(s_fail ? "FAILED\n" : "all ok\n");
  return s_fail;
}
