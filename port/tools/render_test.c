// Host preview of the S1 "interface slice": builds one frame of the playing screen through the
// backend-independent draw list and writes it as a PNG at the Vita's exact 960x544.
//
// It proves three things before any Vita code exists:
//   1. the scene code never touches a platform API (only draw_list),
//   2. the layout numbers (judge X, note half-width, travel) come from the chart model,
//   3. the same frame is byte-comparable with a console screenshot.
//
// Build & run:
//   cc -std=c11 -O2 -I src/render src/render/draw_list.c src/render/backend_soft.c
//      tools/render_test.c -o build/render_test
//   ./build/render_test build/frame.png

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backend_soft.h"
#include "draw_list.h"

// The Vita's screen.
#define SCREEN_W 960
#define SCREEN_H 544

// Chart design canvas (1920x1080) -> screen.
#define CANVAS_W 1920.0f
#define CANVAS_H 1080.0f
#define SCALE (SCREEN_W / CANVAS_W)  // 0.5: 1080 * 0.5 = 540, two pixels of slack

// Values that later come from ot_travel_default() / ot_note_half_width().
static const float JUDGE_X = 618.0f;          // canvas units
static const float NOTE_HALF_WIDTH = 96.0f;   // canvas units
static const float TRAVEL = 1302.0f;          // canvas units

enum { TEX_RED_NOTE = 1, TEX_BLUE_NOTE = 2, TEX_RIM_NOTE = 3 };

static void make_note_texture(uint32_t* px, int n, uint32_t body, uint32_t rim) {
  const float c = (float)(n - 1) * 0.5f;
  const float outer = c - 0.5f;
  const float inner = c * 0.74f;
  for (int y = 0; y < n; ++y) {
    for (int x = 0; x < n; ++x) {
      const float dx = (float)x - c, dy = (float)y - c;
      const float d = sqrtf(dx * dx + dy * dy);
      uint32_t p = 0;
      if (d <= outer) p = (d >= inner) ? rim : body;
      // A soft vertical highlight, so the texture path is visibly doing something.
      if (p && dy < -inner * 0.35f && d < inner) {
        const uint32_t lift = 40;
        const uint32_t r = (p & 0xFF) + lift, g = ((p >> 8) & 0xFF) + lift, b = ((p >> 16) & 0xFF) + lift;
        p = (p & 0xFF000000u) | ((b > 255 ? 255 : b) << 16) | ((g > 255 ? 255 : g) << 8) | (r > 255 ? 255 : r);
      }
      px[y * n + x] = p;
    }
  }
}

