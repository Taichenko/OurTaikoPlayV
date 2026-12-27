#include "gfx.h"
#include "gfx_cover.h"
#include "gfx_blur.h"
#include "gfx_settle.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The screen, as light (gfx.h).
static float g_fb[OTPV_SCREEN_W * OTPV_SCREEN_H][3];
static int g_blend = GFX_BLEND_ALPHA;

// What a frame asks of the Vita's GPU, for gfx_soft_stats: draw calls, corners, pixels, and how many of them the GPU
// has to shade, as it leaves out what an opaque shape hides (gfx_vita2d.c).
static struct { int draws, corners; long pixels; int textures; long bytes, blocks, unlike; } g_stats;
static uint16_t g_layers[OTPV_SCREEN_W * OTPV_SCREEN_H];
static int g_solid;  // what is being drawn is opaque

static void count_draw(int corners) {
  ++g_stats.draws;
  g_stats.corners += corners;
}
static void count_texture(int w, int h, int sign) {
  const long bytes = (long)((w + 7) & ~7) * h * 4;
  __atomic_fetch_add(&g_stats.textures, sign, __ATOMIC_RELAXED);  // gfx_texture_ahead is any thread's
  __atomic_fetch_add(&g_stats.bytes, sign * bytes, __ATOMIC_RELAXED);
  __atomic_fetch_add(&g_stats.blocks, sign * ((bytes + 0x3FFFF) & ~0x3FFFFL), __ATOMIC_RELAXED);  // a memory block each, as vita2d has them
}
long gfx_soft_bytes(void) { return __atomic_load_n(&g_stats.bytes, __ATOMIC_RELAXED); }  // of all textures
void gfx_soft_stats(const char* name) {
  long shaded = 0;
  for (int i = 0; i < OTPV_SCREEN_W * OTPV_SCREEN_H; ++i) shaded += g_layers[i];
  printf("GFX %-28s draws %4d corners %6d screens drawn %5.2f shaded %5.2f textures %3d, %6.1f MB, in blocks %6.1f MB, plans %d%s\n", name, g_stats.draws,
         g_stats.corners, (double)g_stats.pixels / (OTPV_SCREEN_W * OTPV_SCREEN_H), (double)shaded / (OTPV_SCREEN_W * OTPV_SCREEN_H),
         g_stats.textures, (double)g_stats.bytes / 1048576, (double)g_stats.blocks / 1048576, gfx_cover_made, g_stats.unlike ? ", NOT OPAQUE" : "");
}

void gfx_set_blend(int mode) { g_blend = mode; }

static float light_of(uint32_t value) {
  static float table[256];
  if (table[255] == 0)
    for (int i = 0; i < 256; ++i) {
      const float v = (float)i / 255.0f;
      table[i] = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    }
  return table[value & 0xFF];
}
static unsigned char value_of(float light) {
  const float v = light <= 0.0031308f ? light * 12.92f : 1.055f * powf(light, 1.0f / 2.4f) - 0.055f;
  return (unsigned char)(fminf(1.0f, fmaxf(0.0f, v)) * 255.0f + 0.5f);
}

static int g_whole;  // gfx_whole_screen, for this frame
void gfx_whole_screen(void) { g_whole = 1; }

const uint32_t* gfx_soft_pixels(void) { return (const uint32_t*)g_fb; }

void gfx_soft_clear(uint32_t color) {
  g_stats.draws = g_stats.corners = 0;
  g_stats.pixels = 0;
  __atomic_store_n(&gfx_cover_made, 0, __ATOMIC_RELAXED);
  memset(g_layers, 0, sizeof g_layers);
  g_whole = 0;
  for (int i = 0; i < OTPV_SCREEN_W * OTPV_SCREEN_H; ++i)
    for (int c = 0; c < 3; ++c) g_fb[i][c] = light_of(color >> (8 * c));
}

static float g_clip_top, g_clip_bottom = OTPV_SCREEN_H;
void gfx_clip(float top, float bottom) {
  g_clip_top = top;
  g_clip_bottom = bottom;
}
void gfx_clip_off(void) { gfx_clip(0, OTPV_SCREEN_H); }

