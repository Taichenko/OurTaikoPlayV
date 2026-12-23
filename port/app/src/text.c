#include "text.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "gfx.h"
#include "ui_font.h"

// TextMesh Pro's mobile SDF shader with the UI faces' materials (UiFonts/*SDF Outline.mat): both the
// letter's edge and the outline's are 1 / 0.7071 pixels soft, of which two at 1920x1080 make one here:
// seen through that one, an edge is about a pixel soft. White on black, for the colour is a tint.
#define OUTLINE_EM 0.125f

// ---------------------------------------------------------------- characters
static uint32_t next_char(const char** at) {
  const uint8_t* p = (const uint8_t*)*at;
  uint32_t c = *p++;
  if (c >= 0xC0) {
    c &= c < 0xE0 ? 0x1F : c < 0xF0 ? 0x0F : 0x07;
    while ((*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3Fu);
  }
  *at = (const char*)p;
  return c;
}

static float advance(int face, uint32_t c) {
  static struct { uint32_t key; float em; } known[2048];
  const uint32_t key = c | (uint32_t)(face + 1) << 24;
  const unsigned at = (key * 2654435761u) >> 21;
  if (known[at].key != key) {
    known[at].key = key;
    known[at].em = gfx_glyph_advance(face, c);
  }
  return known[at].em;
}

// ---------------------------------------------------------------- their pictures
#define SHEET 1024
#define SHEET_ROWS 2048
#define PICTURES 4096  // a power of two
typedef struct {
  uint32_t c, how;     // the character; face, size, place in its pixel, outline. `how` 0: free
  int16_t x, y, w, h;  // in the sheet; w 0: a blank
  int16_t left, top;   // from the origin's pixel
} Picture;
static Picture g_pictures[PICTURES];
static int g_count, g_x, g_y, g_row, g_full;
static GfxTexture* g_sheet;

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

static uint32_t value_of(float light) {
  const float v = light <= 0.0031308f ? light * 12.92f : 1.055f * powf(light, 1 / 2.4f) - 0.055f;
  return (uint32_t)(v * 255 + 0.5f);
}

// The glyph's picture, `m` pixels wider all round.
static uint32_t* paint(const GfxGlyph* g, float outline, int outlined, int m) {
  const int bw = g->w + 2 * m, bh = g->h + 2 * m, side = 2 * m + 1;
  uint32_t* out = (uint32_t*)malloc((size_t)(bw * bh) * 4);
  float* far = (float*)malloc((size_t)(bw * bh + side * side) * sizeof *far);  // pixels outside the glyph's edge
  if (!out || !far) {
    free(out);
    free(far);
    return NULL;
  }
  float* reach = far + bw * bh;  // from one pixel to those about it
  for (int i = 0; i < side * side; ++i) reach[i] = sqrtf((float)((i % side - m) * (i % side - m) + (i / side - m) * (i / side - m)));
  for (int i = 0; i < bw * bh; ++i) far[i] = 1e9f;
#define COVER(x, y) ((x) < 0 || (y) < 0 || (x) >= g->w || (y) >= g->h ? 0.0f : (float)g->cover[(y) * g->w + (x)] / 255.0f)
  for (int y = 0; y < g->h; ++y)
    for (int x = 0; x < g->w; ++x) {
      const float c = COVER(x, y);
      if (c <= 0) continue;
      float* own = &far[(y + m) * bw + x + m];
      if (c < 1) {
        *own = 0.5f - c;
      } else {
        float in = 2;
        int bare = 0;  // clear pixels about it; with none, one of the partly covered is nearer to any
        for (int k = 0; k < 9; ++k) {
          const float n = COVER(x + k % 3 - 1, y + k / 3 - 1);
          bare |= n <= 0;
          if (n < 1) in = fminf(in, (k & 1 ? 1.0f : 1.41421356f) + n - 0.5f);
        }
        *own = -in;
        if (!bare) continue;
      }
      for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
          float* at = &far[(y + j) * bw + x + i];
          const float d = reach[j * side + i] + 0.5f - c;
          if (d < *at && COVER(x + i - m, y + j - m) <= 0) *at = d;
        }
    }
#undef COVER
  for (int i = 0; i < bw * bh; ++i) {
    const float own = clamp01(0.5f - far[i]), all = outlined ? clamp01(0.5f + outline - far[i]) : own;
    out[i] = OTPV_RGB(255, 255, 255) & 0xFFFFFFu;
    if (outlined) out[i] = value_of(own) * 0x010101u;
    out[i] |= (uint32_t)(all * 255 + 0.5f) << 24;
  }
  free(far);
  return out;
}

