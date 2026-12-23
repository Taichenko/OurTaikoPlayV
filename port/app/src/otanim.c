#include "otanim.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "gfx.h"

typedef struct {
  float u[4];
  float v[4];
  float x0, y0, x1, y1;
  uint8_t blend;
} OtPart;

typedef struct {
  uint16_t part;
  uint8_t alpha;
  int16_t at[8];
} OtDraw;

typedef struct {
  float fps;
  int loops;
  uint32_t loop_from;
  uint32_t frame_count;
  uint32_t* frames;  // frame_count + 1 offsets into draws
  OtDraw* draws;
  uint32_t draw_count;
} OtClip;

struct Otanim {
  GfxTexture* tex;
  float tex_w, tex_h;
  float vx0, vy0, vx1, vy1;
  float unit;
  OtPart* parts;
  int nparts;
  OtClip clip;
};

typedef struct {
  const unsigned char* p;
  size_t len;
  size_t off;
  int err;
} Rd;

static void rd_init(Rd* r, const unsigned char* p, size_t len) {
  r->p = p; r->len = len; r->off = 0; r->err = 0;
}

static const unsigned char* rd_take(Rd* r, size_t n) {
  if (r->err || r->off + n > r->len) { r->err = 1; return NULL; }
  const unsigned char* q = r->p + r->off;
  r->off += n;
  return q;
}

static uint8_t rd_u8(Rd* r) {
  const unsigned char* q = rd_take(r, 1);
  return q ? q[0] : 0;
}

static uint16_t rd_u16(Rd* r) {
  const unsigned char* q = rd_take(r, 2);
  if (!q) return 0;
  return (uint16_t)(q[0] | (q[1] << 8));
}

static uint32_t rd_u32(Rd* r) {
  const unsigned char* q = rd_take(r, 4);
  if (!q) return 0;
  return (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16) | ((uint32_t)q[3] << 24);
}

static float rd_f32(Rd* r) {
  uint32_t v = rd_u32(r);
  float f;
  memcpy(&f, &v, 4);
  return f;
}

static int inflate_chunk(const unsigned char* in, size_t in_len, unsigned char** out, size_t* out_len) {
  z_stream s;
  memset(&s, 0, sizeof s);
  if (inflateInit2(&s, -15) != Z_OK) return 0;
  size_t cap = in_len * 4 + 4096;
  unsigned char* buf = (unsigned char*)malloc(cap);
  if (!buf) { inflateEnd(&s); return 0; }
  s.next_in = (Bytef*)in;
  s.avail_in = (uInt)in_len;
  size_t total = 0;
  for (;;) {
    if (total == cap) {
      cap *= 2;
      unsigned char* nb = (unsigned char*)realloc(buf, cap);
      if (!nb) { free(buf); inflateEnd(&s); return 0; }
      buf = nb;
    }
    s.next_out = buf + total;
    s.avail_out = (uInt)(cap - total);
    int rc = inflate(&s, Z_NO_FLUSH);
    total = (size_t)(cap - s.avail_out);
    if (rc == Z_STREAM_END) break;
    if (rc != Z_OK) { free(buf); inflateEnd(&s); return 0; }
    if (s.avail_in == 0 && rc == Z_BUF_ERROR) { free(buf); inflateEnd(&s); return 0; }
  }
  inflateEnd(&s);
  *out = buf;
  *out_len = total;
  return 1;
}

static int is_upright(const int16_t* at, const OtPart* part) {
  for (int a = 0; a < 4; ++a) {
    for (int b = 0; b < 4; ++b) {
      const int dx = (int)at[2 * a] - (int)at[2 * b];
      const int dy = (int)at[2 * a + 1] - (int)at[2 * b + 1];
      const float du = part->u[a] - part->u[b];
      const float dv = part->v[a] - part->v[b];
      if ((dx == 0) != (fabsf(du) < 0.01f)) return 0;
      if ((dy == 0) != (fabsf(dv) < 0.01f)) return 0;
      if ((float)dx * du < 0.0f) return 0;
      if ((float)dy * dv > 0.0f) return 0;
    }
  }
  return 1;
}

