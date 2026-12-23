#include "backend_soft.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- PNG (stored deflate)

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
  if (fwrite(lenbuf, 1, 4, f) != 4) return 0;
  if (fwrite(type, 1, 4, f) != 4) return 0;
  if (len && fwrite(data, 1, len, f) != len) return 0;

  unsigned char* for_crc = malloc(len + 4);
  if (!for_crc) return 0;
  memcpy(for_crc, type, 4);
  if (len) memcpy(for_crc + 4, data, len);
  const uint32_t crc = crc_of(for_crc, len + 4);
  free(for_crc);

  unsigned char crcbuf[4];
  put32(crcbuf, crc);
  return fwrite(crcbuf, 1, 4, f) == 4;
}

bool ot_soft_save_png(const OtSoft* s, const char* path) {
  FILE* f = fopen(path, "wb");
  if (!f) return false;

  static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (fwrite(sig, 1, 8, f) != 8) { fclose(f); return false; }

  unsigned char ihdr[13];
  put32(ihdr, (uint32_t)s->w);
  put32(ihdr + 4, (uint32_t)s->h);
  ihdr[8] = 8;   // bit depth
  ihdr[9] = 6;   // RGBA
  ihdr[10] = 0;  // deflate
  ihdr[11] = 0;  // filter
  ihdr[12] = 0;  // no interlace
  if (!png_chunk(f, "IHDR", ihdr, sizeof ihdr)) { fclose(f); return false; }

  // Raw scanlines with filter byte 0, wrapped in a zlib stream of stored blocks.
  const size_t stride = (size_t)s->w * 4 + 1;
  const size_t raw_len = stride * (size_t)s->h;
  unsigned char* raw = malloc(raw_len);
  if (!raw) { fclose(f); return false; }
  for (int y = 0; y < s->h; ++y) {
    unsigned char* row = raw + (size_t)y * stride;
    row[0] = 0;
    for (int x = 0; x < s->w; ++x) {
      const uint32_t p = s->px[(size_t)y * (size_t)s->w + (size_t)x];
      unsigned char* o = row + 1 + (size_t)x * 4;
      o[0] = (unsigned char)(p & 0xFF);
      o[1] = (unsigned char)((p >> 8) & 0xFF);
      o[2] = (unsigned char)((p >> 16) & 0xFF);
      o[3] = (unsigned char)((p >> 24) & 0xFF);
    }
  }

  const size_t blocks = (raw_len + 65534) / 65535;
  const size_t z_len = 2 + raw_len + blocks * 5 + 4;
  unsigned char* z = malloc(z_len);
  if (!z) { free(raw); fclose(f); return false; }
  size_t at = 0;
  z[at++] = 0x78;
  z[at++] = 0x01;
  for (size_t off = 0; off < raw_len; off += 65535) {
    const size_t n = (raw_len - off) < 65535 ? (raw_len - off) : 65535;
    const int last = (off + n) >= raw_len;
    z[at++] = (unsigned char)(last ? 1 : 0);
    z[at++] = (unsigned char)(n & 0xFF);
    z[at++] = (unsigned char)(n >> 8);
    z[at++] = (unsigned char)(~n & 0xFF);
    z[at++] = (unsigned char)((~n >> 8) & 0xFF);
    memcpy(z + at, raw + off, n);
    at += n;
  }
  // adler32 of the raw data
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < raw_len; ++i) {
    a = (a + raw[i]) % 65521u;
    b = (b + a) % 65521u;
  }
  put32(z + at, (b << 16) | a);
  at += 4;

  const bool ok = png_chunk(f, "IDAT", z, at) && png_chunk(f, "IEND", NULL, 0);
  free(z);
  free(raw);
  fclose(f);
  return ok;
}

// ---------------------------------------------------------------- rasteriser

bool ot_soft_init(OtSoft* s, int w, int h) {
  memset(s, 0, sizeof *s);
  s->w = w;
  s->h = h;
  s->px = calloc((size_t)w * (size_t)h, sizeof(uint32_t));
  if (!s->px) return false;
  // Texture 0 is the 1x1 white texel behind every solid rectangle.
  static uint32_t white = 0xFFFFFFFFu;
  s->tex[0].id = 0;
  s->tex[0].w = 1;
  s->tex[0].h = 1;
  s->tex[0].px = &white;
  s->ntex = 1;
  return true;
}

void ot_soft_free(OtSoft* s) {
  for (int i = 1; i < s->ntex; ++i) free(s->tex[i].px);
  free(s->px);
  memset(s, 0, sizeof *s);
}

