#include "gfx_cover.h"

#include <stdlib.h>
#include <string.h>

#include "work.h"

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

// By cells of 8 x 8 texels. A bilinear read reaches one texel further, so a cell is what it and the texels
// around it are. An alpha of 254 counts as opaque: the artwork is strewn with it, where a tool rounded 255 down,
// and it lets through a 255th of what is behind.
#define OPAQUE(all) (((all) >> 24 | 1) == 0xFF)
#define CELL 8
#define LEAST 1024  // texels: fewer are not worth a rectangle
enum { CLEAR, SOFT, SOLID };

typedef struct { uint8_t x0, y0, x1, y1; } CellRect;  // cells, from the part's first
typedef struct {
  uint16_t x, y;       // the part, in cells
  uint8_t w, h, used, whole, opaque;
  uint8_t softs, solids;
  CellRect soft[GFX_COVER_SOFT], solid[GFX_COVER_SOLID];
} Plan;

#define PLANS 128
struct GfxCover {
  int w, h, cw, ch;
  int sheet;
  Plan all[2];  // of a picture that is no sheet: blended, and opaque
  Plan* plans;  // else PLANS of them, once there is one
  int planned;
  uint8_t cells[];
};

// The alphas of n colours: all of them (`and`) and any of them (`or`).
static void alphas(const uint32_t* p, int n, uint32_t* all, uint32_t* any) {
  uint32_t a = *all, o = *any;
#ifdef __ARM_NEON
  if (n >= 4) {
    uint32x4_t va = vdupq_n_u32(a), vo = vdupq_n_u32(o);
    for (; n >= 4; n -= 4, p += 4) {
      const uint32x4_t v = vld1q_u32(p);
      va = vandq_u32(va, v);
      vo = vorrq_u32(vo, v);
    }
    const uint32x2_t ha = vand_u32(vget_low_u32(va), vget_high_u32(va)), ho = vorr_u32(vget_low_u32(vo), vget_high_u32(vo));
    a = vget_lane_u32(ha, 0) & vget_lane_u32(ha, 1);
    o = vget_lane_u32(ho, 0) | vget_lane_u32(ho, 1);
  }
#endif
  for (; n > 0; --n, ++p) {
    a &= *p;
    o |= *p;
  }
  *all = a;
  *any = o;
}

static void make(const GfxCover* c, Plan* p);

GfxCover* gfx_cover_of(const uint32_t* px, int w, int h, int sheet) {
  if (!px || w < 1 || h < 1 || w > 4096 || h > 4096 || (long)w * h < 2 * LEAST) return NULL;
  const int cw = (w + CELL - 1) / CELL, ch = (h + CELL - 1) / CELL;
  GfxCover* c = (GfxCover*)calloc(1, sizeof *c + (size_t)cw * (size_t)ch);
  if (!c) return NULL;
  c->w = w;
  c->h = h;
  c->cw = cw;
  c->ch = ch;
  int plain = 1;
  const int was = work_on(WORK_DECODE);
  for (int j = 0; j < ch; ++j) {
    const int y0 = j ? j * CELL - 1 : 0, y1 = (j + 1) * CELL + 1 < h ? (j + 1) * CELL + 1 : h;
    for (int i = 0; i < cw; ++i) {
      const int x0 = i ? i * CELL - 1 : 0, x1 = (i + 1) * CELL + 1 < w ? (i + 1) * CELL + 1 : w;
      uint32_t all = 0xFFFFFFFFu, any = 0;
      for (int y = y0; y < y1 && !(!OPAQUE(all) && any >> 24); ++y) alphas(px + (size_t)y * (size_t)w + x0, x1 - x0, &all, &any);
      const int is = OPAQUE(all) ? SOLID : any >> 24 ? SOFT : CLEAR;
      if (is != SOFT) plain = 0;
      c->cells[j * cw + i] = (uint8_t)is;
    }
  }
  work_on(was);
  if (plain) {
    free(c);
    return NULL;
  }
  c->sheet = sheet || cw > 255 || ch > 255;
  for (int k = 0; k < 2 && !c->sheet; ++k) {
    c->all[k] = (Plan){.w = (uint8_t)cw, .h = (uint8_t)ch, .used = 1, .opaque = (uint8_t)k};
    make(c, &c->all[k]);
  }
  return c;
}

void gfx_cover_free(GfxCover* c) {
  if (!c) return;
  free(c->plans);
  free(c);
}

static int area(CellRect r) { return (r.x1 - r.x0) * (r.y1 - r.y0); }

// The largest rectangle of SOLID cells in a w x h grid.
static CellRect largest_solid(const uint8_t* cells, int w, int h) {
  uint8_t up[256], from[257], height[257];
  CellRect best = {0, 0, 0, 0};
  memset(up, 0, sizeof up);
  for (int y = 0; y < h; ++y) {
    int n = 0;
    for (int x = 0; x <= w; ++x) {
      const int now = x < w ? (up[x] = (uint8_t)(cells[y * w + x] == SOLID ? up[x] + 1 : 0)) : 0;
      int start = x;
      while (n && height[n - 1] >= now) {
        --n;
        start = from[n];
        const CellRect r = {(uint8_t)start, (uint8_t)(y + 1 - height[n]), (uint8_t)x, (uint8_t)(y + 1)};
        if (area(r) > area(best)) best = r;
      }
      if (now) {
        from[n] = (uint8_t)start;
        height[n++] = (uint8_t)now;
      }
    }
  }
  return best;
}