static unsigned char* read_file(const char* path, size_t* len) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  if (n <= 0) { fclose(f); return NULL; }
  unsigned char* data = (unsigned char*)malloc((size_t)n);
  if (!data) { fclose(f); return NULL; }
  if (fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return NULL; }
  fclose(f);
  *len = (size_t)n;
  return data;
}

static int parse_parts(Otanim* a, const unsigned char* chunk, size_t chunk_len) {
  unsigned char* data = NULL;
  size_t len = 0;
  if (!inflate_chunk(chunk, chunk_len, &data, &len)) return 0;
  Rd r;
  rd_init(&r, data, len);
  int cap = 32;
  a->parts = (OtPart*)calloc((size_t)cap, sizeof(OtPart));
  if (!a->parts) { free(data); return 0; }
  a->nparts = 0;
  while (!r.err && r.off < r.len) {
    const uint16_t nl = rd_u16(&r);
    if (nl > 0) rd_take(&r, nl);
    OtPart p;
    p.blend = rd_u8(&r);  // Otanim.Blend: 0 Normal, 1 Additive, 2 Multiply, 3 Screen
    const uint16_t corners = rd_u16(&r);
    const uint16_t indices = rd_u16(&r);
    if (corners != 4) { r.err = 1; break; }
    for (int i = 0; i < 4; ++i) {
      p.u[i] = (float)rd_u16(&r) / 65535.0f * a->tex_w;
      p.v[i] = (float)rd_u16(&r) / 65535.0f * a->tex_h;
    }
    if (indices) rd_take(&r, (size_t)indices * 2);
    p.x0 = p.u[0]; p.x1 = p.u[0]; p.y0 = p.v[0]; p.y1 = p.v[0];
    for (int i = 1; i < 4; ++i) {
      if (p.u[i] < p.x0) p.x0 = p.u[i];
      if (p.u[i] > p.x1) p.x1 = p.u[i];
      if (p.v[i] < p.y0) p.y0 = p.v[i];
      if (p.v[i] > p.y1) p.y1 = p.v[i];
    }
    if (a->nparts == cap) {
      cap *= 2;
      OtPart* np = (OtPart*)realloc(a->parts, (size_t)cap * sizeof(OtPart));
      if (!np) { r.err = 1; break; }
      a->parts = np;
    }
    a->parts[a->nparts++] = p;
  }
  free(data);
  return !r.err;
}

static int parse_clip(Otanim* a, const unsigned char* chunk, size_t chunk_len, const char* wanted) {
  unsigned char* data = NULL;
  size_t len = 0;
  if (!inflate_chunk(chunk, chunk_len, &data, &len)) return 0;
  Rd r;
  rd_init(&r, data, len);
  const uint16_t nl = rd_u16(&r);
  const char* name = (const char*)rd_take(&r, nl);
  int keep = 0;
  if (name) {
    char nb[64];
    size_t copy = nl < sizeof(nb) - 1 ? nl : sizeof(nb) - 1;
    memcpy(nb, name, copy);
    nb[copy] = 0;
    keep = (strcmp(nb, wanted) == 0);
  }
  const float fps = rd_f32(&r);
  const uint8_t loops = rd_u8(&r) & 1;
  const uint32_t frame_count = rd_u32(&r);
  const uint32_t loop_from = rd_u32(&r);
  if (!keep) { free(data); return 1; }
  if (r.err || frame_count == 0) { free(data); return 0; }

  OtClip* c = &a->clip;
  c->fps = fps;
  c->loops = loops;
  c->loop_from = loop_from;
  c->frame_count = frame_count;
  c->frames = (uint32_t*)calloc((size_t)frame_count + 1, sizeof(uint32_t));
  if (!c->frames) { free(data); return 0; }
  size_t draw_cap = 256;
  c->draws = (OtDraw*)malloc(draw_cap * sizeof(OtDraw));
  if (!c->draws) { free(data); return 0; }
  uint32_t total = 0;
  uint32_t prev_start = 0, prev_end = 0;

  for (uint32_t f = 0; f < frame_count && !r.err; ++f) {
    c->frames[f] = total;
    const uint16_t n = rd_u16(&r);
    for (uint16_t k = 0; k < n; ++k) {
      OtDraw d;
      memset(&d, 0, sizeof d);
      d.part = rd_u16(&r);
      const uint8_t flags = rd_u8(&r);
      rd_take(&r, 3);
      d.alpha = rd_u8(&r);
      for (int j = 0; j < 8; ++j) {
        const uint16_t raw = rd_u16(&r);
        d.at[j] = (int16_t)raw;
      }
      if (flags & 1) {
        // Difference from the same part drawn in the previous frame.
        for (uint32_t q = prev_start; q < prev_end; ++q) {
          if (c->draws[q].part == d.part) {
            for (int j = 0; j < 8; ++j) {
              d.at[j] = (int16_t)((uint16_t)d.at[j] + (uint16_t)c->draws[q].at[j]);
            }
            break;
          }
        }
      }
      if (total == draw_cap) {
        draw_cap *= 2;
        OtDraw* nd = (OtDraw*)realloc(c->draws, draw_cap * sizeof(OtDraw));
        if (!nd) { r.err = 1; break; }
        c->draws = nd;
      }
      c->draws[total++] = d;
    }
    prev_start = c->frames[f];
    prev_end = total;
  }
  c->frames[frame_count] = total;
  c->draw_count = total;
  free(data);
  return !r.err;
}

