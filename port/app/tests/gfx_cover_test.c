// What gfx_cover makes of pictures: no texel that shows is left out or blended twice, what is drawn as solid is
// opaque with all that a bilinear read reaches, and the parts lie where the whole piece has them, without gaps.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/gfx_cover.h"

enum { W = 232, H = 171 };
static uint32_t px[W * H];
static uint8_t blended[1200][1200], solid[1200][1200];

static float any(float from, float to) { return from + (to - from) * (float)rand() / (float)RAND_MAX; }

static void paint(void) {
  memset(px, 0, sizeof px);
  for (int n = 2 + rand() % 6; n > 0; --n) {
    const int x0 = rand() % W, y0 = rand() % H, x1 = x0 + 20 + rand() % 160, y1 = y0 + 20 + rand() % 120;
    const uint32_t a = rand() % 4 ? 255u - (rand() % 3 == 0) : (uint32_t)rand() % 256;
    for (int y = y0; y < y1 && y < H; ++y)
      for (int x = x0; x < x1 && x < W; ++x) px[y * W + x] = a << 24 | 0x102030;
  }
}

// The alpha at (u, v), and whether all it is read from is opaque.
static float read_at(float u, float v, int* opaque) {
  const int x = (int)floorf(u - 0.5f), y = (int)floorf(v - 0.5f);
  const float fx = u - 0.5f - (float)x, fy = v - 0.5f - (float)y;
  float a = 0;
  *opaque = 1;
  for (int k = 0; k < 4; ++k) {
    int tx = x + (k & 1), ty = y + (k >> 1);
    tx = tx < 0 ? 0 : tx >= W ? W - 1 : tx;
    ty = ty < 0 ? 0 : ty >= H ? H - 1 : ty;
    const float share = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy);
    a += share * (float)(px[ty * W + tx] >> 24);
    if (share > 0.01f && px[ty * W + tx] >> 24 < 254) *opaque = 0;
  }
  return a;
}

static int inside(float at, float from, float size) {
  const float a = fminf(from, from + size), b = fmaxf(from, from + size);
  return at >= a && at < b;
}

static void cover(uint8_t (*map)[1200], const GfxPiece* g, const GfxPiece* whole, int opaque) {
  for (int y = 0; y < 1200; ++y)
    for (int x = 0; x < 1200; ++x) {
      const float cx = (float)x + 0.5f, cy = (float)y + 0.5f;
      if (!inside(cx, g->dx, g->dw) || !inside(cy, g->dy, g->dh)) continue;
      const float u = g->sx + (cx - g->dx) / g->dw * g->sw, v = g->sy + (cy - g->dy) / g->dh * g->sh;
      const float wu = whole->sx + (cx - whole->dx) / whole->dw * whole->sw, wv = whole->sy + (cy - whole->dy) / whole->dh * whole->sh;
      assert(fabsf(u - wu) < 0.02f && fabsf(v - wv) < 0.02f);
      int all;
      read_at(wu, wv, &all);
      assert(!opaque || all);
      ++map[y][x];
    }
}

