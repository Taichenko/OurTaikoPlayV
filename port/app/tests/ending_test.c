// The ending over the play (draw_ending) with two lanes: that every picture of the four clips is there and where
// upstream's clips have it, and which of the scene's canvases lie over it.
//   ending_test <empty folder> <skin> <stage> <fonts>
// Upstream: Generated/Ending.prefab and Clips/Ending*.anim, EndingView.ShowTime, NoteLane.prefab, Play.Double.unity.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/gfx.h"
#include "../src/skin.h"

// What game.c looks up, in its order, and the quads it draws.
typedef struct { char name[80]; float x0, y0, x1, y1; } Drawn;
static Drawn s_drawn[4096];
static int s_count, s_missing;
static GfxTexture* seen_get(const char* rel) {
  GfxTexture* const t = skin_get(rel);
  s_missing += !t;
  if (s_count < 4096) {
    memset(&s_drawn[s_count], 0, sizeof *s_drawn);
    snprintf(s_drawn[s_count++].name, sizeof s_drawn->name, "%s", rel);
  }
  return t;
}
static void seen_quad(const GfxTexture* tex, const float xy[8], const float uv[8], uint32_t tint) {
  Drawn* const d = &s_drawn[s_count - 1];
  d->x0 = d->y0 = 1e9f;
  d->x1 = d->y1 = -1e9f;
  for (int i = 0; i < 4; ++i) {  // in the design's pixels
    const float x = xy[2 * i] * 2, y = (xy[2 * i + 1] - 2) * 2;
    if (x < d->x0) d->x0 = x;
    if (x > d->x1) d->x1 = x;
    if (y < d->y0) d->y0 = y;
    if (y > d->y1) d->y1 = y;
  }
  gfx_texture_draw_quad(tex, xy, uv, tint);
}
#define skin_get seen_get
#define gfx_texture_draw_quad seen_quad
#include "play_test.h"
#include "../src/second_demo.h"

static OtpvSeat* const p2 = &g.seats[1];
extern void gfx_soft_clear(uint32_t color);

static int last_of(const char* part) {
  for (int i = s_count - 1; i >= 0; --i)
    if (strstr(s_drawn[i].name, part)) return i;
  return -1;
}
static int first_of(const char* part) {
  for (int i = 0; i < s_count; ++i)
    if (strstr(s_drawn[i].name, part)) return i;
  return -1;
}

static void open_two(int below) {
  char path[600];
  snprintf(path, sizeof path, "%s/two.tja", s_dir);
  FILE* f = fopen(path, "wb");
  if (!f) { printf("cannot write %s\n", path); exit(2); }
  fputs("TITLE:Two\nBPM:120\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\n#START\n1111,\n1111,\n#END\n", f);
  fclose(f);
  game_fini(&g);
  game_init(&g, s_dir, NULL, NULL, (OtpvCallbacks){act, NULL});
  g.sel_song = 0;
  p1->sel_course = course_index(&g.songs[0], 3);
  p1->auto_play = 0;
  second_demo(&g, SECOND_GHOST, below, p1->sel_course);
  begin();
  for (int i = 0; i < 3600 && !g.ending_active; ++i) game_update(&g, 1.0f / 60, 0, 0, 0);
  want("the ending has begun, in both lanes", g.ending_active && !p2->no_ending, 1);
}

static void draw_play(float t) {
  g.ending_t = t;
  gfx_soft_clear(OTPV_RGB(0, 0, 0));
  text_frame();
  s_count = 0;
  render_play(&g);
}

// The least and the most of what the clips' keys come to, from the lane's top (276, 540): x0, y0, x1, y1.
static const float REACH[4][4] = {{701, -107, 1719, 380}, {695, -38, 1723, 247}, {427, -219, 1990, 310}, {427, -219, 1990, 310}};
static void every_picture(int below) {
  for (int lane = 0; lane < 2; ++lane) {
    OtpvSeat* const seat = is_below(&g, p1) == lane ? p1 : p2;
    for (int crown = 0; crown < 4; ++crown) {
      int astray = 0, drawn = 0;
      seat->ending_crown = crown;
      s_missing = 0;
      for (int frame = 0; frame <= 325; ++frame) {
        g.ending_t = (float)frame / 60;
        s_count = 0;
        draw_ending(&g, seat, &LANES[lane]);
        for (int i = 0; i < s_count; ++i, ++drawn) {
          const Drawn* const d = &s_drawn[i];
          const float top = LANES[lane].top;
          astray += d->x0 < REACH[crown][0] || d->y0 - top < REACH[crown][1] || d->x1 > REACH[crown][2] || d->y1 - top > REACH[crown][3];
        }
      }
      printf(" the player %s, lane %d, crown %d\n", below ? "below" : "above", lane, crown);
      want("  it is drawn", drawn > 700, 1);
      want("  pictures that are not there", s_missing, 0);
      want("  pictures beyond the clip's reach", astray, 0);
    }
  }
}

