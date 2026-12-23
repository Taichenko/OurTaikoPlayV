#include "gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_fb[OTPV_SCREEN_W * OTPV_SCREEN_H];
static int g_clip_on = 0;
static int g_cx0 = 0, g_cy0 = 0, g_cx1 = OTPV_SCREEN_W, g_cy1 = OTPV_SCREEN_H;
static int g_blend = GFX_BLEND_ALPHA;

void gfx_set_blend(int mode) { g_blend = mode; }

void gfx_soft_clear(uint32_t color) {
  for (int i = 0; i < OTPV_SCREEN_W * OTPV_SCREEN_H; ++i) g_fb[i] = color;
}

static inline void blend_px(int x, int y, uint32_t src) {
  if (x < 0 || y < 0 || x >= OTPV_SCREEN_W || y >= OTPV_SCREEN_H) return;
  if (g_clip_on && (x < g_cx0 || y < g_cy0 || x >= g_cx1 || y >= g_cy1)) return;
  const uint32_t sa = (src >> 24) & 0xFF;
  if (sa == 0) return;
  uint32_t* p = &g_fb[y * OTPV_SCREEN_W + x];
  const uint32_t sr = src & 0xFF, sg = (src >> 8) & 0xFF, sb = (src >> 16) & 0xFF;
  if (g_blend == GFX_BLEND_ADD) {
    const uint32_t d = *p;
    uint32_t r = (d & 0xFF) + (sr * sa) / 255u;
    uint32_t g = ((d >> 8) & 0xFF) + (sg * sa) / 255u;
    uint32_t b = ((d >> 16) & 0xFF) + (sb * sa) / 255u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    *p = OTPV_RGB(r, g, b);
    return;
  }
  if (sa == 255 && g_blend == GFX_BLEND_ALPHA) { *p = src; return; }
  const uint32_t d = *p;
  const uint32_t dr = d & 0xFF, dg = (d >> 8) & 0xFF, db = (d >> 16) & 0xFF;
  const uint32_t inv = 255u - sa;
  if (g_blend == GFX_BLEND_MULTIPLY) {
    const uint32_t r = ((sr * dr / 255u) * sa + dr * inv) / 255u;
    const uint32_t g = ((sg * dg / 255u) * sa + dg * inv) / 255u;
    const uint32_t b = ((sb * db / 255u) * sa + db * inv) / 255u;
    *p = OTPV_RGB(r, g, b);
    return;
  }
  if (g_blend == GFX_BLEND_SCREEN) {
    const uint32_t mr = 255u - ((255u - sr) * (255u - dr)) / 255u;
    const uint32_t mg = 255u - ((255u - sg) * (255u - dg)) / 255u;
    const uint32_t mb = 255u - ((255u - sb) * (255u - db)) / 255u;
    *p = OTPV_RGB((mr * sa + dr * inv) / 255u, (mg * sa + dg * inv) / 255u,
                  (mb * sa + db * inv) / 255u);
    return;
  }
  const uint32_t r = (sr * sa + dr * inv) / 255u;
  const uint32_t g = (sg * sa + dg * inv) / 255u;
  const uint32_t b = (sb * sa + db * inv) / 255u;
  *p = OTPV_RGB(r, g, b);
}

static uint32_t lerp_color(uint32_t a, uint32_t b, float t) {
  const float ar = (float)(a & 0xFF), ag = (float)((a >> 8) & 0xFF);
  const float ab = (float)((a >> 16) & 0xFF), aa = (float)((a >> 24) & 0xFF);
  const float br = (float)(b & 0xFF), bg = (float)((b >> 8) & 0xFF);
  const float bb = (float)((b >> 16) & 0xFF), ba = (float)((b >> 24) & 0xFF);
  return OTPV_RGBA((uint32_t)(ar + (br - ar) * t), (uint32_t)(ag + (bg - ag) * t),
                   (uint32_t)(ab + (bb - ab) * t), (uint32_t)(aa + (ba - aa) * t));
}

void gfx_rect(float x, float y, float w, float h, uint32_t color) {
  int x0 = (int)(x + 0.5f), y0 = (int)(y + 0.5f);
  int x1 = (int)(x + w + 0.5f), y1 = (int)(y + h + 0.5f);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > OTPV_SCREEN_W) x1 = OTPV_SCREEN_W;
  if (y1 > OTPV_SCREEN_H) y1 = OTPV_SCREEN_H;
  for (int py = y0; py < y1; ++py)
    for (int px = x0; px < x1; ++px) blend_px(px, py, color);
}

void gfx_rect_outline(float x, float y, float w, float h, float thick, uint32_t color) {
  gfx_rect(x, y, w, thick, color);
  gfx_rect(x, y + h - thick, w, thick, color);
  gfx_rect(x, y + thick, thick, h - thick * 2.0f, color);
  gfx_rect(x + w - thick, y + thick, thick, h - thick * 2.0f, color);
}

void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color) {
  if (r <= 0.5f) { gfx_rect(x, y, w, h, color); return; }
  if (r > w * 0.5f) r = w * 0.5f;
  if (r > h * 0.5f) r = h * 0.5f;
  int x0 = (int)floorf(x), y0 = (int)floorf(y);
  int x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > OTPV_SCREEN_W) x1 = OTPV_SCREEN_W;
  if (y1 > OTPV_SCREEN_H) y1 = OTPV_SCREEN_H;
  const float r2 = r * r;
  for (int py = y0; py < y1; ++py) {
    for (int px = x0; px < x1; ++px) {
      const float fx = (float)px + 0.5f, fy = (float)py + 0.5f;
      if (fx < x || fx > x + w || fy < y || fy > y + h) continue;
      float dx = 0.0f, dy = 0.0f;
      if (fx < x + r) dx = (x + r) - fx;
      else if (fx > x + w - r) dx = fx - (x + w - r);
      if (fy < y + r) dy = (y + r) - fy;
      else if (fy > y + h - r) dy = fy - (y + h - r);
      if (dx * dx + dy * dy <= r2) blend_px(px, py, color);
    }
  }
}

void gfx_circle(float cx, float cy, float r, uint32_t color) {
  if (r <= 0.0f) return;
  int x0 = (int)floorf(cx - r), y0 = (int)floorf(cy - r);
  int x1 = (int)ceilf(cx + r), y1 = (int)ceilf(cy + r);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > OTPV_SCREEN_W) x1 = OTPV_SCREEN_W;
  if (y1 > OTPV_SCREEN_H) y1 = OTPV_SCREEN_H;
  const float r2 = r * r;
  for (int py = y0; py < y1; ++py) {
    const float dy = (float)py + 0.5f - cy;
    for (int px = x0; px < x1; ++px) {
      const float dx = (float)px + 0.5f - cx;
      if (dx * dx + dy * dy <= r2) blend_px(px, py, color);
    }
  }
}