static inline void blend(int x, int y, const float rgb[3], float a) {
  if ((float)y + 0.5f < g_clip_top || (float)y + 0.5f >= g_clip_bottom) return;
  g_layers[y * OTPV_SCREEN_W + x] = (uint16_t)(g_solid ? 1 : g_layers[y * OTPV_SCREEN_W + x] + 1);
  if (g_solid) {
    if (a < 0.995f) ++g_stats.unlike;
    a = 1;
  }
  float* d = g_fb[y * OTPV_SCREEN_W + x];
  const float keep = g_blend == GFX_BLEND_ALPHA ? 1.0f - a : 1.0f;
  for (int c = 0; c < 3; ++c) d[c] = fminf(1.0f, rgb[c] * a + d[c] * keep);
}

static int g_idle;
void gfx_soft_idle(int on) { g_idle = on; }  // draws nothing, for a test of what is asked for

static void blend_px(int x, int y, uint32_t src) {
  if (x < 0 || y < 0 || x >= OTPV_SCREEN_W || y >= OTPV_SCREEN_H) return;
  const float rgb[3] = {light_of(src), light_of(src >> 8), light_of(src >> 16)};
  blend(x, y, rgb, (float)(src >> 24) / 255.0f);
}

void gfx_rect(float x, float y, float w, float h, uint32_t color) {
  int x0 = (int)(x + 0.5f), y0 = (int)(y + 0.5f);
  int x1 = (int)(x + w + 0.5f), y1 = (int)(y + h + 0.5f);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > OTPV_SCREEN_W) x1 = OTPV_SCREEN_W;
  if (y1 > OTPV_SCREEN_H) y1 = OTPV_SCREEN_H;
  count_draw(4);
  if (g_idle) return;
  if (x1 > x0 && y1 > y0) g_stats.pixels += (long)(x1 - x0) * (y1 - y0);
  g_solid = g_blend == GFX_BLEND_ALPHA && color >> 24 == 255;
  for (int py = y0; py < y1; ++py)
    for (int px = x0; px < x1; ++px) blend_px(px, py, color);
  g_solid = 0;
}

static int in_round_rect(float fx, float fy, float x, float y, float w, float h, float r) {
  if (fx < x || fx > x + w || fy < y || fy > y + h) return 0;
  float dx = 0.0f, dy = 0.0f;
  if (fx < x + r) dx = (x + r) - fx;
  else if (fx > x + w - r) dx = fx - (x + w - r);
  if (fy < y + r) dy = (y + r) - fy;
  else if (fy > y + h - r) dy = fy - (y + h - r);
  return dx * dx + dy * dy <= r * r;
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
  count_draw(36);
  if (x1 > x0 && y1 > y0) g_stats.pixels += (long)(x1 - x0) * (y1 - y0);
  g_solid = g_blend == GFX_BLEND_ALPHA && color >> 24 == 255;
  for (int py = y0; py < y1; ++py) {
    for (int px = x0; px < x1; ++px) {
      if (in_round_rect((float)px + 0.5f, (float)py + 0.5f, x, y, w, h, r)) blend_px(px, py, color);
    }
  }
  g_solid = 0;
}

