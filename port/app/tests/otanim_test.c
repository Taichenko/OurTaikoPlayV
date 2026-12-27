// What otanim.c draws of a clip, frame after frame for longer than 30 s and at uneven steps, by Otanim.cs's FrameAt and
// Sample worked out here a second time: each part, its corners and how much of it is seen. No part may be gone for
// one frame alone, or jump, that is not so in the file. And what OTANIM_STEADY does to a picture that scrolls by.
//   otanim_test <stage dir>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/gfx.h"
#include "../src/gfx_cover.h"

typedef struct { float xy[8], u, v; int alpha; } Drawn;
#define MOST 2048
static Drawn s_drawn[MOST];
static int s_count;
static void take_quad(const GfxTexture* tex, const float xy[8], const float uv[8], uint32_t tint) {
  (void)tex;
  if (s_count == MOST) return;
  Drawn* d = &s_drawn[s_count++];
  memcpy(d->xy, xy, sizeof d->xy);
  d->u = uv[0], d->v = uv[1], d->alpha = (int)(tint >> 24);
}
static void take_pieces(const GfxTexture* tex, const GfxPiece* p, int n, uint32_t tint) {
  for (; n > 0; --n, ++p) {
    const float r = p->dx + p->dw, b = p->dy + p->dh;
    take_quad(tex, (float[8]){p->dx, p->dy, r, p->dy, r, b, p->dx, b}, (float[8]){p->sx, p->sy}, tint);
  }
}
#define gfx_texture_draw_quad take_quad
#define gfx_texture_draw_pieces take_pieces
#include "../src/otanim.c"

static int s_fail, s_frames, s_draws;

static double at_of(const OtClip* c, double seconds) {  // Otanim.FrameAt
  double at = fmax(0, seconds) * c->fps;
  if (c->loops && at >= c->frame_count) at = c->loop_from + fmod(at - c->loop_from, c->frame_count - c->loop_from);
  return c->loops ? at : fmin(at, c->frame_count - 1);
}

// A part's corners are one set with whatever corner first.
static float apart(const Drawn* d, const float want[8]) {
  float worst = 0;
  for (int k = 0; k < 4; ++k) {
    float least = 1e9f;
    for (int j = 0; j < 4; ++j) least = fminf(least, fmaxf(fabsf(d->xy[2 * j] - want[2 * k]), fabsf(d->xy[2 * j + 1] - want[2 * k + 1])));
    worst = fmaxf(worst, least);
  }
  return worst;
}

static int look(Otanim* a, int clip, double seconds, const char* name) {
  const OtClip* c = &a->clips[clip];
  const double at = at_of(c, seconds);
  const int frame = (int)at, next = frame + 1 < (int)c->frame_count ? frame + 1 : c->loops ? (int)c->loop_from : frame;
  const float t = (float)(at - frame), scale = 960.0f / (a->vx1 - a->vx0);
  s_count = 0;
  otanim_draw_clip(a, clip, seconds, 0, 2, 960, (a->vy1 - a->vy0) * scale, 1, 1, NULL, 0);
  ++s_frames;
  int seen = 0;
  for (unsigned i = 0; i < get16(c->frames[frame]); ++i) {
    const unsigned char *d = c->frames[frame] + 2 + i * DRAW_BYTES, *e = NULL;
    for (unsigned k = 0; !e && k < get16(c->frames[next]); ++k)
      if (get16(c->frames[next] + 2 + k * DRAW_BYTES) == get16(d)) e = c->frames[next] + 2 + k * DRAW_BYTES;
    if (!e) e = d;
    float want[8];
    for (int k = 0; k < 8; ++k) {
      const float from = (int16_t)get16(d + 7 + 2 * k), to = (int16_t)get16(e + 7 + 2 * k), v = (from + (to - from) * t) * a->unit;
      want[k] = k & 1 ? 2 + (a->vy1 - v) * scale : (v - a->vx0) * scale;
    }
    const float alpha = d[6] + ((float)e[6] - d[6]) * t;
    if (alpha < 1) continue;
    const Drawn* got = seen < s_count ? &s_drawn[seen] : NULL;
    ++seen;
    ++s_draws;
    // A 64th of a pixel is less than the GPU places a corner by.
    if (got && apart(got, want) < 1.0f / 64 && fabsf((float)got->alpha - alpha) <= 1.01f) continue;
    if (s_fail++ < 8)
      printf("FAIL %s, clip %s at frame %.3f: part %u is %.2f px off, alpha %d (want %.1f)\n", name, c->name, at, get16(d), got ? apart(got, want) : -1.0f,
             got ? got->alpha : 0, alpha);
  }
  return seen;
}