void gfx_circle_outline(float cx, float cy, float r, float thick, uint32_t color) {
  if (r <= 0.0f || thick <= 0.0f) return;
  const float outer = r, inner = (r - thick > 0.0f) ? (r - thick) : 0.0f;
  const float o2 = outer * outer, i2 = inner * inner;
  int x0 = (int)floorf(cx - outer), y0 = (int)floorf(cy - outer);
  int x1 = (int)ceilf(cx + outer), y1 = (int)ceilf(cy + outer);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > OTPV_SCREEN_W) x1 = OTPV_SCREEN_W;
  if (y1 > OTPV_SCREEN_H) y1 = OTPV_SCREEN_H;
  for (int py = y0; py < y1; ++py) {
    const float dy = (float)py + 0.5f - cy;
    for (int px = x0; px < x1; ++px) {
      const float dx = (float)px + 0.5f - cx;
      const float d2 = dx * dx + dy * dy;
      if (d2 <= o2 && d2 >= i2) blend_px(px, py, color);
    }
  }
}

void gfx_grad_v(float x, float y, float w, float h, uint32_t top, uint32_t bot, int bands) {
  if (bands < 1) bands = 1;
  const float bh = h / (float)bands;
  for (int i = 0; i < bands; ++i) {
    const float t = (bands == 1) ? 0.0f : (float)i / (float)(bands - 1);
    gfx_rect(x, y + bh * (float)i, w, bh + 1.0f, lerp_color(top, bot, t));
  }
}

void gfx_clip(int on, float x, float y, float w, float h) {
  g_clip_on = on;
  if (!on) return;
  g_cx0 = (int)x; g_cy0 = (int)y; g_cx1 = (int)(x + w); g_cy1 = (int)(y + h);
  if (g_cx0 < 0) g_cx0 = 0;
  if (g_cy0 < 0) g_cy0 = 0;
  if (g_cx1 > OTPV_SCREEN_W) g_cx1 = OTPV_SCREEN_W;
  if (g_cy1 > OTPV_SCREEN_H) g_cy1 = OTPV_SCREEN_H;
}

// ---------------------------------------------------------------- compact 5x7 ASCII font
static const uint8_t FONT5X7[][5] = {
  {0x00,0x00,0x00,0x00,0x00}, // ' '
  {0x00,0x00,0x5F,0x00,0x00}, // !
  {0x00,0x07,0x00,0x07,0x00}, // "
  {0x14,0x7F,0x14,0x7F,0x14}, // #
  {0x24,0x2A,0x7F,0x2A,0x12}, // $
  {0x23,0x13,0x08,0x64,0x62}, // %
  {0x36,0x49,0x55,0x22,0x50}, // &
  {0x00,0x05,0x03,0x00,0x00}, // '
  {0x00,0x1C,0x22,0x41,0x00}, // (
  {0x00,0x41,0x22,0x1C,0x00}, // )
  {0x14,0x08,0x3E,0x08,0x14}, // *
  {0x08,0x08,0x3E,0x08,0x08}, // +
  {0x00,0x50,0x30,0x00,0x00}, // ,
  {0x08,0x08,0x08,0x08,0x08}, // -
  {0x00,0x60,0x60,0x00,0x00}, // .
  {0x20,0x10,0x08,0x04,0x02}, // /
  {0x3E,0x51,0x49,0x45,0x3E}, // 0
  {0x00,0x42,0x7F,0x40,0x00}, // 1
  {0x42,0x61,0x51,0x49,0x46}, // 2
  {0x21,0x41,0x45,0x4B,0x31}, // 3
  {0x18,0x14,0x12,0x7F,0x10}, // 4
  {0x27,0x45,0x45,0x45,0x39}, // 5
  {0x3C,0x4A,0x49,0x49,0x30}, // 6
  {0x01,0x71,0x09,0x05,0x03}, // 7
  {0x36,0x49,0x49,0x49,0x36}, // 8
  {0x06,0x49,0x49,0x29,0x1E}, // 9
  {0x00,0x36,0x36,0x00,0x00}, // :
  {0x00,0x56,0x36,0x00,0x00}, // ;
  {0x08,0x14,0x22,0x41,0x00}, // <
  {0x14,0x14,0x14,0x14,0x14}, // =
  {0x00,0x41,0x22,0x14,0x08}, // >
  {0x02,0x01,0x51,0x09,0x06}, // ?
  {0x32,0x49,0x79,0x41,0x3E}, // @
  {0x7E,0x11,0x11,0x11,0x7E}, // A
  {0x7F,0x49,0x49,0x49,0x36}, // B
  {0x3E,0x41,0x41,0x41,0x22}, // C
  {0x7F,0x41,0x41,0x22,0x1C}, // D
  {0x7F,0x49,0x49,0x49,0x41}, // E
  {0x7F,0x09,0x09,0x09,0x01}, // F
  {0x3E,0x41,0x49,0x49,0x7A}, // G
  {0x7F,0x08,0x08,0x08,0x7F}, // H
  {0x00,0x41,0x7F,0x41,0x00}, // I
  {0x20,0x40,0x41,0x3F,0x01}, // J
  {0x7F,0x08,0x14,0x22,0x41}, // K
  {0x7F,0x40,0x40,0x40,0x40}, // L
  {0x7F,0x02,0x0C,0x02,0x7F}, // M
  {0x7F,0x04,0x08,0x10,0x7F}, // N
  {0x3E,0x41,0x41,0x41,0x3E}, // O
  {0x7F,0x09,0x09,0x09,0x06}, // P
  {0x3E,0x41,0x51,0x21,0x5E}, // Q
  {0x7F,0x09,0x19,0x29,0x46}, // R
  {0x46,0x49,0x49,0x49,0x31}, // S
  {0x01,0x01,0x7F,0x01,0x01}, // T
  {0x3F,0x40,0x40,0x40,0x3F}, // U
  {0x1F,0x20,0x40,0x20,0x1F}, // V
  {0x3F,0x40,0x38,0x40,0x3F}, // W
  {0x63,0x14,0x08,0x14,0x63}, // X
  {0x07,0x08,0x70,0x08,0x07}, // Y
  {0x61,0x51,0x49,0x45,0x43}, // Z
  {0x00,0x7F,0x41,0x41,0x00}, // [
  {0x02,0x04,0x08,0x10,0x20}, // backslash
  {0x00,0x41,0x41,0x7F,0x00}, // ]
  {0x04,0x02,0x01,0x02,0x04}, // ^
  {0x40,0x40,0x40,0x40,0x40}, // _
  {0x00,0x01,0x02,0x04,0x00}, // `
  {0x20,0x54,0x54,0x54,0x78}, // a
  {0x7F,0x48,0x44,0x44,0x38}, // b
  {0x38,0x44,0x44,0x44,0x20}, // c
  {0x38,0x44,0x44,0x48,0x7F}, // d
  {0x38,0x54,0x54,0x54,0x18}, // e
  {0x08,0x7E,0x09,0x01,0x02}, // f
  {0x0C,0x52,0x52,0x52,0x3E}, // g
  {0x7F,0x08,0x04,0x04,0x78}, // h
  {0x00,0x44,0x7D,0x40,0x00}, // i
  {0x20,0x40,0x44,0x3D,0x00}, // j
  {0x7F,0x10,0x28,0x44,0x00}, // k
  {0x00,0x41,0x7F,0x40,0x00}, // l
  {0x7C,0x04,0x18,0x04,0x78}, // m
  {0x7C,0x08,0x04,0x04,0x78}, // n
  {0x38,0x44,0x44,0x44,0x38}, // o
  {0x7C,0x14,0x14,0x14,0x08}, // p
  {0x08,0x14,0x14,0x18,0x7C}, // q
  {0x7C,0x08,0x04,0x04,0x08}, // r
  {0x48,0x54,0x54,0x54,0x20}, // s
  {0x04,0x3F,0x44,0x40,0x20}, // t
  {0x3C,0x40,0x40,0x20,0x7C}, // u
  {0x1C,0x20,0x40,0x20,0x1C}, // v
  {0x3C,0x40,0x30,0x40,0x3C}, // w
  {0x44,0x28,0x10,0x28,0x44}, // x
  {0x0C,0x50,0x50,0x50,0x3C}, // y
  {0x44,0x64,0x54,0x4C,0x44}, // z
  {0x00,0x08,0x36,0x41,0x00}, // {
  {0x00,0x00,0x7F,0x00,0x00}, // |
  {0x00,0x41,0x36,0x08,0x00}, // }
  {0x10,0x08,0x08,0x10,0x08}, // ~
};