void gfx_shaded_box(uint32_t shade, float x, float y, float w, float h, float r, uint32_t color) {
  if (color >> 24 == 255) {
    gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, shade);
    gfx_round_rect(x, y, w, h, r, color);
    return;
  }
  const float under[4] = {light_of(shade), light_of(shade >> 8), light_of(shade >> 16), (float)(shade >> 24) / 255.0f};
  const float over[4] = {light_of(color), light_of(color >> 8), light_of(color >> 16), (float)(color >> 24) / 255.0f};
  float both[4];
  gfx_cover_fold(under, over, both);
  count_draw(16 + 4 * 10);
  count_draw(36);
  g_stats.pixels += (long)OTPV_SCREEN_W * OTPV_SCREEN_H;
  for (int py = 0; py < OTPV_SCREEN_H; ++py)
    for (int px = 0; px < OTPV_SCREEN_W; ++px) {
      const float* c = in_round_rect((float)px + 0.5f, (float)py + 0.5f, x, y, w, h, r) ? both : under;
      blend(px, py, c, c[3]);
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

#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

static struct {
  unsigned char* data;
  stbtt_fontinfo info;
  int ready;
} g_fonts[GFX_FONT_FACES];

void gfx_font_load(int face, const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) { fprintf(stderr, "font: cannot open %s\n", path); return; }
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  unsigned char* data = n > 0 ? (unsigned char*)malloc((size_t)n) : NULL;
  const int whole = data && fread(data, 1, (size_t)n, f) == (size_t)n;
  fclose(f);
  free(g_fonts[face].data);
  memset(&g_fonts[face], 0, sizeof g_fonts[face]);
  if (!whole || !stbtt_InitFont(&g_fonts[face].info, data, stbtt_GetFontOffsetForIndex(data, 0))) {
    free(data);
    fprintf(stderr, "font: not a usable TrueType %s\n", path);
    return;
  }
  g_fonts[face].data = data;
  g_fonts[face].ready = 1;
}

int gfx_glyph(int reader, int face, uint32_t c, float px, float fx, float fy, GfxGlyph* out) {
  (void)reader;
  memset(out, 0, sizeof *out);
  if (!g_fonts[face].ready) return 0;
  const float s = stbtt_ScaleForMappingEmToPixels(&g_fonts[face].info, px);
  out->cover = stbtt_GetCodepointBitmapSubpixel(&g_fonts[face].info, s, s, fx, fy, (int)c, &out->w, &out->h, &out->left, &out->top);
  return 1;
}

void gfx_font_open(int face) { (void)face; }
int gfx_font_ready(int face) { (void)face; return 1; }
void gfx_font_no_card(void) {}

float gfx_glyph_advance(int face, uint32_t c) {
  int advance = 0, bearing = 0;
  if (!g_fonts[face].ready) return 0;
  stbtt_GetCodepointHMetrics(&g_fonts[face].info, (int)c, &advance, &bearing);
  return (float)advance * stbtt_ScaleForMappingEmToPixels(&g_fonts[face].info, 1);
}

void gfx_glyph_done(int reader) { (void)reader; }

int gfx_glyph_ink(int reader, int face, uint32_t c, float x[2]) {
  (void)reader;
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  if (!g_fonts[face].ready || !stbtt_GetCodepointBox(&g_fonts[face].info, (int)c, &x0, &y0, &x1, &y1) || x1 <= x0) return 0;
  const float s = stbtt_ScaleForMappingEmToPixels(&g_fonts[face].info, 1);
  x[0] = (float)x0 * s;
  x[1] = (float)x1 * s;
  return 1;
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
    // As gfx_vita_end: the layout's edges fill the two rows above and below it.
    const int from = g_whole ? y : y < 2 ? 2 : y > OTPV_SCREEN_H - 3 ? OTPV_SCREEN_H - 3 : y;
    for (int x = 0; x < OTPV_SCREEN_W; ++x) {
      for (int c = 0; c < 3; ++c) row[1 + x * 4 + c] = value_of(g_fb[from * OTPV_SCREEN_W + x][c]);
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
  GfxCover* cover;
  int w;
  int h;
  int opaque;
};

GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h) {
  GfxTexture* t = (GfxTexture*)calloc(1, sizeof *t);
  if (!t) return NULL;
  t->px = (uint32_t*)calloc((size_t)w * (size_t)h, 4);
  if (!t->px) { free(t); return NULL; }
  if (px) memcpy(t->px, px, (size_t)w * (size_t)h * 4);
  t->w = w;
  t->h = h;
  count_texture(w, h, 1);
  return t;
}

void gfx_texture_opaque(GfxTexture* t) { t->opaque = 1; }
GfxTexture* gfx_texture_ahead(const uint32_t* px, int w, int h) { return gfx_texture_create(px, w, h); }