static void hold(CellRect* r, int x0, int x1, int y) {
  if (r->x0 == r->x1) { *r = (CellRect){(uint8_t)x0, (uint8_t)y, (uint8_t)x1, (uint8_t)(y + 1)}; return; }
  if (x0 < r->x0) r->x0 = (uint8_t)x0;
  if (x1 > r->x1) r->x1 = (uint8_t)x1;
  if (y < r->y0) r->y0 = (uint8_t)y;
  if (y + 1 > r->y1) r->y1 = (uint8_t)(y + 1);
}

// Shrinks `r` to what is not CLEAR, and finds the cut into two that saves the most of it. Returns how much.
static int best_cut(const uint8_t* cells, int w, CellRect* r, CellRect* a, CellRect* b) {
  CellRect rows[256], columns[256], bounds = {0, 0, 0, 0};
  memset(rows, 0, sizeof rows);
  memset(columns, 0, sizeof columns);
  for (int y = r->y0; y < r->y1; ++y) {
    const uint8_t* row = cells + y * w;
    int first = r->x0, last = r->x1;
    while (first < last && !row[first]) ++first;
    while (last > first && !row[last - 1]) --last;
    if (first == last) continue;
    hold(&rows[y], first, last, y);
    hold(&bounds, first, last, y);
    for (int x = first; x < last; ++x)
      if (row[x]) hold(&columns[x], x, x + 1, y);
  }
  *r = bounds;
  int best = 0;
  for (int across = 0; across < 2; ++across) {
    const CellRect* lines = across ? columns : rows;
    const int from = across ? bounds.x0 : bounds.y0, to = across ? bounds.x1 : bounds.y1;
    CellRect after[257] = {{0, 0, 0, 0}}, before = {0, 0, 0, 0};
    for (int i = to - 1; i > from; --i) {
      after[i] = i + 1 < to ? after[i + 1] : before;
      for (int e = 0; e < 2 && lines[i].x0 != lines[i].x1; ++e) hold(&after[i], lines[i].x0, lines[i].x1, e ? lines[i].y1 - 1 : lines[i].y0);
    }
    for (int i = from + 1; i < to; ++i) {
      for (int e = 0; e < 2 && lines[i - 1].x0 != lines[i - 1].x1; ++e)
        hold(&before, lines[i - 1].x0, lines[i - 1].x1, e ? lines[i - 1].y1 - 1 : lines[i - 1].y0);
      const int saved = area(bounds) - area(before) - area(after[i]);
      if (saved > best) {
        best = saved;
        *a = before;
        *b = after[i];
      }
    }
  }
  return best;
}

int gfx_cover_made;  // so far, for the renderers' statistics
static void make(const GfxCover* c, Plan* p) {
  __atomic_add_fetch(&gfx_cover_made, 1, __ATOMIC_RELAXED);
  const int w = p->w, h = p->h;
  uint8_t* cells = (uint8_t*)malloc((size_t)w * (size_t)h);
  p->whole = 1;
  if (!cells) return;
  for (int y = 0; y < h; ++y) memcpy(cells + y * w, c->cells + (p->y + y) * c->cw + p->x, (size_t)w);
  // A small picture may be drawn large: what counts is its share.
  int least = w * h / 16;
  if (least > LEAST / (CELL * CELL)) least = LEAST / (CELL * CELL);
  if (least < 1) least = 1;
  while (p->opaque && p->solids < GFX_COVER_SOLID) {
    const CellRect r = largest_solid(cells, w, h);
    if (area(r) < (p->solids ? (least + 1) / 2 : least) || !area(r)) break;  // more of them cost next to nothing
    p->solid[p->solids++] = r;
    for (int y = r.y0; y < r.y1; ++y) memset(cells + y * w + r.x0, CLEAR, (size_t)(r.x1 - r.x0));  // needs no other
  }
  CellRect a[GFX_COVER_SOFT], b[GFX_COVER_SOFT];
  int gain[GFX_COVER_SOFT];
  p->soft[0] = (CellRect){0, 0, (uint8_t)w, (uint8_t)h};
  gain[0] = best_cut(cells, w, &p->soft[0], &a[0], &b[0]);
  int n = area(p->soft[0]) > 0;
  while (n && n < GFX_COVER_SOFT) {
    int k = 0;
    for (int i = 1; i < n; ++i)
      if (gain[i] > gain[k]) k = i;
    if (gain[k] < least) break;
    p->soft[n] = b[k];
    p->soft[k] = a[k];
    gain[k] = best_cut(cells, w, &p->soft[k], &a[k], &b[k]);
    gain[n] = best_cut(cells, w, &p->soft[n], &a[n], &b[n]);
    ++n;
  }
  p->softs = (uint8_t)n;
  free(cells);
  p->whole = !p->solids && n == 1 && area(p->soft[0]) > w * h - least;
}