static int utf8_next(const char** s, uint32_t* out) {
  const unsigned char* p = (const unsigned char*)*s;
  if (!*p) return 0;
  if (*p < 0x80) { *out = *p; *s += 1; return 1; }
  if ((*p & 0xE0) == 0xC0 && p[1]) {
    *out = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    *s += 2; return 1;
  }
  if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
    *out = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    *s += 3; return 1;
  }
  if ((*p & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
    *out = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
           ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    *s += 4; return 1;
  }
  *out = '?'; *s += 1; return 1;
}


#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

typedef struct {
  unsigned char* data;
  stbtt_fontinfo info;
  int ready;
} HostFont;

static HostFont g_hfonts[GFX_FONT_FACES];
static int g_hcur_face = 0;

void gfx_font_load(int face, const char* path) {
  if (face < 0 || face >= GFX_FONT_FACES || !path) return;
  FILE* f = fopen(path, "rb");
  if (!f) { fprintf(stderr, "font: cannot open %s\\n", path); return; }
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0) { fclose(f); return; }
  unsigned char* data = (unsigned char*)malloc((size_t)n);
  if (!data) { fclose(f); return; }
  if (fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return; }
  fclose(f);
  if (g_hfonts[face].data) free(g_hfonts[face].data);
  memset(&g_hfonts[face], 0, sizeof g_hfonts[face]);
  if (!stbtt_InitFont(&g_hfonts[face].info, data, stbtt_GetFontOffsetForIndex(data, 0))) {
    free(data);
    fprintf(stderr, "font: not a usable TrueType %s\\n", path);
    return;
  }
  g_hfonts[face].data = data;
  g_hfonts[face].ready = 1;
}

void gfx_set_font(int face) { if (face >= 0 && face < GFX_FONT_FACES) g_hcur_face = face; }
int gfx_font_loaded(int face) { return (face >= 0 && face < GFX_FONT_FACES && g_hfonts[face].ready) ? 1 : 0; }

float gfx_text_width(float scale, const char* utf8) {
  if (!utf8 || !*utf8) return 0.0f;
  HostFont* hf = &g_hfonts[g_hcur_face];
  if (hf->ready) {
    const float px = scale * 18.0f;
    const float s = stbtt_ScaleForMappingEmToPixels(&hf->info, px < 4.0f ? 4.0f : px);
    float w = 0.0f;
    int prev = 0;
    const char* p = utf8; uint32_t cp;
    while (utf8_next(&p, &cp)) {
      if (prev) w += stbtt_GetCodepointKernAdvance(&hf->info, prev, (int)cp) * s;
      int adv = 0, lsb = 0;
      stbtt_GetCodepointHMetrics(&hf->info, (int)cp, &adv, &lsb);
      w += (float)adv * s;
      prev = (int)cp;
    }
    return w;
  }
  const float cw = 10.5f * scale;
  float w = 0.0f;
  const char* p = utf8;
  uint32_t cp;
  while (utf8_next(&p, &cp)) w += (cp < 0x80) ? cw : cw * 1.45f;
  return w;
}

void gfx_text(float x, float y, uint32_t color, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  HostFont* hf = &g_hfonts[g_hcur_face];
  if (hf->ready) {
    const float px = scale * 18.0f;
    const float s = stbtt_ScaleForMappingEmToPixels(&hf->info, px < 4.0f ? 4.0f : px);
    const float baseline = y + px * GFX_FONT_BASELINE(g_hcur_face);
    float pen = x;
    int prev = 0;
    const char* p = utf8; uint32_t cp;
    const uint32_t cr = color & 0xFF, cg = (color >> 8) & 0xFF, cb = (color >> 16) & 0xFF, ca = (color >> 24) & 0xFF;
    while (utf8_next(&p, &cp)) {
      if (prev) pen += stbtt_GetCodepointKernAdvance(&hf->info, prev, (int)cp) * s;
      int adv = 0, lsb = 0;
      stbtt_GetCodepointHMetrics(&hf->info, (int)cp, &adv, &lsb);
      int gw = 0, gh = 0, gx = 0, gy = 0;
      unsigned char* bmp = stbtt_GetCodepointBitmap(&hf->info, s, s, (int)cp, &gw, &gh, &gx, &gy);
      if (bmp) {
        for (int j = 0; j < gh; ++j) {
          for (int i = 0; i < gw; ++i) {
            const unsigned char cov = bmp[j * gw + i];
            if (!cov) continue;
            const int pxp = (int)(pen + (float)gx + (float)i + 0.5f);
            const int pyp = (int)(baseline + (float)gy + (float)j + 0.5f);
            blend_px(pxp, pyp, OTPV_RGBA(cr, cg, cb, (uint32_t)cov * ca / 255u));
          }
        }
        stbtt_FreeBitmap(bmp, NULL);
      }
      pen += (float)adv * s;
      prev = (int)cp;
    }
    return;
  }
  const float px_s = 1.75f * scale;
  const float cw = 10.5f * scale;
  float cx = x;
  const char* p = utf8;
  uint32_t cp;
  while (utf8_next(&p, &cp)) {
    if (cp >= 32 && cp <= 126) {
      const uint8_t* col = FONT5X7[cp - 32];
      for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 7; ++j) {
          if (col[i] & (1 << j)) {
            gfx_rect(cx + (float)i * px_s, y + (float)j * px_s + 2.0f * scale, px_s + 0.3f, px_s + 0.3f, color);
          }
        }
      }
      cx += cw;
    } else {
      gfx_rect_outline(cx + 1.0f, y + 2.0f * scale, cw * 1.25f, 7.0f * px_s, 1.0f, color);
      cx += cw * 1.45f;
    }
  }
}