void gfx_texture_cover(GfxTexture* t, GfxCover* cover) {
  gfx_cover_free(t->cover);
  t->cover = cover;
}

void gfx_texture_write(GfxTexture* t, int x, int y, int w, int h, const uint32_t* px) {
  for (int j = 0; j < h; ++j) memcpy(t->px + (y + j) * t->w + x, px + j * w, (size_t)w * 4);
}

// One pixel out of the texture at texel (u, v): bilinear, clamped.
static void draw_texel(const GfxTexture* t, int x, int y, float u, float v, const float tint[4]) {
  ++g_stats.pixels;
  u -= 0.5f;
  v -= 0.5f;
  const int iu = (int)floorf(u), iv = (int)floorf(v);
  const float fu = u - (float)iu, fv = v - (float)iv;
  float c[3] = {0, 0, 0}, a = 0;
  for (int k = 0; k < 4; ++k) {
    const float share = (k & 1 ? fu : 1 - fu) * (k >> 1 ? fv : 1 - fv);
    if (share <= 0) continue;
    int tx = iu + (k & 1), ty = iv + (k >> 1);
    tx = tx < 0 ? 0 : tx >= t->w ? t->w - 1 : tx;
    ty = ty < 0 ? 0 : ty >= t->h ? t->h - 1 : ty;
    const uint32_t p = t->px[ty * t->w + tx];
    for (int i = 0; i < 3; ++i) c[i] += share * light_of(p >> (8 * i));
    a += share * (float)(p >> 24) / 255.0f;
  }
  if (a <= 0 && !g_solid) {
    if ((float)y + 0.5f >= g_clip_top && (float)y + 0.5f < g_clip_bottom) ++g_layers[y * OTPV_SCREEN_W + x];
    return;
  }
  for (int i = 0; i < 3; ++i) c[i] *= tint[i];
  blend(x, y, c, a * tint[3]);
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
  t->cover = gfx_cover_of(px, w, h, 0);
  count_texture(w, h, 1);
  return t;
}

uint32_t* gfx_picture_read(const char* path, int* out_w, int* out_h) {
  FILE* file = path && *path ? asset_open(path) : NULL;
  if (!file) return NULL;
  int w = 0, h = 0, ch = 0;
  uint32_t* px = (uint32_t*)stbi_load_from_file(file, &w, &h, &ch, 4);  // red first, as OTPV_RGBA has it
  fclose(file);
  if (!px) return NULL;
  const int kx = w / OTPV_SCREEN_W, ky = h / 540, k = kx < ky ? kx : ky;
  *out_w = k < 2 ? w : w / k;
  *out_h = k < 2 ? h : h / k;
  for (int y = 0; k >= 2 && y < *out_h; ++y)
    for (int x = 0; x < *out_w; ++x) {
      unsigned sum[4] = {0, 0, 0, 0};
      for (int j = 0; j < k; ++j)
        for (int i = 0; i < k; ++i) {
          const uint32_t p = px[(y * k + j) * w + x * k + i];
          for (int c = 0; c < 4; ++c) sum[c] += (p >> (8 * c)) & 0xFF;
        }
      const unsigned n = (unsigned)(k * k);
      px[y * *out_w + x] = OTPV_RGBA(sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n);
    }
  return px;
}

GfxTexture* gfx_picture_load(const char* path) {
  int w = 0, h = 0;
  uint32_t* px = gfx_picture_read(path, &w, &h);
  GfxTexture* t = px ? gfx_texture_create(px, w, h) : NULL;
  if (t) gfx_texture_cover(t, gfx_cover_of(px, w, h, 0));
  free(px);
  return t;
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  count_texture(tex->w, tex->h, -1);
  free(tex->px);
  gfx_cover_free(tex->cover);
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
  count_texture(w, h, 1);
  return t;
}

int gfx_texture_width(const GfxTexture* tex) { return tex ? tex->w : 0; }
int gfx_texture_height(const GfxTexture* tex) { return tex ? tex->h : 0; }