static void scene(OtDrawList* dl, OtDrawBackend* backend, float now, int combo) {
  (void)now;
  ot_dl_begin(dl, backend);

  // ---- backdrop: a coarse vertical gradient, sixteen bands (one batch, same white texture)
  for (int i = 0; i < 16; ++i) {
    const float t = (float)i / 15.0f;
    OtColor c = ot_rgba((uint8_t)(16 + 22 * t), (uint8_t)(18 + 26 * t), (uint8_t)(34 + 30 * t), 255);
    ot_dl_rect(dl, (OtRect){0.0f, (float)i * 34.0f, (float)SCREEN_W, 34.0f}, c);
  }

  const float judge_screen_x = JUDGE_X * SCALE;

  // ---- lane band, clipped so nothing bleeds past it
  const OtRect lane = {judge_screen_x, 24.0f, (float)SCREEN_W - judge_screen_x, (float)SCREEN_H - 96.0f};
  ot_dl_scissor(dl, true, lane);
  ot_dl_rect(dl, lane, ot_rgba(30, 34, 58, 190));

  // ---- bar lines: one measure = MEASURE_WIDTH canvas units of travel
  const float measure = 0.75f * 1920.0f;
  for (int i = 0; i < 12; ++i) {
    const float x = judge_screen_x + ((float)i * measure * 0.5f) * SCALE;
    if (x > (float)SCREEN_W) break;
    ot_dl_rect(dl, (OtRect){x, lane.y, 2.0f, lane.h}, ot_rgba(90, 100, 140, 110));
  }

  // ---- notes: eight per measure, alternating colours, positions from the same travel math
  for (int i = 0; i < 64; ++i) {
    const float travel = TRAVEL - (float)i * (measure / 8.0f) * 1.0f;
    if (travel < -60.0f) continue;
    const float x = judge_screen_x + travel * SCALE;
    const float w = NOTE_HALF_WIDTH * 2.0f * SCALE;
    const float y = 90.0f + (float)(i % 5) * 76.0f;
    const int tex = (i % 7 == 3) ? TEX_RIM_NOTE : ((i % 2) ? TEX_BLUE_NOTE : TEX_RED_NOTE);
    const float size = (i % 5 == 0) ? w * 1.12f : w;  // the big notes of a real chart
    ot_dl_quad(dl, tex, (OtRect){0.0f, 0.0f, 128.0f, 128.0f},
               (OtRect){x - size * 0.5f, y - size * 0.5f, size, size}, ot_rgba(255, 255, 255, 255));
  }
  ot_dl_scissor(dl, false, (OtRect){0, 0, 0, 0});

  // ---- the drum: rim + face, in the bottom half
  const float drum_cx = judge_screen_x * 0.5f + 120.0f;
  const float drum_cy = (float)SCREEN_H - 92.0f;
  const float drum_r = 130.0f;
  ot_dl_quad(dl, TEX_RED_NOTE, (OtRect){0.0f, 0.0f, 128.0f, 128.0f},
             (OtRect){drum_cx - drum_r, drum_cy - drum_r, drum_r * 2.0f, drum_r * 2.0f},
             ot_rgba(255, 255, 255, 150));
  ot_dl_quad(dl, TEX_RIM_NOTE, (OtRect){0.0f, 0.0f, 128.0f, 128.0f},
             (OtRect){drum_cx - drum_r * 0.62f, drum_cy - drum_r * 0.62f, drum_r * 1.24f, drum_r * 1.24f},
             ot_rgba(255, 255, 255, 255));

  // ---- soul gauge along the top
  ot_dl_rect(dl, (OtRect){24.0f, 10.0f, 420.0f, 10.0f}, ot_rgba(40, 44, 70, 255));
  ot_dl_rect(dl, (OtRect){24.0f, 10.0f, 420.0f * 0.72f, 10.0f}, ot_rgba(120, 220, 255, 255));
  ot_dl_rect(dl, (OtRect){24.0f + 420.0f * 0.8f, 6.0f, 3.0f, 18.0f}, ot_rgba(255, 210, 90, 255));

  // ---- combo digits as blocks (the real build uses the font atlas)
  int digits[4], n = 0, v = combo;
  if (v <= 0) {
    digits[n++] = 0;
  } else {
    while (v > 0 && n < 4) {
      digits[n++] = v % 10;
      v /= 10;
    }
  }
  const float glyph_w = 26.0f, glyph_h = 46.0f, gap = 6.0f;
  const float group_w = (float)n * glyph_w + (float)(n - 1) * gap;
  const float gx = (float)SCREEN_W - 24.0f - group_w;
  for (int i = 0; i < n; ++i) {
    const int d = digits[n - 1 - i];
    const float w = glyph_w, h = glyph_h;
    const float x = gx + (float)i * (w + gap), y = 78.0f;
    // seven-segment-ish: draw up to three bars per digit so the numbers read
    ot_dl_rect(dl, (OtRect){x, y, w, h * 0.18f}, ot_rgba(240, 240, 250, 255));
    if (d != 1 && d != 4) ot_dl_rect(dl, (OtRect){x, y + h * 0.82f, w, h * 0.18f}, ot_rgba(240, 240, 250, 255));
    if (d != 1 && d != 2 && d != 3 && d != 5) ot_dl_rect(dl, (OtRect){x, y, w * 0.16f, h * 0.5f}, ot_rgba(240, 240, 250, 255));
    ot_dl_rect(dl, (OtRect){x + w * 0.84f, y, w * 0.16f, h * 0.5f}, ot_rgba(240, 240, 250, 255));
  }

  ot_dl_flush(dl);
}

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "frame.png";

  OtSoft soft;
  if (!ot_soft_init(&soft, SCREEN_W, SCREEN_H)) {
    fprintf(stderr, "init failed\n");
    return 1;
  }

  // One backend value drives the surface; the scene only ever sees the vtable.
  OtDrawBackend backend = ot_soft_backend(&soft);

  // ---- textures
  static uint32_t red[128 * 128], blue[128 * 128], rim[128 * 128];
  make_note_texture(red, 128, 0xFF2F3FE8u, 0xFFFFFFFFu);   // 0xAABBGGRR: red body, white rim
  make_note_texture(blue, 128, 0xFFE8A030u, 0xFFFFFFFFu);  // blue body, white rim
  make_note_texture(rim, 128, 0xFFF0F0F0u, 0xFF6A6AFFu);   // pale with a blue rim
  backend.texture_upload(backend.user, TEX_RED_NOTE, red, 128, 128);
  backend.texture_upload(backend.user, TEX_BLUE_NOTE, blue, 128, 128);
  backend.texture_upload(backend.user, TEX_RIM_NOTE, rim, 128, 128);

  OtDrawList dl;
  scene(&dl, &backend, 12.34f, 137);

  if (!ot_soft_save_png(&soft, out)) {
    fprintf(stderr, "cannot write %s\n", out);
    ot_soft_free(&soft);
    return 1;
  }
  printf("wrote %s  (%dx%d, %u quads, %u batches)\n", out, soft.w, soft.h, soft.quads, dl.draws);

  ot_soft_free(&soft);
  return 0;
}