// A full combo runs for 5.4 s and a clear beside it stays on its last frame from 3 s on: the dancers alone, as the
// clip takes the words away with its last frames.
static void beside_a_longer_one(int below) {
  OtpvSeat *const upper = below ? p2 : p1, *const lower = below ? p1 : p2;
  upper->ending_crown = 2;
  lower->ending_crown = 1;
  g.settings.drum_pad = 0;
  draw_play(2.95f);
  want("the words stay to the last frames", last_of("ending/clear_s420") >= 0, 1);
  draw_play(3.4f);
  want("then they are gone", last_of("ending/clear_s420") < 0, 1);
  want("the longer one goes on", last_of("ending/fullcombo_s234") >= 0 && last_of("ending/fullcombo_s207") >= 0, 1);
  static const struct { const char* name; float x; } DANCERS[2] = {{"game/ending/clear_s180.png", 847.5f}, {"game/ending/clear_s178.png", 1570.5f}};
  int there = 0, more = 0;
  for (int i = 0; i < s_count; ++i) {
    const Drawn* const d = &s_drawn[i];
    if (strncmp(d->name, "game/ending/", 12) || d->y0 < 500) continue;
    int known = 0;
    for (int k = 0; k < 2; ++k)
      known |= !strcmp(d->name, DANCERS[k].name) && fabsf(d->x0 - (DANCERS[k].x - 120)) < 0.5f && fabsf(d->x1 - d->x0 - 240) < 0.5f && fabsf(d->y1 - d->y0 - 252) < 0.5f;
    there += known;
    more += !known;
  }
  want("the two dancers of the lower lane", there, 2);
  want("and nothing else in it", more, 0);
}

// The canvases' m_SortingOrder: LaneForeground, which has the ending, 50, Hud with TouchDrum 100, DrumrollCounter 105,
// PlayScoreRank 120, Kusudama 130.
static void what_lies_over_it(void) {
  g.settings.drum_pad = 1;
  p1->auto_play = 0;
  for (int i = 0; i < 2; ++i) {
    g.seats[i].roll_counter_timer = 2.0f;
    g.seats[i].roll_counter = 12;
    g.seats[i].play_rank = 3;
    g.seats[i].play_rank_changed_ms = g.real_ms - 500;
  }
  g.kusudama_active = 1;
  g.kusudama_popped = 0;
  g.kusudama_first_s = g.kusudama_last_s = g.song_ms / 1000 - 1;
  draw_play(1.0f);
  const int ending = last_of("game/ending/"), drum = first_of("overlay/touch_drum"), roll = first_of("drumroll_counter/bubble"),
            rank = first_of("rank_result_anim/"), ball = first_of("kusudama/kusudama");
  want("all of them are drawn", ending >= 0 && drum >= 0 && roll >= 0 && rank >= 0 && ball >= 0, 1);
  want("the touch drum over the ending", drum > ending, 1);
  want("the roll's number over the touch drum", roll > last_of("overlay/touch_drum"), 1);
  want("and so over the ending", roll > ending, 1);
  want("the rank over the roll's number", rank > last_of("drumroll_counter/bubble"), 1);
  want("the ball over all of it", ball > rank && ball > drum && ball > ending, 1);
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  s_dir = argv[1];
  char path[600];
  skin_set_root(argv[2]);
  stage_set_root(argv[3]);
  static const char* const FONTS[3] = {"ui", "title", "zh"};
  static const int FACES[3] = {GFX_FONT_UI, GFX_FONT_TITLE, GFX_FONT_ZH};
  for (int i = 0; i < 3; ++i) {
    snprintf(path, sizeof path, "%s/%s.ttf", argv[4], FONTS[i]);
    gfx_font_load(FACES[i], path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[4]);
  ui_font_load_table(path);
  for (int below = 0; below < 2; ++below) {
    open_two(below);
    every_picture(below);
    beside_a_longer_one(below);
    what_lies_over_it();
  }
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "all ok");
  return s_fail;
}