static void draw_piece(const GfxTexture* tex, const GfxPiece* p, const float k[4]) {
  for (int y = (int)fmaxf(0, ceilf(p->dy - 0.5f)); y < OTPV_SCREEN_H && (float)y + 0.5f < p->dy + p->dh; ++y)
    for (int x = (int)fmaxf(0, ceilf(p->dx - 0.5f)); x < OTPV_SCREEN_W && (float)x + 0.5f < p->dx + p->dw; ++x)
      draw_texel(tex, x, y, p->sx + ((float)x + 0.5f - p->dx) / p->dw * p->sw, p->sy + ((float)y + 0.5f - p->dy) / p->dh * p->sh, k);
}

void gfx_texture_draw_pieces(const GfxTexture* tex, const GfxPiece* p, int n, uint32_t tint) {
  if (!tex || !(tint >> 24)) return;
  count_draw(6 * n);
  if (g_idle) return;
  const float k[4] = {light_of(tint), light_of(tint >> 8), light_of(tint >> 16), (float)(tint >> 24) / 255.0f};
  for (; n > 0; --n, ++p) {
    GfxCoverPlan plan;
    if (!gfx_cover_plan(tex->cover, p, g_blend == GFX_BLEND_ALPHA && tint >> 24 == 255, &plan)) {
      draw_piece(tex, p, k);
      continue;
    }
    for (int i = 0; i < plan.softs; ++i) draw_piece(tex, &plan.soft[i], k);
    g_solid = 1;
    for (int i = 0; i < plan.solids; ++i) draw_piece(tex, &plan.solid[i], k);
    g_solid = 0;
  }
}

void gfx_texture_draw_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh, uint32_t tint) {
  if (sw == 0.0f || sh == 0.0f || dw <= 0.0f || dh <= 0.0f) return;
  gfx_settle(&dx, &dw, sw);
  gfx_settle(&dy, &dh, sh);
  const GfxPiece p = {sx, sy, sw, sh, dx, dy, dw, dh};
  gfx_texture_draw_pieces(tex, &p, 1, tint);
}

void gfx_texture_draw(const GfxTexture* tex, float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex) return;
  gfx_texture_draw_uv(tex, 0.0f, 0.0f, (float)tex->w, (float)tex->h, dx, dy, dw, dh, tint);
}

// Whether the pixel's middle is in the triangle, and its weights; an edge shared by two is only in one.
static int in_triangle(const float t[6], float fx, float fy, double w[3]) {
  const double den = ((double)t[2] - t[0]) * ((double)t[5] - t[1]) - ((double)t[4] - t[0]) * ((double)t[3] - t[1]);
  if (fabs(den) < 1e-6) return 0;
  for (int k = 0; k < 3; ++k) {
    const float *a = &t[2 * ((k + 1) % 3)], *b = &t[2 * ((k + 2) % 3)];
    double e = ((double)b[0] - a[0]) * ((double)fy - a[1]) - ((double)b[1] - a[1]) * ((double)fx - a[0]);
    double ux = (double)b[0] - a[0], uy = (double)b[1] - a[1];
    if (den < 0) { e = -e; ux = -ux; uy = -uy; }
    if (e < 0 || (e == 0 && !(uy < 0 || (uy == 0 && ux > 0)))) return 0;
    w[k] = e / fabs(den);
  }
  return 1;
}

