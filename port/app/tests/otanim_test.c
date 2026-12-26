// What otanim.c draws of a clip, frame after frame for longer than 30 s and at uneven steps, by Otanim.cs's FrameAt and
// Sample worked out here a second time: each part, its corners and how much of it is seen. No part may be gone for
// one frame alone, or jump, that is not so in the file.
//   otanim_test <stage dir>
#include <math.h>
#include <stdio.h>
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

int main(int argc, char** argv) {
  static const char* const FILES[] = {"header/common_0", "header/dojo", "scene/common_0", "clear/common_0", "crowd/common_0", "footer/common_0",
                                      "renda/common_0", "dancers/common_0_0"};
  if (argc < 2) return 2;
  made();
  for (unsigned i = 0; i < sizeof FILES / sizeof *FILES; ++i) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s.otanim", argv[1], FILES[i]);
    Otanim* a = otanim_open_all(path, OTANIM_HALVED, 1);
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