// 35 s as the console shows them, then as after frames held up, and what is around the clip's own end.
static void run(Otanim* a, int clip, const char* name) {
  static const double STEPS[] = {1 / 59.94, 1 / 59.94, 2 / 59.94, 0.0041, 1 / 59.94, 0.0231, 0.0502, 0};
  for (int i = 0; i < 2100; ++i) look(a, clip, i / 59.94, name);
  double at = 0;
  for (int i = 0; at < 35; at += STEPS[i++ % 8]) look(a, clip, at, name);
  const double end = a->clips[clip].frame_count / (double)a->clips[clip].fps;
  for (int i = -40; i < 40; ++i) look(a, clip, end + i / 600.0, name);
}

// A part that stands, turns and stands again; one that is turned over; one that is there now and then.
static void made(void) {
  enum { FRAMES = 48 };
  static unsigned char bytes[FRAMES][2 + 3 * DRAW_BYTES];
  static unsigned char* frames[FRAMES];
  static OtPart parts[3];
  OtClip clip = {.name = "made", .fps = 60, .loops = 1, .loop_from = 5, .frame_count = FRAMES, .frames = frames};
  Otanim a = {.tex = gfx_texture_create((uint32_t[64]){0}, 8, 8), .vx1 = 1920, .vy1 = 276, .unit = 0.5f, .parts = parts, .nparts = 3, .clips = &clip, .nclips = 1};
  for (int p = 0; p < 3; ++p) parts[p] = (OtPart){.u = {0, 8, 8, 0}, .v = {0, 0, 8, 8}, .x1 = 8, .y1 = 8, .blend = GFX_BLEND_ALPHA};
  for (int f = 0; f < FRAMES; ++f) {
    unsigned char* b = frames[f] = bytes[f];
    int n = 0;
    for (int p = 0; p < 3; ++p) {
      if (p == 2 && f % 12 > 7) continue;
      const int turn = p == 0 && f % 16 >= 8 ? 30 : 0, side = p == 1 && f % 10 > 4 ? -200 : 200, x = 400 + 900 * p - 3 * f, y = 300;
      const int16_t at[8] = {(int16_t)(x - side - turn), (int16_t)(y + 200 - turn), (int16_t)(x + side - turn), (int16_t)(y + 200 + turn),
                             (int16_t)(x + side + turn), (int16_t)(y - 200 + turn), (int16_t)(x - side + turn), (int16_t)(y - 200 - turn)};
      unsigned char* d = b + 2 + n++ * DRAW_BYTES;
      d[0] = (unsigned char)p, d[1] = d[2] = 0, d[3] = d[4] = d[5] = 255, d[6] = (unsigned char)(p == 2 ? 40 + 20 * (f % 12) : 255);
      for (int k = 0; k < 8; ++k) d[7 + 2 * k] = (unsigned char)at[k], d[8 + 2 * k] = (unsigned char)((uint16_t)at[k] >> 8);
    }
    b[0] = (unsigned char)n, b[1] = 0;
  }
  run(&a, 0, "made here");
  gfx_texture_free(a.tex);
}

static void want(int ok, const char* what) {
  if (!ok) printf("FAIL %s\n", what), ++s_fail;
}
// How sharp a row of the picture is with `by` of a pixel gone, drawn as the GPU does: the mean step between pixels.
static double sharp(const uint32_t* row, int n, float by) {
  double sum = 0;
  float before = 0;
  for (int x = 0; x + 1 < n; ++x) {
    const float v = (float)(row[x] & 255) * (1 - by) + (float)(row[x + 1] & 255) * by;
    if (x) sum += fabsf(v - before);
    before = v;
  }
  return sum / (n - 2);
}
// How much that goes up and down over the four places a band at 0.75 px a frame is drawn at, of its mean.
static double flicker(const uint32_t* row, int n) {
  double least = 1e9, most = 0, sum = 0;
  for (int k = 0; k < 4; ++k) {
    const double v = sharp(row, n, 0.25f * (float)k);
    least = fmin(least, v), most = fmax(most, v), sum += v / 4;
  }
  return (most - least) / sum;
}