int gfx_glyph(uint32_t c, float px, float fx, float fy, GfxGlyph* out) {
  memset(out, 0, sizeof *out);
  HostFont* f = &g_hfonts[g_hcur_face];
  if (!f->ready) return 0;
  const float s = stbtt_ScaleForMappingEmToPixels(&f->info, px);
  int advance = 0, bearing = 0;
  stbtt_GetCodepointHMetrics(&f->info, (int)c, &advance, &bearing);
  out->advance = (float)advance * s;
  out->cover = stbtt_GetCodepointBitmapSubpixel(&f->info, s, s, fx, fy, (int)c, &out->w, &out->h, &out->left, &out->top);
  return 1;
}

float gfx_glyph_advance(uint32_t c, float px) {
  HostFont* f = &g_hfonts[g_hcur_face];
  int advance = 0, bearing = 0;
  if (f->ready) stbtt_GetCodepointHMetrics(&f->info, (int)c, &advance, &bearing);
  return f->ready ? (float)advance * stbtt_ScaleForMappingEmToPixels(&f->info, px) : 0;
}

void gfx_glyph_done(void) {}

void gfx_text_ring(float x, float y, float r, uint32_t color, float scale, const char* utf8) {
  for (int i = 0; i < 8; ++i) {
    const float a = i * 0.78539816f;
    gfx_text(x + r * cosf(a), y + r * sinf(a), color, scale, utf8);
  }
}

void gfx_text_shadow(float x, float y, uint32_t color, uint32_t shadow, float scale, const char* utf8) {
  const float off = (scale > 1.2f) ? 2.0f : 1.0f;
  gfx_text(x + off, y + off, shadow, scale, utf8);
  gfx_text(x, y, color, scale, utf8);
}

void gfx_text_center(float cx, float y, uint32_t color, float scale, const char* utf8) {
  gfx_text(cx - gfx_text_width(scale, utf8) * 0.5f, y, color, scale, utf8);
}

void gfx_text_center_shadow(float cx, float y, uint32_t color, uint32_t shadow, float scale, const char* utf8) {
  gfx_text_shadow(cx - gfx_text_width(scale, utf8) * 0.5f, y, color, shadow, scale, utf8);
}

// ---------------------------------------------------------------- stored-deflate PNG writer
static uint32_t crc_table[256];
static int crc_ready = 0;

static void crc_init(void) {
  for (uint32_t n = 0; n < 256; ++n) {
    uint32_t c = n;
    for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    crc_table[n] = c;
  }
  crc_ready = 1;
}

static uint32_t crc_of(const unsigned char* p, size_t n) {
  if (!crc_ready) crc_init();
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; ++i) c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

static void put32(unsigned char* p, uint32_t v) {
  p[0] = (unsigned char)(v >> 24);
  p[1] = (unsigned char)(v >> 16);
  p[2] = (unsigned char)(v >> 8);
  p[3] = (unsigned char)v;
}

static int png_chunk(FILE* f, const char* type, const unsigned char* data, size_t len) {
  unsigned char lenbuf[4];
  put32(lenbuf, (uint32_t)len);
  if (fwrite(lenbuf, 1, 4, f) != 4 || fwrite(type, 1, 4, f) != 4) return 0;
  if (len && fwrite(data, 1, len, f) != len) return 0;
  unsigned char* buf = (unsigned char*)malloc(len + 4);
  if (!buf) return 0;
  memcpy(buf, type, 4);
  if (len) memcpy(buf + 4, data, len);
  const uint32_t crc = crc_of(buf, len + 4);
  free(buf);
  unsigned char crcbuf[4];
  put32(crcbuf, crc);
  return fwrite(crcbuf, 1, 4, f) == 4;
}

int gfx_soft_save_png(const char* path) {
  FILE* f = fopen(path, "wb");
  if (!f) return 0;
  static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (fwrite(sig, 1, 8, f) != 8) { fclose(f); return 0; }
  unsigned char ihdr[13];
  put32(ihdr, OTPV_SCREEN_W);
  put32(ihdr + 4, OTPV_SCREEN_H);
  ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
  if (!png_chunk(f, "IHDR", ihdr, sizeof ihdr)) { fclose(f); return 0; }

  const size_t stride = (size_t)OTPV_SCREEN_W * 4 + 1;
  const size_t raw_len = stride * (size_t)OTPV_SCREEN_H;
  unsigned char* raw = (unsigned char*)malloc(raw_len);
  if (!raw) { fclose(f); return 0; }
  for (int y = 0; y < OTPV_SCREEN_H; ++y) {
    unsigned char* row = raw + (size_t)y * stride;
    row[0] = 0;
    for (int x = 0; x < OTPV_SCREEN_W; ++x) {
      const uint32_t p = g_fb[y * OTPV_SCREEN_W + x];
      row[1 + x * 4 + 0] = (unsigned char)(p & 0xFF);
      row[1 + x * 4 + 1] = (unsigned char)((p >> 8) & 0xFF);
      row[1 + x * 4 + 2] = (unsigned char)((p >> 16) & 0xFF);
      row[1 + x * 4 + 3] = 255;
    }
  }

  const size_t blocks = (raw_len + 65534) / 65535;
  const size_t z_len = 2 + raw_len + blocks * 5 + 4;
  unsigned char* z = (unsigned char*)malloc(z_len);
  if (!z) { free(raw); fclose(f); return 0; }
  size_t at = 0;
  z[at++] = 0x78; z[at++] = 0x01;
  for (size_t off = 0; off < raw_len; off += 65535) {
    const size_t n = (raw_len - off) < 65535 ? (raw_len - off) : 65535;
    z[at++] = (unsigned char)((off + n >= raw_len) ? 1 : 0);
    z[at++] = (unsigned char)(n & 0xFF);
    z[at++] = (unsigned char)(n >> 8);
    z[at++] = (unsigned char)(~n & 0xFF);
    z[at++] = (unsigned char)((~n >> 8) & 0xFF);
    memcpy(z + at, raw + off, n);
    at += n;
  }
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < raw_len; ++i) { a = (a + raw[i]) % 65521u; b = (b + a) % 65521u; }
  put32(z + at, (b << 16) | a);
  at += 4;
  const int ok = png_chunk(f, "IDAT", z, at) && png_chunk(f, "IEND", NULL, 0);
  free(z); free(raw); fclose(f);
  return ok;
}