Otanim* otanim_load(const char* dir, const char* name, const char* clip_name) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s.otanim", dir, name);
  size_t file_len = 0;
  unsigned char* file = read_file(path, &file_len);
  if (!file) {
    fprintf(stderr, "otanim: missing %s\n", path);
    return NULL;
  }
  Otanim* a = (Otanim*)calloc(1, sizeof(Otanim));
  if (!a) { free(file); return NULL; }
  a->vx0 = 0; a->vy0 = 0; a->vx1 = 1; a->vy1 = 1; a->unit = 1;

  Rd r;
  rd_init(&r, file, file_len);
  if (rd_u16(&r) != 0x544F || rd_u16(&r) != 0x4E41) { r.err = 1; }  // "OTAN"
  rd_u16(&r);  // version
  rd_u16(&r);  // premultiplied flag
  while (!r.err && r.off < r.len) {
    const char* tag = (const char*)rd_take(&r, 4);
    if (!tag) break;
    const uint32_t count = rd_u32(&r);
    const unsigned char* chunk = rd_take(&r, count);
    if (!chunk) break;
    if (memcmp(tag, "INFO", 4) == 0) {
      Rd ir;
      rd_init(&ir, chunk, count);
      a->vx0 = rd_f32(&ir);
      a->vy0 = rd_f32(&ir);
      a->vx1 = rd_f32(&ir);
      a->vy1 = rd_f32(&ir);
      a->unit = rd_f32(&ir);
    } else if (memcmp(tag, "TEXR", 4) == 0) {
      a->tex = gfx_texture_load_mem(chunk, (int)count);
      if (a->tex) {
        a->tex_w = (float)gfx_texture_width(a->tex);
        a->tex_h = (float)gfx_texture_height(a->tex);
      }
    } else if (memcmp(tag, "PART", 4) == 0) {
      if (!a->tex || !parse_parts(a, chunk, count)) r.err = 1;
    } else if (memcmp(tag, "CLIP", 4) == 0) {
      if (!parse_clip(a, chunk, count, clip_name)) r.err = 1;
    }
  }
  free(file);
  if (r.err || !a->tex || !a->clip.draws) {
    fprintf(stderr, "otanim: failed to load %s (clip %s)\n", path, clip_name);
    otanim_free(a);
    return NULL;
  }
  return a;
}

void otanim_free(Otanim* a) {
  if (!a) return;
  if (a->tex) gfx_texture_free(a->tex);
  free(a->parts);
  free(a->clip.frames);
  free(a->clip.draws);
  free(a);
}

float otanim_fps(const Otanim* a) { return a ? a->clip.fps : 0.0f; }
int otanim_frame_count(const Otanim* a) { return a ? (int)a->clip.frame_count : 0; }