int main(void) {
  srand(7);
  int plans = 0, solids = 0;
  long shown = 0, soft = 0, hard = 0;
  assert(!gfx_cover_of(NULL, 64, 64, 0) && !gfx_cover_of(px, 8, 8, 0));
  for (int round = 0; round < 400; ++round) {
    paint();
    GfxCover* c = gfx_cover_of(px, W, H, round & 1);
    if (!c) continue;
    for (int k = 0; k < 4; ++k) {
      GfxPiece g = {0, 0, W, H, any(0, 300), any(0, 300), any(60, 800), any(60, 800)};
      if (k) {
        g.sx = any(0, W / 2);
        g.sy = (float)(rand() % (H / 2));
        g.sw = any(20, W / 2);
        g.sh = (float)(20 + rand() % (H / 2 - 20));
      }
      if (k == 2) { g.sx += g.sw; g.sw = -g.sw; }  // mirrored
      if (k == 3) { g.dy += g.dh; g.dh = -g.dh; }
      const int opaque = rand() % 4 != 0;
      GfxCoverPlan p;
      if (!gfx_cover_plan(c, &g, opaque, &p)) continue;
      ++plans;
      solids += p.solids;
      assert(p.softs <= GFX_COVER_SOFT && p.solids <= GFX_COVER_SOLID && (opaque || !p.solids));
      memset(blended, 0, sizeof blended);
      memset(solid, 0, sizeof solid);
      for (int i = 0; i < p.softs; ++i) cover(blended, &p.soft[i], &g, 0);
      for (int i = 0; i < p.solids; ++i) cover(solid, &p.solid[i], &g, 1);
      for (int y = 0; y < 1200; ++y)
        for (int x = 0; x < 1200; ++x) {
          const float cx = (float)x + 0.5f, cy = (float)y + 0.5f;
          const int in = inside(cx, g.dx, g.dw) && inside(cy, g.dy, g.dh);
          assert(blended[y][x] <= 1 && solid[y][x] <= 1 && (in || !(blended[y][x] | solid[y][x])));
          if (!in) continue;
          int all;
          const float a = read_at(g.sx + (cx - g.dx) / g.dw * g.sw, g.sy + (cy - g.dy) / g.dh * g.sh, &all);
          assert(a < 1 || blended[y][x] || solid[y][x]);
          ++shown;
          soft += blended[y][x] && !solid[y][x];
          hard += solid[y][x];
        }
    }
    gfx_cover_free(c);
  }
  // A picture that is opaque all through is one solid piece, and one that cannot be told apart none.
  for (int i = 0; i < W * H; ++i) px[i] = 0xFF000000u;
  GfxCover* c = gfx_cover_of(px, W, H, 0);
  GfxCoverPlan p;
  const GfxPiece g = {0, 0, W, H, 10, 10, W, H}, small = {0, 0, W, H, 10, 10, 20, 20};
  assert(c && gfx_cover_plan(c, &g, 1, &p) && p.solids == 1 && !p.softs);
  assert(!memcmp(&p.solid[0], &g, sizeof g) && !gfx_cover_plan(c, &g, 0, &p) && !gfx_cover_plan(c, &small, 1, &p));
  gfx_cover_free(c);
  for (int i = 0; i < W * H; ++i) px[i] = 0x80000000u;
  assert(!gfx_cover_of(px, W, H, 0));
  // So many cells a frame, or one part that has more; what was found stays.
  for (int i = 0; i < W * H; ++i) px[i] = 0xFF000000u;
  c = gfx_cover_of(px, W, H, 1);
  const GfxPiece one = {0, 0, 64, 64, 0, 0, 100, 100}, two = {64, 0, 64, 64, 0, 0, 100, 100}, three = {0, 64, 64, 64, 0, 0, 100, 100};
  gfx_cover_frame(130);
  assert(gfx_cover_plan(c, &one, 1, &p) && gfx_cover_plan(c, &two, 1, &p) && !gfx_cover_plan(c, &three, 1, &p));
  gfx_cover_frame(10);
  assert(gfx_cover_plan(c, &one, 1, &p) && gfx_cover_plan(c, &three, 1, &p) && !gfx_cover_plan(c, &g, 1, &p));
  gfx_cover_free(c);
  assert(plans > 200 && solids > 200);
  // Two colours one after the other are the one they are folded into, whatever is behind them.
  for (int n = 0; n < 2000; ++n) {
    float under[4], over[4], both[4];
    for (int k = 0; k < 4; ++k) {
      under[k] = any(0, 1);
      over[k] = any(0, 1);
    }
    if (n % 50 < 2) under[3] = (float)(n % 50);
    if (n % 70 < 2) over[3] = (float)(n % 70);
    gfx_cover_fold(under, over, both);
    for (int k = 0; k < 3; ++k) {
      const float behind = any(0, 1), once = behind + (under[k] - behind) * under[3], twice = once + (over[k] - once) * over[3];
      assert(fabsf(behind + (both[k] - behind) * both[3] - twice) < 1e-5f);
    }
  }
  printf("%d plans, of the pixels %.0f%% solid, %.0f%% blended\n", plans, 100.0 * (double)hard / (double)shown, 100.0 * (double)soft / (double)shown);
  return 0;
}