// ---------------------------------------------------------------- textures (PNG via stb_image)
#define STB_IMAGE_IMPLEMENTATION
#include "third_party/stb_image.h"
#include "asset_io.h"

struct GfxTexture {
  uint32_t* px;
  int w;
  int h;
  int smooth;
};

void gfx_texture_smooth(GfxTexture* tex) { if (tex) tex->smooth = 1; }

GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h) {
  GfxTexture* t = (GfxTexture*)calloc(1, sizeof *t);
  if (!t) return NULL;
  t->px = (uint32_t*)malloc((size_t)w * (size_t)h * 4);
  if (!t->px) { free(t); return NULL; }
  memcpy(t->px, px, (size_t)w * (size_t)h * 4);
  t->w = w;
  t->h = h;
  return t;
}

// ---- linear light: as the console's GPU does it, 8 bits of light a channel in between ----
static uint8_t g_light[OTPV_SCREEN_W * OTPV_SCREEN_H][3];
static int g_linear, g_linear_kept;

static float light_of(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }
static float value_of(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1.0f / 2.4f) - 0.055f; }

int gfx_linear_ready(void) { return 1; }

void gfx_linear_begin(int keep) {
  g_linear = 1;
  g_linear_kept = keep;
  for (int i = 0; i < OTPV_SCREEN_W * OTPV_SCREEN_H; ++i)
    for (int k = 0; k < 3; ++k)
      g_light[i][k] = keep ? (uint8_t)(light_of((float)(g_fb[i] >> (8 * k) & 0xFF) / 255.0f) * 255.0f + 0.5f) : 0;
}

void gfx_linear_end(void) {
  g_linear = 0;
  for (int y = 0; y < OTPV_SCREEN_H; ++y)
    for (int x = 0; x < OTPV_SCREEN_W; ++x) {
      uint32_t c[3] = {0, 0, 0};
      for (int k = 0; (g_linear_kept || (y >= 2 && y < OTPV_SCREEN_H - 2)) && k < 3; ++k)
        c[k] = (uint32_t)(value_of((float)g_light[y * OTPV_SCREEN_W + x][k] / 255.0f) * 255.0f + 0.5f);
      g_fb[y * OTPV_SCREEN_W + x] = OTPV_RGB(c[0], c[1], c[2]);
    }
}

// Bilinear, clamped: into g_light, or over the values of g_fb.
static void draw_uv_smooth(const GfxTexture* t, float sx, float sy, float sw, float sh, float dx, float dy, float dw,
                           float dh, float alpha) {
  static float light[256];
  if (light[255] == 0) for (int i = 0; i < 256; ++i) light[i] = light_of((float)i / 255.0f);
  for (int y = (int)fmaxf(0, ceilf(dy - 0.5f)); y < OTPV_SCREEN_H && (float)y + 0.5f < dy + dh; ++y)
    for (int x = (int)fmaxf(0, ceilf(dx - 0.5f)); x < OTPV_SCREEN_W && (float)x + 0.5f < dx + dw; ++x) {
      const float u = sx + ((float)x + 0.5f - dx) / dw * sw - 0.5f, v = sy + ((float)y + 0.5f - dy) / dh * sh - 0.5f;
      const int iu = (int)floorf(u), iv = (int)floorf(v);
      const float fu = u - (float)iu, fv = v - (float)iv;
      float c[4] = {0, 0, 0, 0};
      for (int k = 0; k < 4; ++k) {
        int tx = iu + (k & 1), ty = iv + (k >> 1);
        tx = tx < 0 ? 0 : tx >= t->w ? t->w - 1 : tx;
        ty = ty < 0 ? 0 : ty >= t->h ? t->h - 1 : ty;
        const uint32_t p = t->px[ty * t->w + tx];
        const float share = (k & 1 ? fu : 1 - fu) * (k >> 1 ? fv : 1 - fv);
        for (int i = 0; i < 3; ++i) c[i] += share * (g_linear ? light[p >> (8 * i) & 0xFF] : (float)(p >> (8 * i) & 0xFF) / 255.0f);
        c[3] += share * (float)(p >> 24) / 255.0f;
      }
      const float a = c[3] * alpha, keep = g_blend == GFX_BLEND_ADD ? 1.0f : 1.0f - a;
      uint32_t* fb = &g_fb[y * OTPV_SCREEN_W + x];
      uint32_t o[3];
      for (int i = 0; i < 3; ++i) {
        uint8_t* l = &g_light[y * OTPV_SCREEN_W + x][i];
        const float under = (float)(g_linear ? *l : *fb >> (8 * i) & 0xFF);
        o[i] = (uint32_t)fminf(255.0f, c[i] * a * 255.0f + under * keep + 0.5f);
        if (g_linear) *l = (uint8_t)o[i];
      }
      if (!g_linear) *fb = OTPV_RGB(o[0], o[1], o[2]);
    }
}

GfxTexture* gfx_texture_load(const char* path) {
  if (!path || !*path) return NULL;
  int w = 0, h = 0, ch = 0;
  FILE* file = asset_open(path);
  if (!file) return NULL;
  unsigned char* data = stbi_load_from_file(file, &w, &h, &ch, 4);
  fclose(file);
  if (!data) return NULL;
  GfxTexture* t = (GfxTexture*)calloc(1, sizeof(GfxTexture));
  uint32_t* px = (uint32_t*)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
  if (!t || !px) { free(t); free(px); stbi_image_free(data); return NULL; }
  // stb gives RGBA byte order; our framebuffer stores 0xAABBGGRR.
  for (int i = 0; i < w * h; ++i) {
    px[i] = OTPV_RGBA(data[i * 4 + 0], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]);
  }
  stbi_image_free(data);
  t->px = px; t->w = w; t->h = h;
  return t;
}

GfxTexture* gfx_picture_load(const char* path) {
  GfxTexture* t = gfx_texture_load(path);
  if (!t) return NULL;
  const int kx = t->w / OTPV_SCREEN_W, ky = t->h / 540, k = kx < ky ? kx : ky;
  if (k < 2) return t;
  const int w = t->w / k, h = t->h / k;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      unsigned sum[4] = {0, 0, 0, 0};
      for (int j = 0; j < k; ++j)
        for (int i = 0; i < k; ++i) {
          const uint32_t p = t->px[(y * k + j) * t->w + x * k + i];
          for (int c = 0; c < 4; ++c) sum[c] += (p >> (8 * c)) & 0xFF;
        }
      const unsigned n = (unsigned)(k * k);
      t->px[y * w + x] = OTPV_RGBA(sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n);
    }
  t->w = w;
  t->h = h;
  return t;
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  free(tex->px);
  free(tex);
}

