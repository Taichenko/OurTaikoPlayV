// "A friend is online" (friends.c), by what upstream's FriendToastStackTests, PresenceFlowTests and PresenceSceneTests
// expect: which cards are up and for how long, what waits for a menu, what each screen is to the site, and that nothing
// of a card leaves its place, in every language and with the longest name. Draws what it looks at.
//   friends_test <folder> <skin> <fonts> <stage>
#include "play_test.h"

#include <unistd.h>

#include "../src/dan.h"
#include "../src/friends.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each

static char s_name[256], s_line[256];
static PresenceNews friend_of(int n, const char* name, int game) {
  PresenceNews f = {{0}, {0}, game, {0}};
  snprintf(f.id, sizeof f.id, "%032x", n);
  snprintf(f.name, sizeof f.name, "%s", name);
  return f;
}
static void comes(int n, const char* name, int game) {
  const PresenceNews f = friend_of(n, name, game);
  friends_came(&f);
}
static int cards(void) {
  int n = 0;
  while (friends_shown(n, s_name, s_line, sizeof s_name)) ++n;
  return n;
}
static int says(int card, int count, const char* name, const char* line) {
  const int ok = friends_shown(card, s_name, s_line, sizeof s_name) == count && !strcmp(s_name, name) && !strcmp(s_line, line);
  if (!ok) printf("     card %d: '%s' '%s'\n", card, s_name, s_line);
  return ok;
}
static void on(OtpvScreen screen) {
  g.screen = screen;
  friends_update(&g, 0);
}

static void stack(void) {
  friends_forget();
  on(OTPV_SCREEN_ENTRY);
  comes(1, "Katsu", 0);
  want("a friend who came has a card", cards() == 1 && says(0, 1, "Katsu", "上线了"), 1);
  friends_update(&g, 2);
  comes(2, "", 1);
  comes(3, "  ", 1);
  want("one without a name", cards() == 3 && says(1, 1, "玩家", "开始游戏了") && says(2, 1, "玩家", "开始游戏了"), 1);
  friends_update(&g, 2);
  comes(4, "Bachio", 0);
  comes(5, "Tetsuo", 1);
  want("the top card stands for those there is no room for", cards() == 3 && says(2, 3, "3 位好友上线了", "玩家 等"), 1);
  friends_update(&g, 1.69f);
  want("5.69 s: the first is still there", cards(), 3);
  friends_update(&g, 0.02f);
  want("5.7 s: it has left", cards() == 2 && says(0, 1, "玩家", "开始游戏了"), 1);
  friends_update(&g, 2);
  want("the second went on its time, the joined one holds a whole one again", cards() == 1 && says(0, 3, "3 位好友上线了", "玩家 等"), 1);
  friends_update(&g, 1.7f);
  want("which is over 5.4 s after the last", cards(), 0);
}

static void waiting(void) {
  friends_forget();
  on(OTPV_SCREEN_SELECT);
  comes(1, "Before", 0);
  static const OtpvScreen BUSY[] = {OTPV_SCREEN_LOADING, OTPV_SCREEN_PLAY, OTPV_SCREEN_RESULT, OTPV_SCREEN_DAN_LOADING, OTPV_SCREEN_DAN_RESULT};
  for (int i = 0; i < 5; ++i) {
    on(OTPV_SCREEN_SELECT);
    friends_update(&g, 10);
    comes(1, "Before", 0);
    on(BUSY[i]);
    want("a card goes as nothing may come over the screen", cards(), 0);
    comes(2, "Meanwhile", 0);
    comes(3, "Another", 0);
    comes(2, "Meanwhile", 1);
    want("who comes then waits, once", cards() * 10 + friends_kept(), 2);
    friends_update(&g, 60);
    want("however long it takes", cards() * 10 + friends_kept(), 2);
    g.screen = OTPV_SCREEN_SELECT;
    g.cover = 2;
    friends_update(&g, 0.1f);
    want("and until the menu can be seen", cards(), 0);
    g.cover = 0;
    friends_update(&g, 0.1f);
    want("then they come, as they were told of last", cards() == 2 && says(0, 1, "Another", "上线了") && says(1, 1, "Meanwhile", "开始游戏了") && !friends_kept(), 1);
    friends_update(&g, 10);
    want("and once", cards() + friends_kept(), 0);
  }
  on(OTPV_SCREEN_PLAY);
  comes(1, "Long ago", 0);
  friends_update(&g, 100);
  comes(2, "Lately", 0);
  friends_update(&g, 550);
  on(OTPV_SCREEN_SELECT);
  want("after 10 minutes it is no news", cards() == 1 && says(0, 1, "Lately", "上线了"), 1);
  on(OTPV_SCREEN_PLAY);
  for (int i = 0; i < 100; ++i) comes(i, "Many", 0);
  want("a hundred", friends_kept() <= 32, 1);
  on(OTPV_SCREEN_SELECT);
  want("are three cards", cards(), 3);
}