static void draw_tri(const GfxTexture* tex, const float t[6], const float uv[6], uint32_t tint) {
  if (g_idle) return;
  const float k[4] = {light_of(tint), light_of(tint >> 8), light_of(tint >> 16), (float)(tint >> 24) / 255.0f};
  const int x0 = (int)fmaxf(0, floorf(fminf(t[0], fminf(t[2], t[4])))), y0 = (int)fmaxf(0, floorf(fminf(t[1], fminf(t[3], t[5]))));
  const int x1 = (int)fminf(OTPV_SCREEN_W, ceilf(fmaxf(t[0], fmaxf(t[2], t[4])))), y1 = (int)fminf(OTPV_SCREEN_H, ceilf(fmaxf(t[1], fmaxf(t[3], t[5]))));
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      double w[3];
      if (!in_triangle(t, (float)x + 0.5f, (float)y + 0.5f, w)) continue;
      if (!tex) { blend(x, y, k, k[3]); continue; }
      draw_texel(tex, x, y, (float)(w[0] * uv[0] + w[1] * uv[2] + w[2] * uv[4]), (float)(w[0] * uv[1] + w[1] * uv[3] + w[2] * uv[5]), k);
    }
}

void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8], uint32_t tint) {
  if (!tex) return;
  count_draw(4);
  for (int k = 0; k < 2; ++k) {
    const int c[3] = {0, k + 1, k + 2};
    float t[6], v[6];
    for (int i = 0; i < 6; ++i) {
      t[i] = xy[2 * c[i / 2] + i % 2];
      v[i] = uv[2 * c[i / 2] + i % 2];
    }
    draw_tri(tex, t, v, tint);
  }
}

void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts, uint32_t tint) {
  if (!tex) return;
  count_draw(nverts);
  g_solid = tex->opaque && g_blend == GFX_BLEND_ALPHA && tint >> 24 == 255;
  for (int i = 0; i + 2 < nverts; i += 3) draw_tri(tex, &xy[2 * i], &uv[2 * i], tint);
  g_solid = 0;
}

void gfx_solid_tris(const float* xy, int nverts, uint32_t color) {
  for (int i = 0; i + 2 < nverts; i += 3) draw_tri(NULL, &xy[2 * i], NULL, color);
}

// ---------------------------------------------------------------- model target (3D Don)
// The same passes as gfx_vita2d.c: depth-tested triangles with 4 samples a pixel, resolved, then
// DonComposite.shader at one texel a screen pixel.
#define MODEL_COMP (GFX_MODEL_SIZE / 2 + 8)
static uint32_t g_mcol[GFX_MODEL_SIZE * GFX_MODEL_SIZE][4];
static float g_mz[GFX_MODEL_SIZE * GFX_MODEL_SIZE][4];
static uint32_t g_mres[GFX_MODEL_SIZE * GFX_MODEL_SIZE];
static uint32_t* g_mcomp[GFX_MODEL_PICTURES];

int gfx_model_ready(void) { return 1; }

// The poses, as they were given.
#define MODEL_POSES 8
#define MODEL_PARTS 80
static struct {
  struct { const GfxTexture* tex; GfxModelVertex* v; uint16_t* idx; int n; uint32_t color; int faded; } part[MODEL_PARTS];
  int parts;
} g_poses[MODEL_POSES + GFX_MODEL_APART];

int gfx_model_poses(void) { return MODEL_POSES; }
int gfx_model_apart(int which, unsigned bytes) { return bytes ? MODEL_POSES + which : -1; }
int gfx_model_room(unsigned bytes) { (void)bytes; return MODEL_POSES; }
unsigned gfx_model_bytes(int verts, int corners) { return (unsigned)verts * 20u + (unsigned)corners * 2u; }

void gfx_model_pose(int pose) {
  for (int i = 0; i < g_poses[pose].parts; ++i) {
    free(g_poses[pose].part[i].v);
    free(g_poses[pose].part[i].idx);
  }
  g_poses[pose].parts = 0;
}