// `size` in 1/16 pixels to the em; `fx`, `fy` in quarters.
static const Picture* picture(int face, uint32_t c, int size, int fx, int fy, int outlined) {
  const uint32_t how = 1u << 31 | (uint32_t)face << 24 | (uint32_t)size << 5 | (uint32_t)fx << 3 | (uint32_t)fy << 1 | (uint32_t)outlined;
  unsigned at = ((c * 2654435761u) ^ (how * 2246822519u)) >> 20;
  for (; g_pictures[at].how; at = (at + 1) % PICTURES)
    if (g_pictures[at].how == how && g_pictures[at].c == c) return &g_pictures[at];
  if (g_full || !g_sheet) return NULL;
  Picture p = {.c = c, .how = how};
  const float px = (float)size / 16, outline = outlined ? OUTLINE_EM * px : 0;
  GfxGlyph g;
  if (gfx_glyph(face, c, px, (float)fx / 4, (float)fy / 4, &g) && g.cover) {
    const int m = (int)ceilf(outline + 1.5f), w = g.w + 2 * m, h = g.h + 2 * m;
    if (g_x + w > SHEET) {
      g_x = 0;
      g_y += g_row;
      g_row = 0;
    }
    uint32_t* rgba = g_y + h <= SHEET_ROWS && w <= SHEET ? paint(&g, outline, outlined, m) : NULL;
    if (!rgba) {
      free(g.cover);
      g_full = 1;
      return NULL;
    }
    gfx_texture_write(g_sheet, g_x, g_y, w, h, rgba);
    free(rgba);
    p.x = (int16_t)g_x;
    p.y = (int16_t)g_y;
    p.w = (int16_t)w;
    p.h = (int16_t)h;
    p.left = (int16_t)(g.left - m);
    p.top = (int16_t)(g.top - m);
    g_x += w + 1;
    if (h + 1 > g_row) g_row = h + 1;
  }
  free(g.cover);
  g_pictures[at] = p;
  if (++g_count > PICTURES * 3 / 4) g_full = 1;
  return &g_pictures[at];
}

// ---------------------------------------------------------------- what stands still
// A text that is where it was a frame ago is made of pictures for its very place. One on the move is
// read bilinearly out of those for a whole pixel, and one that grows out of those of the next size of a
// row, so that neither needs new ones every frame.
#define SEEN 1024  // a power of two
static uint32_t g_seen[2][SEEN];
static int g_now;

static int was_there(uint32_t mark) {
  if (!mark) mark = 1;
  unsigned at = mark % SEEN;
  for (int n = 0; n < 16 && g_seen[g_now][at] && g_seen[g_now][at] != mark; ++n) at = (at + 1) % SEEN;
  g_seen[g_now][at] = mark;
  at = mark % SEEN;
  for (int n = 0; n < 16 && g_seen[!g_now][at]; ++n, at = (at + 1) % SEEN)
    if (g_seen[!g_now][at] == mark) return 1;
  return 0;
}

static int g_moving;
void text_moving(int how) { g_moving = how; }

static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

void text_frame(void) {
  g_now = !g_now;
  memset(g_seen[g_now], 0, sizeof g_seen[g_now]);
  if (g_sheet && !g_full) return;
  if (g_sheet) gfx_texture_free(g_sheet);
  g_sheet = gfx_texture_create(NULL, SHEET, SHEET_ROWS);
  memset(g_pictures, 0, sizeof g_pictures);
  g_count = g_x = g_y = g_row = g_full = 0;
}