GfxTexture* gfx_texture_load_mem(const void* data, int size) {
  if (!data || size <= 0) return NULL;
  int w = 0, h = 0, ch = 0;
  unsigned char* raw = stbi_load_from_memory((const unsigned char*)data, size, &w, &h, &ch, 4);
  if (!raw) return NULL;
  GfxTexture* t = (GfxTexture*)calloc(1, sizeof(GfxTexture));
  uint32_t* px = (uint32_t*)malloc((size_t)w * (size_t)h * sizeof(uint32_t));
  if (!t || !px) { free(t); free(px); stbi_image_free(raw); return NULL; }
  for (int i = 0; i < w * h; ++i)
    px[i] = OTPV_RGBA(raw[i*4+0], raw[i*4+1], raw[i*4+2], raw[i*4+3]);
  stbi_image_free(raw);
  t->px = px; t->w = w; t->h = h;
  return t;
}

int gfx_texture_width(const GfxTexture* tex) { return tex ? tex->w : 0; }
int gfx_texture_height(const GfxTexture* tex) { return tex ? tex->h : 0; }

void gfx_texture_draw_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex || sw == 0.0f || sh <= 0.0f || dw <= 0.0f || dh <= 0.0f) return;
  if (g_linear || tex->smooth) {
    draw_uv_smooth(tex, sx, sy, sw, sh, dx, dy, dw, dh, (float)(tint >> 24) / 255.0f);
    return;
  }
  const int x0 = (int)floorf(dx + 0.5f), y0 = (int)floorf(dy + 0.5f);
  const int x1 = (int)floorf(dx + dw + 0.5f), y1 = (int)floorf(dy + dh + 0.5f);
  const float tr = (float)(tint & 0xFF) / 255.0f;
  const float tg = (float)((tint >> 8) & 0xFF) / 255.0f;
  const float tb = (float)((tint >> 16) & 0xFF) / 255.0f;
  const float ta = (float)((tint >> 24) & 0xFF) / 255.0f;
  for (int py = y0; py < y1; ++py) {
    if (py < 0 || py >= OTPV_SCREEN_H) continue;
    if (g_clip_on && (py < g_cy0 || py >= g_cy1)) continue;
    const float v = sy + ((float)py + 0.5f - dy) / dh * sh;
    int ty = (int)v;
    if (ty < 0) ty = 0;
    if (ty >= tex->h) ty = tex->h - 1;
    for (int px = x0; px < x1; ++px) {
      if (px < 0 || px >= OTPV_SCREEN_W) continue;
      if (g_clip_on && (px < g_cx0 || px >= g_cx1)) continue;
      const float u = sx + ((float)px + 0.5f - dx) / dw * sw;
      int tx = (int)u;
      if (tx < 0) tx = 0;
      if (tx >= tex->w) tx = tex->w - 1;
      const uint32_t s = tex->px[ty * tex->w + tx];
      const float sa = (float)((s >> 24) & 0xFF) / 255.0f * ta;
      if (sa <= 0.0f) continue;
      uint32_t* d = &g_fb[py * OTPV_SCREEN_W + px];
      const uint32_t sr = (uint32_t)((s & 0xFF) * tr);
      const uint32_t sg = (uint32_t)(((s >> 8) & 0xFF) * tg);
      const uint32_t sb = (uint32_t)(((s >> 16) & 0xFF) * tb);
      if (g_blend == GFX_BLEND_ADD) {
        uint32_t r = (*d & 0xFF) + (uint32_t)(sr * sa);
        uint32_t g = ((*d >> 8) & 0xFF) + (uint32_t)(sg * sa);
        uint32_t b = ((*d >> 16) & 0xFF) + (uint32_t)(sb * sa);
        if (r > 255u) r = 255u;
        if (g > 255u) g = 255u;
        if (b > 255u) b = 255u;
        *d = OTPV_RGB(r, g, b);
      } else if (g_blend == GFX_BLEND_MULTIPLY) {
        const uint32_t dr = *d & 0xFF, dg = (*d >> 8) & 0xFF, db = (*d >> 16) & 0xFF;
        const float inv = 1.0f - sa;
        *d = OTPV_RGB((uint32_t)((sr * dr / 255.0f) * sa + dr * inv),
                      (uint32_t)((sg * dg / 255.0f) * sa + dg * inv),
                      (uint32_t)((sb * db / 255.0f) * sa + db * inv));
      } else if (g_blend == GFX_BLEND_SCREEN) {
        const uint32_t dr = *d & 0xFF, dg = (*d >> 8) & 0xFF, db = (*d >> 16) & 0xFF;
        const float inv = 1.0f - sa;
        const float mr = 255.0f - (255.0f - sr) * (255.0f - dr) / 255.0f;
        const float mg = 255.0f - (255.0f - sg) * (255.0f - dg) / 255.0f;
        const float mb = 255.0f - (255.0f - sb) * (255.0f - db) / 255.0f;
        *d = OTPV_RGB((uint32_t)(mr * sa + dr * inv),
                      (uint32_t)(mg * sa + dg * inv),
                      (uint32_t)(mb * sa + db * inv));
      } else if (sa >= 0.999f) {
        *d = OTPV_RGBA(sr, sg, sb, 255);
      } else {
        const uint32_t dr = *d & 0xFF, dg = (*d >> 8) & 0xFF, db = (*d >> 16) & 0xFF;
        const uint32_t r = (uint32_t)(sr * sa + dr * (1.0f - sa));
        const uint32_t g = (uint32_t)(sg * sa + dg * (1.0f - sa));
        const uint32_t b = (uint32_t)(sb * sa + db * (1.0f - sa));
        *d = OTPV_RGB(r, g, b);
      }
    }
  }
}

void gfx_texture_draw(const GfxTexture* tex, float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex) return;
  gfx_texture_draw_uv(tex, 0.0f, 0.0f, (float)tex->w, (float)tex->h, dx, dy, dw, dh, tint);
}