static void add_part(int pose, const GfxTexture* tex, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx, uint32_t color, int faded) {
  if (g_poses[pose].parts == MODEL_PARTS || nidx < 3) return;
  const int k = g_poses[pose].parts++;
  g_poses[pose].part[k].tex = tex;
  g_poses[pose].part[k].v = (GfxModelVertex*)malloc((size_t)nverts * sizeof *v);
  g_poses[pose].part[k].idx = (uint16_t*)malloc((size_t)nidx * sizeof *idx);
  memcpy(g_poses[pose].part[k].v, v, (size_t)nverts * sizeof *v);
  memcpy(g_poses[pose].part[k].idx, idx, (size_t)nidx * sizeof *idx);
  g_poses[pose].part[k].n = nidx;
  g_poses[pose].part[k].color = color;
  g_poses[pose].part[k].faded = faded;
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
                      const GfxModelVertex* c, uint32_t color, int faded, int hides) {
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
        if (hides) {
          g_mz[at][k] = z;
          continue;
        }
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
            if (faded) {
              const double cx = x + 0.5, cy = y + 0.5;
              const double tb = ((cx - a->x) * (c->y - a->y) - (c->x - a->x) * (cy - a->y)) / den;
              const double tc = ((b->x - a->x) * (cy - a->y) - (cx - a->x) * (b->y - a->y)) / den;
              src[3] = 255.0f * fminf(1.0f, fmaxf(0.0f, (float)(a->u + tb * (b->u - a->u) + tc * (c->u - a->u))));
            }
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

void gfx_model_textured(int pose, const GfxTexture* tex, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx, int opaque) {
  (void)opaque;
  if (tex) add_part(pose, tex, v, nverts, idx, nidx, 0, 0);
}

void gfx_model_solid(int pose, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx, uint32_t color, int faded) {
  add_part(pose, NULL, v, nverts, idx, nidx, color, faded);
}

static void model_parts(int pose, int hides) {
  for (int p = 0; p < g_poses[pose].parts; ++p) {
    const GfxModelVertex* v = g_poses[pose].part[p].v;
    const uint16_t* idx = g_poses[pose].part[p].idx;
    for (int i = 0; i + 2 < g_poses[pose].part[p].n; i += 3)
      model_tri(g_poses[pose].part[p].tex, &v[idx[i]], &v[idx[i + 1]], &v[idx[i + 2]], g_poses[pose].part[p].color, g_poses[pose].part[p].faded, hides);
  }
}

void gfx_model_forget(int picture) {
  free(g_mcomp[picture]);
  g_mcomp[picture] = NULL;
}

int gfx_model_draw(int pose, int behind, int picture, float thickness, float fx, float fy) {
  if (!g_mcomp[picture] && !(g_mcomp[picture] = (uint32_t*)malloc(MODEL_COMP * MODEL_COMP * 4))) return 0;
  uint32_t* const comp = g_mcomp[picture];
  memset(g_mcol, 0, sizeof g_mcol);
  for (int i = 0; i < GFX_MODEL_SIZE * GFX_MODEL_SIZE; ++i)
    for (int k = 0; k < 4; ++k) g_mz[i][k] = 1.0f;
  if (behind >= 0) model_parts(behind, 1);
  model_parts(pose, 0);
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
      comp[y * MODEL_COMP + x] = pack4(out);
    }
  }
  return 1;
}

void gfx_model_show(int picture, float x, float y, float scale, float alpha) {
  const uint32_t* const comp = g_mcomp[picture];
  if (!comp) return;
  const float side = (float)MODEL_COMP * scale;
  for (int py = (int)floorf(y); py <= (int)ceilf(y + side); ++py)
    for (int px = (int)floorf(x); px <= (int)ceilf(x + side); ++px) {
      if (px < 0 || py < 0 || px >= OTPV_SCREEN_W || py >= OTPV_SCREEN_H) continue;
      const float u = ((float)px + 0.5f - x) / scale - 0.5f, v = ((float)py + 0.5f - y) / scale - 0.5f;
      const int left = (int)floorf(u), top = (int)floorf(v);
      const float fx = u - (float)left, fy = v - (float)top;
      float s[4] = {0, 0, 0, 0};  // premultiplied light and coverage between the texels
      for (int k = 0; k < 4; ++k) {
        const int tx = left + (k & 1), ty = top + (k >> 1);
        const float share = (k & 1 ? fx : 1.0f - fx) * (k >> 1 ? fy : 1.0f - fy);
        if (share <= 0.0f || tx < 0 || ty < 0 || tx >= MODEL_COMP || ty >= MODEL_COMP) continue;
        const uint32_t p = comp[ty * MODEL_COMP + tx];
        for (int c = 0; c < 3; ++c) s[c] += share * light_of(p >> (8 * c));
        s[3] += share * (float)(p >> 24) / 255.0f;
      }
      if (s[3] <= 0.0f) continue;
      float* d = g_fb[py * OTPV_SCREEN_W + px];
      for (int c = 0; c < 3; ++c) d[c] = fminf(1.0f, s[c] * alpha + d[c] * (1.0f - s[3] * alpha));
    }
}