void text_free(void) {
  gfx_texture_free(g_sheet);
  g_sheet = NULL;
}

// ---------------------------------------------------------------- texts
float text_width_in(int face, float px, const char* utf8) {
  float em = 0;
  while (utf8 && *utf8) em += advance(face, next_char(&utf8));
  return em * px;
}

float text_width(float px, const char* utf8) { return utf8 && *utf8 ? text_width_in(ui_font_pick(utf8), px, utf8) : 0; }

// from the middle of the line to its baseline, in ems: (ascent + descent) / 2 of UiFonts/*SDF.asset
static const float MIDDLE[GFX_FONT_FACES] = {0.436f, 0.38f, 0.385f};
static const float HALF_CAPITAL[GFX_FONT_FACES] = {0.375f, 0.40625f, 0.3828125f};  // their m_CapLine / 2

static void draw_line(int face, float x, float base, float px, float spacing, uint32_t color, int outline, const char* utf8) {
  if (!utf8 || !*utf8 || px < 1 || !(color >> 24)) return;
  outline = !!outline;
  int size = (int)(px * 16 + 0.5f);
  if (size > 0x7FFF) return;
  uint32_t mark = mix(2166136261u, (uint32_t)(face * 2 + outline));
  for (const char* p = utf8; *p; ++p) mark = mix(mark, (uint8_t)*p);
  int known = was_there(mix(mark, 77)), sized = was_there(mix(mark = mix(mark, (uint32_t)size), 78));
  int placed = was_there(mix(mix(mark, (uint32_t)(int)floorf(x * 8 + 0.5f)), (uint32_t)(int)floorf(base * 8 + 0.5f)));
  if (g_moving) {
    known = 1;
    placed = 0;
    sized = g_moving == 1;
  }
  const int still = !known || placed;
  if (known && !sized) {
    float next = 8;
    while (next < px && next < 200) next *= 1.189207f;
    size = (int)(next * 16 + 0.5f);
  }
  const float scale = known && !sized ? px / ((float)size / 16) : 1;
  GfxPiece pieces[256];
  int n = 0;
  if (still) base = floorf(base * 4 + 0.5f) / 4;
  while (*utf8 && n < 256) {
    const uint32_t c = next_char(&utf8);
    const float at = still ? floorf(x * 4 + 0.5f) / 4 : x, ox = still ? floorf(at) : at, oy = still ? floorf(base) : base;
    const Picture* p = picture(face, c, size, (int)((at - ox) * 4), (int)((base - oy) * 4), outline);
    if (p && p->w)
      pieces[n++] = (GfxPiece){p->x, p->y, p->w, p->h, ox + (float)p->left * scale, oy + (float)p->top * scale, (float)p->w * scale, (float)p->h * scale};
    x += advance(face, c) * px + spacing;
  }
  if (n) gfx_texture_draw_pieces(g_sheet, pieces, n, color);
}

void text_draw_in(int face, float x, float cy, float px, uint32_t color, int outline, const char* utf8) {
  draw_line(face, x, cy + px * MIDDLE[face], px, 0, color, outline, utf8);
}

float text_spaced_width(float px, float spacing, const char* utf8) {
  int n = 0;
  for (const char* p = utf8; *p; ++p) n += (*p & 0xC0) != 0x80;
  return text_width(px, utf8) + spacing * (float)(n > 0 ? n - 1 : 0);
}

void text_draw_spaced(float cx, float cy, float px, float spacing, uint32_t color, int outline, const char* utf8) {
  if (!utf8 || !*utf8) return;
  const int face = ui_font_pick(utf8);
  draw_line(face, cx - text_spaced_width(px, spacing, utf8) * 0.5f, cy + px * HALF_CAPITAL[face], px, spacing, color, outline, utf8);
}

void text_draw(float x, float cy, float px, uint32_t color, int outline, const char* utf8) {
  if (utf8 && *utf8) text_draw_in(ui_font_pick(utf8), x, cy, px, color, outline, utf8);
}