static void draw_tri_tex(const GfxTexture* tex, float x0, float y0, float u0, float v0,
                         float x1, float y1, float u1, float v1,
                         float x2, float y2, float u2, float v2, uint32_t tint) {
  const float den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
  if (fabsf(den) < 1e-4f) return;
  int minx = (int)floorf(fminf(x0, fminf(x1, x2)));
  int maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
  int miny = (int)floorf(fminf(y0, fminf(y1, y2)));
  int maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
  if (minx < 0) minx = 0;
  if (miny < 0) miny = 0;
  if (maxx > OTPV_SCREEN_W) maxx = OTPV_SCREEN_W;
  if (maxy > OTPV_SCREEN_H) maxy = OTPV_SCREEN_H;
  if (g_clip_on) {
    if (minx < g_cx0) minx = g_cx0;
    if (miny < g_cy0) miny = g_cy0;
    if (maxx > g_cx1) maxx = g_cx1;
    if (maxy > g_cy1) maxy = g_cy1;
  }
  const float tr = (float)(tint & 0xFF) / 255.0f;
  const float tg = (float)((tint >> 8) & 0xFF) / 255.0f;
  const float tb = (float)((tint >> 16) & 0xFF) / 255.0f;
  const float ta = (float)((tint >> 24) & 0xFF) / 255.0f;
  const float inv = 1.0f / den;
  for (int py = miny; py < maxy; ++py) {
    const float fy = (float)py + 0.5f;
    for (int px = minx; px < maxx; ++px) {
      const float fx = (float)px + 0.5f;
      const float w0 = ((y1 - y2) * (fx - x2) + (x2 - x1) * (fy - y2)) * inv;
      const float w1 = ((y2 - y0) * (fx - x2) + (x0 - x2) * (fy - y2)) * inv;
      const float w2 = 1.0f - w0 - w1;
      if (w0 < -0.001f || w1 < -0.001f || w2 < -0.001f) continue;
      int tx = (int)(w0 * u0 + w1 * u1 + w2 * u2);
      int ty = (int)(w0 * v0 + w1 * v1 + w2 * v2);
      if (tx < 0) tx = 0; else if (tx >= tex->w) tx = tex->w - 1;
      if (ty < 0) ty = 0; else if (ty >= tex->h) ty = tex->h - 1;
      const uint32_t s = tex->px[ty * tex->w + tx];
      const uint32_t sa_i = (uint32_t)(((s >> 24) & 0xFF) * ta);
      if (sa_i == 0) continue;
      const uint32_t sr = (uint32_t)((s & 0xFF) * tr);
      const uint32_t sg = (uint32_t)(((s >> 8) & 0xFF) * tg);
      const uint32_t sb = (uint32_t)(((s >> 16) & 0xFF) * tb);
      blend_px(px, py, OTPV_RGBA(sr, sg, sb, sa_i));
    }
  }
}

void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8],
                           uint32_t tint) {
  if (!tex || !xy || !uv) return;
  draw_tri_tex(tex, xy[0], xy[1], uv[0], uv[1], xy[2], xy[3], uv[2], uv[3],
               xy[4], xy[5], uv[4], uv[5], tint);
  draw_tri_tex(tex, xy[0], xy[1], uv[0], uv[1], xy[4], xy[5], uv[4], uv[5],
               xy[6], xy[7], uv[6], uv[7], tint);
}

void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts,
                           uint32_t tint) {
  if (!tex || !xy || !uv) return;
  for (int i = 0; i + 2 < nverts; i += 3)
    draw_tri_tex(tex, xy[2 * i], xy[2 * i + 1], uv[2 * i], uv[2 * i + 1],
                 xy[2 * i + 2], xy[2 * i + 3], uv[2 * i + 2], uv[2 * i + 3],
                 xy[2 * i + 4], xy[2 * i + 5], uv[2 * i + 4], uv[2 * i + 5], tint);
}

static void draw_tri_col(float x0, float y0, float x1, float y1, float x2, float y2,
                         uint32_t color) {
  const float den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
  if (fabsf(den) < 1e-4f) return;
  int minx = (int)floorf(fminf(x0, fminf(x1, x2)));
  int maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
  int miny = (int)floorf(fminf(y0, fminf(y1, y2)));
  int maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
  if (minx < 0) minx = 0;
  if (miny < 0) miny = 0;
  if (maxx > OTPV_SCREEN_W) maxx = OTPV_SCREEN_W;
  if (maxy > OTPV_SCREEN_H) maxy = OTPV_SCREEN_H;
  const float inv = 1.0f / den;
  for (int py = miny; py < maxy; ++py) {
    const float fy = (float)py + 0.5f;
    for (int px = minx; px < maxx; ++px) {
      const float fx = (float)px + 0.5f;
      const float w0 = ((y1 - y2) * (fx - x2) + (x2 - x1) * (fy - y2)) * inv;
      const float w1 = ((y2 - y0) * (fx - x2) + (x0 - x2) * (fy - y2)) * inv;
      const float w2 = 1.0f - w0 - w1;
      if (w0 < -0.001f || w1 < -0.001f || w2 < -0.001f) continue;
      blend_px(px, py, color);
    }
  }
}

void gfx_solid_tris(const float* xy, int nverts, uint32_t color) {
  if (!xy) return;
  for (int i = 0; i + 2 < nverts; i += 3)
    draw_tri_col(xy[2 * i], xy[2 * i + 1], xy[2 * i + 2], xy[2 * i + 3], xy[2 * i + 4],
                 xy[2 * i + 5], color);
}

// ---------------------------------------------------------------- model target (3D Don)
// The same passes as gfx_vita2d.c: depth-tested triangles with 4 samples a pixel, resolved, then
// DonComposite.shader at one texel a screen pixel.
#define MODEL_COMP (GFX_MODEL_SIZE / 2 + 8)
static uint32_t g_mcol[GFX_MODEL_SIZE * GFX_MODEL_SIZE][4];
static float g_mz[GFX_MODEL_SIZE * GFX_MODEL_SIZE][4];
static uint32_t g_mres[GFX_MODEL_SIZE * GFX_MODEL_SIZE];
static uint32_t g_mcomp[MODEL_COMP * MODEL_COMP];

int gfx_model_ready(void) { return 1; }

void gfx_model_begin(void) {
  memset(g_mcol, 0, sizeof g_mcol);
  for (int i = 0; i < GFX_MODEL_SIZE * GFX_MODEL_SIZE; ++i)
    for (int k = 0; k < 4; ++k) g_mz[i][k] = 1.0f;
}

// Bilinear; (x, y) in texels. Outside the sheet it repeats or clamps.
static void sample_linear(const uint32_t* px, int w, int h, int repeat, float x, float y, float out[4]) {
  x -= 0.5f; y -= 0.5f;
  const int ix = (int)floorf(x), iy = (int)floorf(y);
  const float fx = x - (float)ix, fy = y - (float)iy;
  for (int c = 0; c < 4; ++c) out[c] = 0.0f;
  for (int j = 0; j < 2; ++j) {
    for (int i = 0; i < 2; ++i) {
      int tx = ix + i, ty = iy + j;
      if (repeat) {
        tx &= w - 1;
        ty &= h - 1;
      }
      tx = tx < 0 ? 0 : tx >= w ? w - 1 : tx;
      ty = ty < 0 ? 0 : ty >= h ? h - 1 : ty;
      const float k = (i ? fx : 1.0f - fx) * (j ? fy : 1.0f - fy);
      const uint32_t p = px[ty * w + tx];
      for (int c = 0; c < 4; ++c) out[c] += k * (float)((p >> (8 * c)) & 0xFF);
    }
  }
}