// A picture of three parts side by side: one that scrolls, one that stands, one that scrolls and can be seen through.
static void steadied(void) {
  enum { W = 200, H = 12, FRAMES = 6 };
  static uint32_t px[W * H], was[W * H];
  static unsigned char bytes[FRAMES][2 + 3 * DRAW_BYTES];
  static unsigned char* frames[FRAMES];
  static const int EDGES[4] = {0, 101, 150, W};
  uint32_t seed = 7;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      seed = seed * 1664525u + 1013904223u;
      const uint32_t grey = y < 4 ? (x & 1 ? 255 : 0) : y < 8 ? (x / 4 & 1 ? 200 : 60) : seed >> 24;
      px[y * W + x] = OTPV_RGBA(grey, grey, grey, x < EDGES[2] ? 255 : seed >> 16 & 255);
    }
  memcpy(was, px, sizeof px);
  OtPart parts[3];
  for (int p = 0; p < 3; ++p) parts[p] = (OtPart){.x0 = (float)EDGES[p], .x1 = (float)EDGES[p + 1], .y1 = H};
  for (int f = 0; f < FRAMES; ++f) {
    frames[f] = bytes[f];
    bytes[f][0] = 3;
    for (int p = 0; p < 3; ++p) {
      unsigned char* d = bytes[f] + 2 + p * DRAW_BYTES;
      d[0] = (unsigned char)p;
      d[7] = (unsigned char)(p == 1 ? 50 : 50 - 3 * f);
      d[9] = (unsigned char)(50 + f);  // up and down is no matter
    }
  }
  OtClip clip = {.name = "made", .fps = 60, .frame_count = FRAMES, .frames = frames};
  Otanim a = {.px = px, .px_w = W, .px_h = H, .parts = parts, .nparts = 3, .clips = &clip, .nclips = 1};
  steady(&a);
  int stands = 1, opaque = 1, alike = 1;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const uint32_t* row = was + y * W;
      const int p = x < EDGES[1] ? 0 : x < EDGES[2] ? 1 : 2;
      if (p == 1) stands &= px[y * W + x] == row[x];
      if (p == 0) opaque &= px[y * W + x] >> 24 == 255;
      if (p == 1) continue;
      // By the rule alone, and nothing of a neighbour.
      const uint32_t* from[5];
      for (int k = 0; k < 5; ++k) from[k] = row + (int)fmin(EDGES[p + 1] - 1, fmax(EDGES[p], x + k - 2));
      const uint32_t by_rule = steady_pixel(from), got = px[y * W + x];
      alike &= by_rule == got || (!(by_rule >> 24) && !(got >> 24));
    }
  want(stands, "a part that stands is changed");
  want(opaque, "an opaque part can be seen through");
  want(alike, "a part that scrolls is not what the rule says");
  int flat = 1;
  for (int x = 2; x < EDGES[1] - 2; ++x) flat &= abs((int)(px[W + x] & 255) - 128) <= 1;
  want(flat, "lines of one pixel are left");
  want(sharp(px + 5 * W, 100, 0) > 0.9 * sharp(was + 5 * W, 100, 0), "lines of four pixels are blurred");
  double before = 0, after = 0;
  for (int y = 8; y < H; ++y) before += flicker(was + y * W, 100) / 4, after += flicker(px + y * W, 100) / 4;
  printf("a scrolling picture's sharpness goes up and down by %.0f%% of it, %.0f%% as it is stored\n", 100 * before, 100 * after);
  want(after < 0.75 * before, "it flickers as before");
}

int main(int argc, char** argv) {
  static const char* const FILES[] = {"header/common_0", "header/dojo", "scene/common_0", "clear/common_0", "crowd/common_0", "footer/common_0",
                                      "renda/common_0", "dancers/common_0_0"};
  if (argc < 2) return 2;
  made();
  steadied();
  for (unsigned i = 0; i < sizeof FILES / sizeof *FILES; ++i) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s.otanim", argv[1], FILES[i]);
    Otanim* a = otanim_open_all(path, OTANIM_HALVED | OTANIM_STEADY, 1);
    if (!a) {
      printf("FAIL %s: not read\n", path);
      s_fail = 1;
      continue;
    }
    for (int k = 0; k < otanim_clip_count(a); ++k) run(a, k, FILES[i]);
    otanim_free(a);
  }
  printf("%d frames, %d parts drawn\n", s_frames, s_draws);
  puts(s_fail ? "FAILED" : "all is well");
  return s_fail != 0;
}