// Along one axis, a piece shows `size` texels from `from` on as `shown` pixels from `to` on.
typedef struct { float from, end, to, stop, scale, back, low, high; } Axis;
typedef struct { float at, to; } Edge;

static Axis axis_of(float from, float size, float to, float shown) {
  const Axis a = {from, from + size, to, to + shown, shown / size, size / shown, size < 0 ? from + size : from, size < 0 ? from : from + size};
  return a;
}

// Where it is cut is a 256th of a pixel, which a float holds exactly: parts that meet leave no gap.
static inline Edge edge(const Axis* a, float at) {
  if (at == a->from) return (Edge){a->from, a->to};
  if (at == a->end) return (Edge){a->end, a->stop};
  const float cut = a->to + (at - a->from) * a->scale + 49152.0f - 49152.0f;  // these floats are a 256th apart
  return (Edge){a->from + (cut - a->to) * a->back, cut};
}

// The cells `first` .. `end` of it; 0 when it shows none of them.
static inline int span(const Axis* a, int first, int end, Edge* e) {
  float low = (float)(first * CELL), high = (float)(end * CELL);
  if (low < a->low) low = a->low;
  if (high > a->high) high = a->high;
  if (low >= high) return 0;
  const int back = a->low != a->from;
  e[back] = edge(a, low);
  e[!back] = edge(a, high);
  return 1;
}

static int within(const CellRect* r, int n, const Plan* p, const Axis* x, const Axis* y, GfxPiece* out) {
  int count = 0;
  for (; n > 0; --n, ++r) {
    Edge u[2], v[2];
    if (!span(x, p->x + r->x0, p->x + r->x1, u) || !span(y, p->y + r->y0, p->y + r->y1, v)) continue;
    out[count++] = (GfxPiece){u[0].at, v[0].at, u[1].at - u[0].at, v[1].at - v[0].at, u[0].to, v[0].to, u[1].to - u[0].to, v[1].to - v[0].to};
  }
  return count;
}

// A scene that begins shows dozens of parts at once, and finding all of theirs would hold that frame up.
static int g_left = 1 << 30, g_most = 1 << 30;
void gfx_cover_frame(int cells) { g_left = g_most = cells; }

// What was found for a part of a sheet, or is now.
static const Plan* plan_of(GfxCover* c, const Axis* x, const Axis* y, int opaque) {
  const int cx = (int)x->low / CELL, cy = (int)y->low / CELL;
  int w = (int)x->high / CELL, h = (int)y->high / CELL;
  w += (float)(w * CELL) < x->high;
  h += (float)(h * CELL) < y->high;
  w -= cx;
  h -= cy;
  if (w > 255 || h > 255 || (!c->plans && !(c->plans = (Plan*)calloc(PLANS, sizeof(Plan))))) return NULL;
  unsigned at = ((unsigned)cx * 31u + (unsigned)cy * 131u + (unsigned)w * 17u + (unsigned)h * 7u + (unsigned)opaque) % PLANS;
  Plan* p;
  while ((p = &c->plans[at])->used && !(p->x == cx && p->y == cy && p->w == w && p->h == h && p->opaque == opaque)) at = (at + 1) % PLANS;
  if (p->used) return p;
  if (g_left < w * h && g_left < g_most) return NULL;  // a later frame does it
  g_left -= w * h;
  if (c->planned >= PLANS * 3 / 4) {
    memset(c->plans, 0, PLANS * sizeof(Plan));
    c->planned = 0;
  }
  ++c->planned;
  *p = (Plan){.x = (uint16_t)cx, .y = (uint16_t)cy, .w = (uint8_t)w, .h = (uint8_t)h, .used = 1, .opaque = (uint8_t)opaque};
  make(c, p);
  return p;
}

int gfx_cover_plan(GfxCover* c, const GfxPiece* g, int opaque, GfxCoverPlan* out) {
  if (!c) return 0;
  const float shown = g->dw * g->dh;
  if (shown < GFX_COVER_LEAST && shown > -GFX_COVER_LEAST) return 0;
  if (g->sw == 0 || g->sh == 0) return 0;
  const Axis x = axis_of(g->sx, g->sw, g->dx, g->dw), y = axis_of(g->sy, g->sh, g->dy, g->dh);
  if (!(x.low >= 0 && y.low >= 0 && x.high <= (float)c->w && y.high <= (float)c->h)) return 0;
  const Plan* p = c->sheet ? plan_of(c, &x, &y, opaque != 0) : &c->all[opaque != 0];
  if (!p || p->whole) return 0;
  out->softs = within(p->soft, p->softs, p, &x, &y, out->soft);
  out->solids = within(p->solid, p->solids, p, &x, &y, out->solid);
  return 1;
}

void gfx_cover_fold(const float under[4], const float over[4], float out[4]) {
  const float left = 1.0f - over[3], a = under[3] * left + over[3];
  for (int c = 0; c < 3; ++c) out[c] = a > 0.0f ? (under[c] * under[3] * left + over[c] * over[3]) / a : 0;
  out[3] = a;
}