static int is(const char* kind, const char* source, const char* chart, const char* dan, const char* course, const char* mode, int hold) {
  PresenceActivity a = {.kind = "before"};
  friends_activity(&g, &a);
  const int ok = !strcmp(a.kind, kind) && !strcmp(a.source, source) && !strcmp(a.chart, chart) && !strcmp(a.dan, dan) && !strcmp(a.course, course) &&
                 !strcmp(a.mode, mode) && a.hold_sec == hold;
  if (!ok) printf("     %s %s %s %s %s %s %d\n", a.kind, a.source, a.chart, a.dan, a.course, a.mode, a.hold_sec);
  return ok;
}

static void scenes(void) {
  static const char CHART[] = "0123456789abcdef0123456789abcdef";
  OtpvSongEntry* song = &g.songs[g.sel_song];
  g.screen = OTPV_SCREEN_TITLE;
  want("the title is the menu", is("menu", "", "", "", "", "", 0), 1);
  g.screen = OTPV_SCREEN_ENTRY;
  want("Entry too", is("menu", "", "", "", "", "", 0), 1);
  g.screen = OTPV_SCREEN_SELECT;
  want("song select", is("song_select", "", "", "", "", "", 0), 1);
  g.screen = OTPV_SCREEN_LOADING;
  want("while a song loads it is what it was", is("before", "", "", "", "", "", 0), 1);
  g.screen = OTPV_SCREEN_PLAY;
  g.music_sec = 0;
  want("a song of the player's own is not named", is("playing", "", "", "", "Oni", "single", 600), 1);
  song->server = 1;
  snprintf(song->online_id, sizeof song->online_id, "%s", CHART);
  g.music_sec = 91.2;
  want("a server's is, for as long as it is and a minute", is("playing", "fanmade", CHART, "", "Oni", "single", 152), 1);
  g.practice_mode = 1;
  p1->chart.course_id = 4;
  want("Ura, in practice", is("playing", "fanmade", CHART, "", "Edit", "practice", 152), 1);
  g.practice_mode = 0;
  g.screen = OTPV_SCREEN_RESULT;
  song->server = 2;
  want("the result", is("result", "official", CHART, "", "Edit", "single", 0), 1);
  song->server = 0;
  p1->chart.course_id = 3;

  static DanScenes scenes;
  static DanCourse course;
  DanScenes* const was = g.dan;
  g.dan = &scenes;
  scenes.course = &course;
  g.screen = OTPV_SCREEN_DAN_SELECT;
  want("the dojo", is("dan", "", "", "", "", "", 0), 1);
  g.screen = OTPV_SCREEN_DAN_LOADING;
  want("while a course loads", is("before", "", "", "", "", "", 0), 1);
  g.screen = OTPV_SCREEN_PLAY;
  g.dan_mode = 1;
  snprintf(course.id, sizeof course.id, "%s", CHART);
  want("a course of the player's own is not named", is("dan", "", "", "", "", "", 900), 1);
  course.server = 2;
  want("a server's is", is("dan", "official", "", CHART, "", "", 900), 1);
  g.screen = OTPV_SCREEN_DAN_RESULT;
  want("and its result", is("dan", "official", "", CHART, "", "", 0), 1);
  g.dan_mode = 0;
  g.dan = was;
}

// ---------------------------------------------------------------- pictures

static float s_before[960 * 544][3];
static void draw(void) {
  for (int i = 0; i < 2; ++i) {  // texts settle where they are (text.c)
    gfx_soft_clear(OTPV_RGB(0, 0, 0));
    skin_frame();
    text_frame();
    game_render(&g);
  }
}
static void shot(const char* name) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s_%s.png", s_dir, name, lang_code());
  draw();
  if (!gfx_soft_save_png(path)) printf("cannot write %s\n", path);
}
static void look(void) {
  draw();
  memcpy(s_before, gfx_soft_pixels(), sizeof s_before);
}
// What the cards changed since `look` is within `box`: left, top, right, bottom.
static int within(const int box[4]) {
  const float(*now)[3] = (const float(*)[3])gfx_soft_pixels();
  int at[4] = {960, 544, -1, -1};
  for (int i = 0; i < 960 * 544; ++i) {
    if (!memcmp(now[i], s_before[i], sizeof now[i])) continue;
    const int x = i % 960, y = i / 960;
    at[0] = x < at[0] ? x : at[0], at[1] = y < at[1] ? y : at[1];
    at[2] = x > at[2] ? x : at[2], at[3] = y > at[3] ? y : at[3];
  }
  const int ok = at[0] >= box[0] && at[1] >= box[1] && at[2] < box[2] && at[3] < box[3];
  printf("     changed: %d,%d to %d,%d\n", at[0], at[1], at[2], at[3]);
  return ok;
}