// ---------------------------------------------------------------- frosted glass (GlassBlur.shader)
typedef struct { int w, h; float (*px)[3]; } Light;

static void light_tap(const Light* from, float u, float v, float weight, float out[3]) {
  const float x = u * (float)from->w - 0.5f, y = v * (float)from->h - 0.5f;
  const int ix = (int)floorf(x), iy = (int)floorf(y);
  for (int k = 0; k < 4; ++k) {
    int tx = ix + (k & 1), ty = iy + (k >> 1);
    const float share = (k & 1 ? x - (float)ix : 1.0f - x + (float)ix) * (k >> 1 ? y - (float)iy : 1.0f - y + (float)iy);
    tx = tx < 0 ? 0 : tx >= from->w ? from->w - 1 : tx;
    ty = ty < 0 ? 0 : ty >= from->h ? from->h - 1 : ty;
    for (int c = 0; c < 3; ++c) out[c] += weight * share * from->px[ty * from->w + tx][c];
  }
}

static Light light_pass(const Light* from, int w, int h, const GfxBlurTap* taps, int n) {
  Light to = {w, h, calloc((size_t)(w * h), sizeof(float[3]))};
  if (to.px && from->px)
    for (int i = 0; i < w * h; ++i)
      for (int t = 0; t < n; ++t)
        light_tap(from, ((float)(i % w) + 0.5f) / (float)w + taps[t].x / (float)from->w,
                  ((float)(i / w) + 0.5f) / (float)h + taps[t].y / (float)from->h, taps[t].weight, to.px[i]);
  return to;
}

static GfxTexture* g_glass;
static int g_glass_taken;

int gfx_glass_ready(void) {
  if (g_glass_taken) return 1;
  g_glass_taken = 1;
  Light at = {OTPV_SCREEN_W, OTPV_SCREEN_H, g_fb};
  for (int i = 0; i < GFX_BLUR_PASSES; ++i) {
    const int down = i < GFX_BLUR_DOWN, level = down ? i + 1 : 2 * GFX_BLUR_DOWN - 1 - i;
    const Light next = light_pass(&at, OTPV_SCREEN_W >> level, OTPV_SCREEN_H >> level, down ? k_blur_down : k_blur_up,
                                  down ? GFX_BLUR_DOWN_TAPS : GFX_BLUR_UP_TAPS);
    if (at.px != g_fb) free(at.px);
    at = next;
  }
  uint32_t* px = at.px ? malloc((size_t)(at.w * at.h) * sizeof *px) : NULL;
  if (px) {
    const float share = (float)(GFX_GLASS_TINT >> 24) / 255.0f;
    for (int i = 0; i < at.w * at.h; ++i) {
      for (int c = 0; c < 3; ++c) at.px[i][c] = at.px[i][c] * (1 - share) + light_of(GFX_GLASS_TINT >> (8 * c)) * share;
      px[i] = OTPV_RGB(value_of(at.px[i][0]), value_of(at.px[i][1]), value_of(at.px[i][2]));
    }
    g_glass = gfx_texture_create(px, at.w, at.h);
    if (g_glass) g_glass->opaque = 1;
  }
  free(px);
  free(at.px);
  return 0;
}

const GfxTexture* gfx_glass(void) { return g_glass; }

void gfx_glass_release(void) {
  if (g_glass) gfx_texture_free(g_glass);
  g_glass = NULL;
  g_glass_taken = 0;
}