static bool soft_upload(void* user, int id, const void* rgba, int w, int h) {
  OtSoft* s = user;
  for (int i = 1; i < s->ntex; ++i) {
    if (s->tex[i].id == id) {
      free(s->tex[i].px);
      s->tex[i].px = malloc((size_t)w * (size_t)h * 4);
      if (!s->tex[i].px) return false;
      memcpy(s->tex[i].px, rgba, (size_t)w * (size_t)h * 4);
      s->tex[i].w = w;
      s->tex[i].h = h;
      return true;
    }
  }
  if (s->ntex >= OT_SOFT_MAX_TEX) return false;
  OtSoftTex* t = &s->tex[s->ntex++];
  t->id = id;
  t->w = w;
  t->h = h;
  t->px = malloc((size_t)w * (size_t)h * 4);
  if (!t->px) return false;
  memcpy(t->px, rgba, (size_t)w * (size_t)h * 4);
  return true;
}

static void soft_scissor(void* user, bool on, OtRect rect) {
  OtSoft* s = user;
  s->scissor_on = on;
  s->scissor = rect;
}

static OtSoftTex* find_tex(OtSoft* s, int id) {
  for (int i = 0; i < s->ntex; ++i)
    if (s->tex[i].id == id) return &s->tex[i];
  return NULL;
}

static void soft_batch(void* user, int texture, const OtVertex* v, int nverts) {
  OtSoft* s = user;
  OtSoftTex* t = find_tex(s, texture);
  if (!t) return;

  for (int q = 0; q + 3 < nverts; q += 4) {
    const OtVertex* a = &v[q];
    const OtVertex* c = &v[q + 2];
    int x0 = (int)(a->x + 0.5f), y0 = (int)(a->y + 0.5f);
    int x1 = (int)(c->x + 0.5f), y1 = (int)(c->y + 0.5f);
    if (x1 < x0) { const int t2 = x0; x0 = x1; x1 = t2; }
    if (y1 < y0) { const int t2 = y0; y0 = y1; y1 = t2; }

    if (s->scissor_on) {
      const int sx0 = (int)s->scissor.x, sy0 = (int)s->scissor.y;
      const int sx1 = (int)(s->scissor.x + s->scissor.w), sy1 = (int)(s->scissor.y + s->scissor.h);
      if (x0 < sx0) x0 = sx0;
      if (y0 < sy0) y0 = sy0;
      if (x1 > sx1) x1 = sx1;
      if (y1 > sy1) y1 = sy1;
    }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > s->w) x1 = s->w;
    if (y1 > s->h) y1 = s->h;

    const float du = (c->u - a->u) / (float)((x1 - x0) > 0 ? (x1 - x0) : 1);
    const float dv = (c->v - a->v) / (float)((y1 - y0) > 0 ? (y1 - y0) : 1);
    const uint32_t tint = a->color;
    const uint32_t tr = tint & 0xFF, tg = (tint >> 8) & 0xFF, tb = (tint >> 16) & 0xFF;
    const uint32_t ta = (tint >> 24) & 0xFF;

    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        int tx = (int)(a->u + du * (float)(x - x0));
        int ty = (int)(a->v + dv * (float)(y - y0));
        if (tx < 0) tx = 0;
        if (ty < 0) ty = 0;
        if (tx >= t->w) tx = t->w - 1;
        if (ty >= t->h) ty = t->h - 1;

        const uint32_t s0 = t->px[(size_t)ty * (size_t)t->w + (size_t)tx];
        const uint32_t sa = (s0 >> 24) & 0xFF;
        const uint32_t alpha = sa * ta / 255u;
        if (alpha == 0) continue;

        const uint32_t sr = (s0 & 0xFF) * tr / 255u;
        const uint32_t sg = ((s0 >> 8) & 0xFF) * tg / 255u;
        const uint32_t sb = ((s0 >> 16) & 0xFF) * tb / 255u;

        uint32_t* d = &s->px[(size_t)y * (size_t)s->w + (size_t)x];
        const uint32_t dr = *d & 0xFF, dg = (*d >> 8) & 0xFF, db = (*d >> 16) & 0xFF;
        const uint32_t orr = (sr * alpha + dr * (255u - alpha)) / 255u;
        const uint32_t og = (sg * alpha + dg * (255u - alpha)) / 255u;
        const uint32_t ob = (sb * alpha + db * (255u - alpha)) / 255u;
        *d = 0xFF000000u | (ob << 16) | (og << 8) | orr;
      }
    }
    ++s->quads;
  }
}

OtDrawBackend ot_soft_backend(OtSoft* s) {
  OtDrawBackend b;
  b.user = s;
  b.texture_upload = soft_upload;
  b.set_scissor = soft_scissor;
  b.batch = soft_batch;
  return b;
}
