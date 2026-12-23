// Backend-independent 2D draw list.
//
// The layout/scene code only ever produces axis-aligned textured quads, so this is the whole
// rendering interface: solid rectangles are quads of the magic white texture (id 0), and text is
// quads of a pre-baked font atlas. That keeps every backend small — vita2d, SDL2, and the
// software rasteriser used for desktop previews and screenshot diffs.
//
// Frame flow:
//   ot_dl_begin(&dl, backend);
//   ... ot_dl_rect / ot_dl_quad / ot_dl_scissor ...
//   ot_dl_flush(&dl);            // hands the last batch to the backend
//   backend->present(...)        // the backend swaps/reads its surface
#ifndef OT_DRAW_LIST_H
#define OT_DRAW_LIST_H

#include <stdbool.h>
#include <stdint.h>

#define OT_TEX_WHITE 0

typedef struct {
  float x, y, w, h;
} OtRect;

typedef struct {
  uint8_t r, g, b, a;
} OtColor;

typedef struct {
  float x, y, u, v;
  uint32_t color;  // 0xAABBGGRR, premultiplication is the backend's business
} OtVertex;

typedef struct OtDrawBackend {
  void *user;
  // Upload RGBA8 pixels under an id the draw list will then refer to.
  bool (*texture_upload)(void *user, int id, const void *rgba, int w, int h);
  // Clip subsequent batches. `on` = false restores the whole target.
  void (*set_scissor)(void *user, bool on, OtRect rect);
  // One batch: `nverts` vertices, every 4 of them one quad (TL, TR, BR, BL).
  void (*batch)(void *user, int texture, const OtVertex *verts, int nverts);
} OtDrawBackend;

#define OT_DL_MAX_VERTS 8192

typedef struct {
  OtDrawBackend *backend;
  OtVertex verts[OT_DL_MAX_VERTS];
  int nverts;
  int texture;      // texture of the batch being built, -1 when empty
  OtRect scissor;
  bool scissor_on;
  unsigned draws;   // batches submitted since the frame began: the budget counter
} OtDrawList;

void ot_dl_begin(OtDrawList *dl, OtDrawBackend *backend);
void ot_dl_quad(OtDrawList *dl, int texture, OtRect src, OtRect dst, OtColor tint);
void ot_dl_rect(OtDrawList *dl, OtRect dst, OtColor tint);
void ot_dl_scissor(OtDrawList *dl, bool on, OtRect rect);
void ot_dl_flush(OtDrawList *dl);

static inline OtColor ot_rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  OtColor c = {r, g, b, a};
  return c;
}

static inline uint32_t ot_pack(OtColor c) {
  return (uint32_t)c.a << 24 | (uint32_t)c.b << 16 | (uint32_t)c.g << 8 | (uint32_t)c.r;
}

#endif  // OT_DRAW_LIST_H
