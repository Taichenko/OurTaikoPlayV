// Host-only software backend: rasterises the draw list into an RGBA8 buffer.
//
// It exists so the S1 "界面切片" can be previewed on a desktop at the Vita's exact 960x544 and
// diffed against a console screenshot (docs/SCOPE_PLAN.md §2.2). Not for the console.
#ifndef OT_BACKEND_SOFT_H
#define OT_BACKEND_SOFT_H

#include <stdbool.h>
#include <stdint.h>

#include "draw_list.h"

#define OT_SOFT_MAX_TEX 64

typedef struct {
  int id, w, h;
  uint32_t* px;
} OtSoftTex;

typedef struct {
  int w, h;
  uint32_t* px;
  OtSoftTex tex[OT_SOFT_MAX_TEX];
  int ntex;
  bool scissor_on;
  OtRect scissor;
  unsigned quads;  // rasterised quads, for diagnostics
} OtSoft;

bool ot_soft_init(OtSoft* s, int w, int h);
void ot_soft_free(OtSoft* s);
OtDrawBackend ot_soft_backend(OtSoft* s);

// Writes the surface as a PNG (stored, uncompressed deflate) — no dependency on zlib/libpng.
bool ot_soft_save_png(const OtSoft* s, const char* path);

#endif  // OT_BACKEND_SOFT_H