static void pictures(void) {
  // (1920 - 28 - 460) / 2 to (1920 - 28) / 2; from the third card's top to the first one's bottom
  static const int CARD[4] = {716, 470, 946, 528}, STACK[4] = {716, 342, 946, 528};
  static const char LONGEST[] = "一位名字特别特别特别特别特别特别特别特别特别特别特别特别长的好友呀呀呀呀呀";
  for (Lang lang = LANG_EN; lang < LANGUAGES; ++lang) {
    lang_set(lang);
    g.screen = OTPV_SCREEN_SELECT;
    g.cover = 0;
    friends_forget();
    friends_update(&g, 0);
    look();
    comes(1, "かっちゃん", 1);
    friends_update(&g, 1);
    shot("friends_one");
    want("one card is in its place", within(CARD), 1);
    friends_update(&g, 10);
    draw();
    want("and leaves nothing behind", !memcmp(s_before, gfx_soft_pixels(), sizeof s_before), 1);
    comes(1, LONGEST, 0);
    friends_update(&g, 1);
    shot("friends_long");
    want("so is the longest name", within(CARD), 1);
    friends_update(&g, 10);
    comes(1, "どんちゃん", 1);
    comes(2, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", 0);
    for (int i = 0; i < 12; ++i) comes(10 + i, LONGEST, 0);
    friends_update(&g, 1);
    shot("friends_stack");
    want("and three with a dozen on the last", within(STACK), 1);
    friends_update(&g, 5);
  }
  lang_set(LANG_ZH);
  g.screen = OTPV_SCREEN_SELECT;
  friends_forget();
  friends_update(&g, 0);
  comes(1, "Katsu", 0);
  friends_update(&g, 0.1f);
  shot("friends_coming");
  // over the play itself
  g.sel_song = p1->sel_course = 0;
  begin();
  for (int i = 0; i < 240; ++i) game_update(&g, 1.f / 60, 0, 0, 0);
  look();
  comes(1, "Katsu", 1);
  friends_update(&g, 0);
  shot("friends_play");
  want("nothing comes over a play", !memcmp(s_before, gfx_soft_pixels(), sizeof s_before) && friends_kept() == 1, 1);
}

// With the thread that makes characters a card waits for its own, and comes with all of them.
static int settled(void) {
  for (int i = 0; i < 2000; ++i) {
    text_missing();
    draw();
    if (!text_missing()) return 1;
    usleep(2000);
  }
  return 0;
}
static void letters(void) {
  text_start_thread();
  text_hurry(1);  // a frame makes next to none itself
  g.screen = OTPV_SCREEN_SELECT;
  friends_forget();
  friends_update(&g, 0);
  want("the page itself is whole", settled(), 1);
  look();
  comes(1, "鼓打祭囃子夏空花火", 0);
  friends_update(&g, 1);
  text_missing();
  draw();
  want("no card while its letters are made", !memcmp(s_before, gfx_soft_pixels(), sizeof s_before) && cards() == 1, 1);
  int frames = 0, seen = 0;
  while (frames++ < 2000 && !seen) {
    usleep(2000);
    text_frame();
    friends_update(&g, 0.001f);
    text_missing();
    draw();
    seen = memcmp(s_before, gfx_soft_pixels(), sizeof s_before) != 0;
  }
  want("then it comes with none missing", seen && !text_missing(), 1);
  friends_update(&g, 5.2f);
  want("and stays its whole time", cards(), 1);
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  s_dir = argv[1];
  lang_set(LANG_ZH);
  skin_set_root(argv[2]);
  don3d_set_root(argv[2]);
  stage_set_root(argv[4]);
  static const char* const FACES[3] = {"ui.ttf", "title.ttf", "zh.ttf"};
  char path[600];
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s", argv[3], FACES[i]);
    gfx_font_load(i, path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[3]);
  ui_font_load_table(path);
  pictures_at_once();
  open_chart("", "1111,1111,1111,1111,1111,1111,1111,1111,", 1);
  scenes();
  stack();
  waiting();
  pictures();
  letters();
  game_fini(&g);
  printf("%s\n", s_fail ? "friends_test failed" : "friends_test passed");
  return s_fail;
}