void otanim_draw(Otanim* a, double seconds, float area_x, float area_y, float area_w,
                 float area_h, float alpha) {
  if (!a || alpha <= 0.0f) return;
  OtClip* c = &a->clip;
  if (c->frame_count == 0) return;
  const double fps = c->fps > 0.0f ? (double)c->fps : 60.0;
  // Otanim.FrameAt: the clip position in frames, looped from loop_from once past the end; the
  // fraction toward the next frame's first draw of the same part is then eased (Otanim.Sample),
  // so a 40 fps dancer rig is smooth at 60 fps instead of holding frames.
  double at = seconds * fps;
  if (at < 0.0) at = 0.0;
  if (c->loops && at >= (double)c->frame_count) {
    const double start = c->loop_from < c->frame_count ? (double)c->loop_from : 0.0;
    const double span = (double)c->frame_count - start;
    if (span > 0.0) at = start + fmod(at - start, span);
  }
  int frame = (int)at;
  if (frame >= (int)c->frame_count) frame = (int)c->frame_count - 1;
  if (frame < 0) frame = 0;
  float toward = (float)(at - floor(at));
  if (toward < 0.0f) toward = 0.0f;
  int next = -1;
  if (toward > 0.0f) {
    if (frame + 1 < (int)c->frame_count) next = frame + 1;
    else if (c->loops && c->loop_from < c->frame_count) next = (int)c->loop_from;
    else toward = 0.0f;  // a one-shot holds its last frame
  }
  if (!c->loops && at >= (double)c->frame_count) toward = 0.0f;

  const float vw = a->vx1 - a->vx0, vh = a->vy1 - a->vy0;
  if (vw <= 0.0f || vh <= 0.0f) return;
  const float sx = area_w / vw, sy = area_h / vh;
  const uint32_t start = c->frames[frame], end = c->frames[frame + 1];
  for (uint32_t i = start; i < end; ++i) {
    const OtDraw* d = &c->draws[i];
    if (d->part >= a->nparts) continue;
    const OtPart* p = &a->parts[d->part];
    float corners[8];
    float da = (float)d->alpha;
    int match = -1;
    if (next >= 0 && toward > 0.0f) {
      for (uint32_t q = c->frames[next]; q < c->frames[next + 1]; ++q) {
        if (c->draws[q].part == d->part) { match = (int)q; break; }
      }
    }
    for (int k = 0; k < 8; ++k) {
      float v = (float)d->at[k];
      if (match >= 0) {
        const float nv = (float)c->draws[match].at[k];
        v += (nv - v) * toward;
      }
      corners[k] = v * a->unit;
    }
    if (match >= 0) da += ((float)c->draws[match].alpha - da) * toward;
    const float op = (da / 255.0f) * alpha;
    if (op <= 0.0f) continue;
    uint32_t opa = (uint32_t)(op * 255.0f);
    if (opa > 255) opa = 255;

    if (p->blend) gfx_set_blend((int)p->blend);
    if (is_upright(d->at, p)) {
      float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
      for (int k = 0; k < 4; ++k) {
        const float x = area_x + (corners[2 * k] - a->vx0) * sx;
        const float y = area_y + (a->vy1 - corners[2 * k + 1]) * sy;
        if (x < left) left = x;
        if (x > right) right = x;
        if (y < top) top = y;
        if (y > bottom) bottom = y;
      }
      if (right > left && bottom > top) {
        gfx_texture_draw_uv(a->tex, p->x0, p->y0, p->x1 - p->x0, p->y1 - p->y0, left, top,
                            right - left, bottom - top, OTPV_RGBA(255, 255, 255, opa));
      }
    } else {
      float xy[8], uv[8];
      for (int k = 0; k < 4; ++k) {
        xy[2 * k] = area_x + (corners[2 * k] - a->vx0) * sx;
        xy[2 * k + 1] = area_y + (a->vy1 - corners[2 * k + 1]) * sy;
        uv[2 * k] = p->u[k];
        uv[2 * k + 1] = p->v[k];
      }
      gfx_texture_draw_quad(a->tex, xy, uv, OTPV_RGBA(255, 255, 255, opa));
    }
    if (p->blend) gfx_set_blend(GFX_BLEND_ALPHA);
  }
}