static uint32_t pack4(const float c[4]) {
  uint32_t o = 0;
  for (int i = 0; i < 4; ++i) {
    int v = (int)(c[i] + 0.5f);
    v = v < 0 ? 0 : v > 255 ? 255 : v;
    o |= (uint32_t)v << (8 * i);
  }
  return o;
}

static void model_tri(const GfxTexture* tex, const GfxModelVertex* a, const GfxModelVertex* b,
                      const GfxModelVertex* c, uint32_t color) {
  static const float k_sx[4] = {0.375f, 0.875f, 0.125f, 0.625f};
  static const float k_sy[4] = {0.125f, 0.375f, 0.625f, 0.875f};
  const double den = (double)(b->x - a->x) * (c->y - a->y) - (double)(c->x - a->x) * (b->y - a->y);
  if (den == 0.0) return;
  int x0 = (int)floorf(fminf(a->x, fminf(b->x, c->x)));
  int x1 = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x)));
  int y0 = (int)floorf(fminf(a->y, fminf(b->y, c->y)));
  int y1 = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y)));
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > GFX_MODEL_SIZE) x1 = GFX_MODEL_SIZE;
  if (y1 > GFX_MODEL_SIZE) y1 = GFX_MODEL_SIZE;
  for (int y = y0; y < y1; ++y) {
    for (int x = x0; x < x1; ++x) {
      const int at = y * GFX_MODEL_SIZE + x;
      float src[4];
      int shaded = 0;
      for (int k = 0; k < 4; ++k) {
        const double px = x + k_sx[k], py = y + k_sy[k];
        const double wb = ((px - a->x) * (c->y - a->y) - (c->x - a->x) * (py - a->y)) / den;
        const double wc = ((b->x - a->x) * (py - a->y) - (px - a->x) * (b->y - a->y)) / den;
        if (wb < 0.0 || wc < 0.0 || wb + wc > 1.0) continue;
        const float z = (float)(a->z + wb * (b->z - a->z) + wc * (c->z - a->z));
        if (z > g_mz[at][k]) continue;
        if (!shaded) {
          shaded = 1;
          if (tex) {
            const double cx = x + 0.5, cy = y + 0.5;
            const double tb = ((cx - a->x) * (c->y - a->y) - (c->x - a->x) * (cy - a->y)) / den;
            const double tc = ((b->x - a->x) * (cy - a->y) - (cx - a->x) * (b->y - a->y)) / den;
            sample_linear(tex->px, tex->w, tex->h, !(tex->w & (tex->w - 1)) && !(tex->h & (tex->h - 1)),
                          (float)(a->u + tb * (b->u - a->u) + tc * (c->u - a->u)) * (float)tex->w,
                          (float)(a->v + tb * (b->v - a->v) + tc * (c->v - a->v)) * (float)tex->h, src);
          } else {
            for (int i = 0; i < 4; ++i) src[i] = (float)((color >> (8 * i)) & 0xFF);
          }
        }
        g_mz[at][k] = z;
        // DonModel.shader: SrcAlpha OneMinusSrcAlpha, One OneMinusSrcAlpha
        const float sa = src[3] / 255.0f;
        const uint32_t d = g_mcol[at][k];
        float o[4];
        for (int i = 0; i < 3; ++i)
          o[i] = src[i] * sa + (float)((d >> (8 * i)) & 0xFF) * (1.0f - sa);
        o[3] = src[3] + (float)(d >> 24) * (1.0f - sa);
        g_mcol[at][k] = pack4(o);
      }
    }
  }
}

void gfx_model_textured(const GfxTexture* tex, const GfxModelVertex* v, int nverts,
                        const uint16_t* idx, int nidx) {
  (void)nverts;
  if (!tex) return;
  for (int i = 0; i + 2 < nidx; i += 3) model_tri(tex, &v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]], 0);
}

void gfx_model_solid(const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx,
                     uint32_t color) {
  (void)nverts;
  for (int i = 0; i + 2 < nidx; i += 3)
    model_tri(NULL, &v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]], color);
}

void gfx_model_end(float thickness, float fx, float fy) {
  for (int i = 0; i < GFX_MODEL_SIZE * GFX_MODEL_SIZE; ++i) {
    float sum[4] = {0, 0, 0, 0};
    for (int k = 0; k < 4; ++k)
      for (int c = 0; c < 4; ++c) sum[c] += 0.25f * (float)((g_mcol[i][k] >> (8 * c)) & 0xFF);
    g_mres[i] = pack4(sum);
  }
  for (int y = 0; y < MODEL_COMP; ++y) {
    for (int x = 0; x < MODEL_COMP; ++x) {
      const float tx = ((float)x + 0.5f - fx) * 2.0f, ty = ((float)y + 0.5f - fy) * 2.0f;
      float out[4] = {0, 0, 0, 0}, s[4];
      for (int k = 0; k < 4; ++k) {
        sample_linear(g_mres, GFX_MODEL_SIZE, GFX_MODEL_SIZE, 0, tx + ((k & 1) ? 0.5f : -0.5f),
                      ty + ((k & 2) ? 0.5f : -0.5f), s);
        for (int c = 0; c < 4; ++c) out[c] += 0.25f * s[c];
      }
      for (int k = 0; k < 16; ++k) {
        const float ang = 6.28318530718f * ((float)k + 0.5f) / 16.0f;
        sample_linear(g_mres, GFX_MODEL_SIZE, GFX_MODEL_SIZE, 0, tx + cosf(ang) * thickness,
                      ty + sinf(ang) * thickness, s);
        if (s[3] > out[3]) out[3] = s[3];
      }
      g_mcomp[y * MODEL_COMP + x] = pack4(out);
    }
  }
}

void gfx_model_show(int x, int y, float alpha) {
  for (int j = 0; j < MODEL_COMP; ++j) {
    for (int i = 0; i < MODEL_COMP; ++i) {
      const int px = x + i, py = y + j;
      const uint32_t s = g_mcomp[j * MODEL_COMP + i];
      if (px < 0 || py < 0 || px >= OTPV_SCREEN_W || py >= OTPV_SCREEN_H || !(s >> 24)) continue;
      if (g_clip_on && (px < g_cx0 || py < g_cy0 || px >= g_cx1 || py >= g_cy1)) continue;
      uint32_t* d = &g_fb[py * OTPV_SCREEN_W + px];
      const float inv = 1.0f - (float)(s >> 24) / 255.0f * alpha;
      float o[4];
      for (int c = 0; c < 4; ++c)
        o[c] = (float)((s >> (8 * c)) & 0xFF) * alpha + (float)((*d >> (8 * c)) & 0xFF) * inv;
      o[3] = 255.0f;
      *d = pack4(o);
    }
  }
}
