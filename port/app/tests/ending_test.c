// The ending over the play (draw_ending) with two lanes: that every picture of the four clips is there and where
// upstream's clips have it, that the words of both stay until the cover is shut, which of the scene's canvases
// lie over it, and where the touch drum is meanwhile.
//   ending_test <empty folder> <skin> <stage> <fonts>
// Upstream: Generated/Ending.prefab and Clips/Ending*.anim, EndingView.ShowTime, NoteLane.prefab, Play.Double.unity.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/gfx.h"
#include "../src/skin.h"

// What game.c looks up, in its order, and the quads it draws.
typedef struct { char name[80]; float x0, y0, x1, y1; int alpha; } Drawn;
static Drawn s_drawn[4096];
static int s_count, s_missing, s_only_seen;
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
  d->alpha = (int)(tint >> 24);
  d->x0 = d->y0 = 1e9f;
  d->x1 = d->y1 = -1e9f;
  for (int i = 0; i < 4; ++i) {  // in the design's pixels
    const float x = xy[2 * i] * 2, y = (xy[2 * i + 1] - 2) * 2;
    if (x < d->x0) d->x0 = x;
    if (x > d->x1) d->x1 = x;
    if (y < d->y0) d->y0 = y;
    if (y > d->y1) d->y1 = y;
  }
  if (!s_only_seen) gfx_texture_draw_quad(tex, xy, uv, tint);
}
static void seen_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh, uint32_t tint) {
  if (s_count) {
    Drawn* const d = &s_drawn[s_count - 1];
    const float x0 = dx * 2, y0 = (dy - 2) * 2, x1 = (dx + dw) * 2, y1 = (dy + dh - 2) * 2;
    const int first = d->x0 == d->x1;  // or one of many cut from the sheet
    d->alpha = (int)(tint >> 24);
    if (first || x0 < d->x0) d->x0 = x0;
    if (first || y0 < d->y0) d->y0 = y0;
    if (first || x1 > d->x1) d->x1 = x1;
    if (first || y1 > d->y1) d->y1 = y1;
  }
  gfx_texture_draw_uv(tex, sx, sy, sw, sh, dx, dy, dw, dh, tint);
}
#define skin_get seen_get
#define gfx_texture_draw_quad seen_quad
#define gfx_texture_draw_uv seen_uv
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
#define LASTS(crown) ((crown) >= 2 ? 5.4166665f : 3.0f)
static void every_picture(int below) {
  for (int lane = 0; lane < 2; ++lane) {
    OtpvSeat* const seat = is_below(&g, p1) == lane ? p1 : p2;
    for (int crown = 0; crown < 4; ++crown) {
      int astray = 0, drawn = 0;
      seat->ending_crown = crown;
      g.ending_duration = LASTS(crown);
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

// ---------------------------------------------------------------- one beside the other

static const char* const WORDS[4] = {"game/ending/fail_s3", "game/ending/clear_s420", "game/ending/fullcombo_s234", "game/ending/donderful_s140"};
static const int THERE_AT[4] = {40, 78, 92, 92};  // the frame the words are whole at
#define COVERED 54  // frames the scene goes on for under the closing cover

static const Drawn* one_named(const char* start) {
  for (int i = 0; i < s_count; ++i)
    if (!strncmp(s_drawn[i].name, start, strlen(start))) return &s_drawn[i];
  return NULL;
}
static int whole(int crown) {
  const Drawn* const d = one_named(WORDS[crown]);
  return d && d->alpha == 255;
}

// What the clip itself has at its frame, without game.c's drawing.
static int as_the_clip(int crown, int frame, float top) {
  const OtpvEndClip* const clip = &otpv_end_clips[crown];
  const float t = (float)frame / 60;
  int n = 0;
#define KEY(ch) otpv_ending_sample(clip, li, OTPV_END_CH_##ch, t)
  for (int li = 0; li < OTPV_END_NLAYERS; ++li) {
    if (KEY(ENABLED) < 0.5f || KEY(SPRITE) < 0 || KEY(ALPHA) <= 0.004f) continue;
    const float h = fabsf(KEY(SIZEH) * KEY(SCAY)), w = fabsf(KEY(SIZEW) * KEY(SCAX));
    if (h < 0.5f || w < 0.5f) continue;
    if (n >= s_count) return 0;
    const Drawn* const d = &s_drawn[n++];
    if (strcmp(d->name, otpv_end_sprites[(int)KEY(SPRITE)]) || d->alpha != (int)(KEY(ALPHA) * 255.0f)) return 0;
    const float x = OTPV_END_ROOT_X + KEY(POSX), y = OTPV_END_ROOT_Y + top - LANES[0].top - KEY(POSY);
    // About its middle, which is each layer's pivot; turned, only the middle is compared.
    if (KEY(PIVX) == 0.5f && KEY(PIVY) == 0.5f && (fabsf((d->x0 + d->x1) / 2 - x) > 0.1f || fabsf((d->y0 + d->y1) / 2 - y) > 0.1f)) return 0;
    if (KEY(ROT) == 0 && (fabsf(d->y1 - d->y0 - h) > 0.1f || fabsf(d->x1 - d->x0 - w) > 0.1f)) return 0;
  }
#undef KEY
  return n == s_count;
}

// Every two endings, every frame until the cover is shut.
static void every_two(int below) {
  s_only_seen = 1;
  for (int up = 0; up < 4; ++up)
    for (int down = 0; down < 4; ++down) {
      const int crowns[2] = {up, down};
      int gone = 0, others = 0, jumps = 0, dancers = 0, hop = 0, sparkles = 0, aloft = 0;
      g.ending_duration = fmaxf(LASTS(up), LASTS(down));
      const int last = (int)(g.ending_duration * 60 + 0.5f);
      for (int lane = 0; lane < 2; ++lane) {
        const int crown = crowns[lane], waits = crown == 1;
        OtpvSeat* const seat = is_below(&g, p1) == lane ? p1 : p2;
        Drawn before[2] = {0};
        seat->ending_crown = crown;
        for (int frame = 0; frame <= last + COVERED; ++frame) {
          g.ending_t = (float)frame / 60;
          s_count = 0;
          draw_ending(&g, seat, &LANES[lane]);
          if (frame >= THERE_AT[crown]) gone += !whole(crown);
          if (!waits || frame < 161) {
            others += !as_the_clip(crown, frame, LANES[lane].top);
            continue;
          }
          static const char* const DANCERS[2] = {"game/ending/clear_s178", "game/ending/clear_s180"};
          for (int k = 0; k < 2; ++k) {
            const Drawn* const d = one_named(DANCERS[k]);
            dancers += !d;
            if (!d) continue;
            if (before[k].x1 > 0) jumps += fabsf(d->x0 - before[k].x0) > 0.1f || fabsf(d->y0 - before[k].y0) > 12 || fabsf(d->y1 - before[k].y1) > 6;
            hop += before[k].x1 > 0 && d->y0 != before[k].y0;
            aloft += frame >= last && fabsf(d->y1 - (LANES[lane].top + 246)) > 0.5f;
            before[k] = *d;
          }
          sparkles += one_named("game/ending/clear_s184") != NULL;
        }
        if (waits) {
          want("  the dancers beside the words that wait are there", dancers, 0);
          want("  they jump nowhere", jumps, 0);
          want("  nor stay in the air when it is over", aloft, 0);
          if (last > 180) want("  they hop, and the sparkles come again", hop > 40 && sparkles > 60, 1);
        }
      }
      printf(" the player %s, crown %d over crown %d\n", below ? "below" : "above", up, down);
      want("  frames without either's words until the cover is shut", gone, 0);
      want("  frames that are not the clip's own", others, 0);
    }
  s_only_seen = 0;
}

// Alone nothing waits: each clip is as it was, also under the cover.
static void alone(void) {
  int others = 0;
  s_only_seen = 1;
  for (int crown = 0; crown < 4; ++crown) {
    p1->ending_crown = crown;
    g.ending_duration = LASTS(crown);
    for (int frame = 0; frame <= (int)(g.ending_duration * 60 + 0.5f) + COVERED; ++frame) {
      g.ending_t = (float)frame / 60;
      s_count = 0;
      draw_ending(&g, p1, &LANES[0]);
      others += !as_the_clip(crown, frame, LANES[0].top);
    }
  }
  s_only_seen = 0;
  want("alone: frames that are not the clip's own", others, 0);
}

// ---------------------------------------------------------------- the canvases

// The canvases' m_SortingOrder: LaneForeground, which has the ending, 50, Hud 100, DrumrollCounter 105,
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
  const int ending = last_of("game/ending/"), roll = first_of("drumroll_counter/bubble"), rank = first_of("rank_result_anim/"),
            ball = first_of("kusudama/kusudama");
  want("all of them are drawn", ending >= 0 && roll >= 0 && rank >= 0 && ball >= 0, 1);
  want("the roll's number over the ending", roll > ending, 1);
  want("the rank over the roll's number", rank > last_of("drumroll_counter/bubble"), 1);
  want("the ball over all of it", ball > rank && ball > ending, 1);
  want("no touch drum by then", first_of("overlay/touch_drum"), -1);
  for (int i = 0; i < 2; ++i) g.seats[i].roll_counter_timer = 0;
  g.kusudama_active = 0;
}

static int drum_alpha(void) {
  const int at = first_of("overlay/touch_drum");
  return at < 0 ? 0 : s_drawn[at].alpha;
}
// Half seen, as TouchDrum's own picture is; gone in a quarter of a second, and for good.
static void drum_goes(const char* who) {
  int more = 0, still = 0, most = 128;
  printf(" %s\n", who);
  g.settings.drum_pad = 1;
  p1->auto_play = 0;
  g.ending_duration = 5.4166665f;
  draw_play(0);
  want("  the ending begins with the drum as it was", drum_alpha(), 128);
  for (int frame = 1; frame <= 325 + COVERED; frame += frame < 20 ? 1 : 12) {
    draw_play((float)frame / 60);
    const int now = drum_alpha();
    more += now > most || most - now > 10;
    still += frame >= 15 && now;
    most = now;
  }
  want("  it goes steadily", more, 0);
  want("  frames with it from 0.25 s on", still, 0);
}

// During a play alone it is the last of the HUD, as upstream has it.
// As the user asked, with two lanes (GhostMode or a remote partner) the touch drum keeps its full configured size and
// is drawn after everything else in the play, including the roll's number, the rank and the kusudama.
static void where_the_drum_is(int two) {
  g.settings.drum_pad = 1;
  for (int i = 0; i < seat_count(&g); ++i) {
    g.seats[i].combo = 120;
    g.seats[i].roll_counter_timer = 2.0f;
    g.seats[i].roll_counter = 12;
  }
  if (two) {
    for (int i = 0; i < seat_count(&g); ++i) {
      g.seats[i].play_rank = 3;
      g.seats[i].play_rank_changed_ms = g.real_ms - 500;
    }
    g.kusudama_active = 1;
    g.kusudama_popped = 0;
    g.kusudama_first_s = g.kusudama_last_s = g.song_ms / 1000 - 1;
  }
  g.own.judge_counter = 1;
  static const char* const PARTS[] = {"lane/lane_hit_circle", "game/notes/", "game/gauge/", "combo/counter", "lane_cover", "lane/lane_score_cover", "judge_counter"};
  float heights[2][3] = {{0}};
  for (int way = 0; way < 6; ++way) {
    g.settings.drum_pad_sides = way / 3;
    g.settings.drum_pad_size = 50 + way % 3 * 50;
    printf(" %s, %d%%\n", way / 3 ? "in the corners" : "in the middle", g.settings.drum_pad_size);
    draw_play(0);
    const int drum = first_of("overlay/touch_drum"), last = last_of("overlay/touch_drum");
    want("  the drum is there", drum_alpha(), 128);
    want("  once, or in both corners", last - drum, way / 3);
    int before = 0;
    for (size_t i = 0; i < sizeof PARTS / sizeof *PARTS; ++i) before += first_of(PARTS[i]) >= 0 && last_of(PARTS[i]) < drum;
    want("  over the whole HUD", before, (int)(sizeof PARTS / sizeof *PARTS));
    if (!two) {
      want("  under the roll's number", first_of("drumroll_counter/bubble") > last, 1);
      continue;
    }
    want("  over the roll's number", drum > last_of("drumroll_counter/bubble"), 1);
    want("  over the rank", drum > last_of("rank_result_anim/"), 1);
    want("  over the kusudama", drum > last_of("kusudama/kusudama"), 1);
    want("  everything else of the play was drawn before it", last >= s_count - 1, 1);
    heights[way / 3][way % 3] = s_drawn[drum].y1 - s_drawn[drum].y0;
  }
  if (two) {
    for (int side = 0; side < 2; ++side) {
      want("  the drum is full size: 50% < 100% < 150%", heights[side][0] > 0 && heights[side][0] < heights[side][1] && heights[side][1] < heights[side][2], 1);
      want("  and follows the percentage", fabsf(heights[side][1] / heights[side][0] - 2.0f) < 0.01f && fabsf(heights[side][2] / heights[side][1] - 1.5f) < 0.01f, 1);
    }
    g.kusudama_active = 0;
  }
  g.settings.drum_pad_sides = 0;
  g.settings.drum_pad_size = 100;
  // DrumPad.Zone: 503 by 465 about the middle of the lower edge, however large the picture is.
  static const struct { int x, y, face; } AT[] = {{960, 640, KEY_RIGHT_DON}, {959, 640, KEY_LEFT_DON}, {470, 1070, KEY_LEFT_DON}, {1450, 1070, KEY_RIGHT_DON},
                                                  {440, 1070, KEY_LEFT_KA}, {1480, 1070, KEY_RIGHT_KA}, {959, 600, KEY_LEFT_KA}, {960, 600, KEY_RIGHT_KA}};
  int moved = 0;
  for (size_t i = 0; i < sizeof AT / sizeof *AT; ++i) {
    const int ka = AT[i].face == KEY_LEFT_KA || AT[i].face == KEY_RIGHT_KA;
    moved += settings_drum_pad_zone(0, 100, AT[i].x, AT[i].y) != AT[i].face || game_drum_sound(game_drum_now(&g), AT[i].x, AT[i].y) != 1 + ka;
  }
  want(" places that strike another face than upstream's", moved, 0);
  for (int i = 0; i < seat_count(&g); ++i) g.seats[i].roll_counter_timer = 0;
}

static void drum(int two) {
  if (!two) play_with(&g, NULL);
  else second_demo(&g, SECOND_GHOST, 0, p1->sel_course);
  begin();
  while (g.song_ms < 1000) game_update(&g, 1.0f / 60, 0, 0, 0);
  printf("the drum, %s\n", two ? "two lanes" : "one lane");
  where_the_drum_is(two);
  want("it is struck", game_touch_drum(&g, 860, 980), 1);
  for (int i = 0; i < 3600 && !g.ending_active; ++i) game_update(&g, 1.0f / 60, 0, 0, 0);
  want("not under the ending", game_touch_drum(&g, 860, 980), 0);
  const float lasts = g.ending_duration;
  drum_goes(two ? "two lanes" : "one lane");
  if (!two) alone();
  g.ending_duration = lasts;
  begin();
  want("again: no ending", g.ending_active, 0);
  draw_play(0);
  want("and the drum is back", drum_alpha(), 128);
  want("and is struck", game_touch_drum(&g, 860, 980), 1);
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
    every_two(below);
    what_lies_over_it();
  }
  drum(1);
  drum(0);
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "all ok");
  return s_fail;
}
