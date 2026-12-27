#include "otanim.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#include "gfx.h"
#include "gfx_cover.h"
#include "pictures.h"
#include "png_half.h"
#include "stage_pack.h"

typedef struct {
  float u[4];
  float v[4];
  float x0, y0, x1, y1;
  uint8_t blend;
} OtPart;

// A draw as the file has it: u16 part, u8 flags, three of a colour, u8 alpha, eight s16. A long clip has
// hundreds of thousands, of which a frame shows some dozens, so they are left packed.
#define DRAW_BYTES 23
static unsigned get16(const unsigned char* p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned draw_part(const unsigned char* d) { return get16(d); }
static unsigned draw_alpha(const unsigned char* d) { return d[6]; }
static void draw_at(const unsigned char* d, int16_t at[8]) {
  for (int k = 0; k < 8; ++k) at[k] = (int16_t)get16(d + 7 + 2 * k);
}

// A long clip is 15 MB inflated, which a heap in pieces need not have in one: it is kept in blocks,
// each twice the one before up to BLOCK_MOST, with whole frames in them.
#define BLOCK_LEAST 4096u
#define BLOCK_MOST (128u * 1024u)
typedef struct OtBlock {
  struct OtBlock* before;
  unsigned char bytes[];
} OtBlock;

typedef struct {
  char name[32];
  float fps;
  int loops;
  uint32_t loop_from;
  uint32_t frame_count;
  unsigned char** frames;  // each frame's draws, in the blocks: a u16 count, then the draws
  OtBlock* blocks;         // the last one
} OtClip;

struct Otanim {
  GfxTexture* tex;
  float tex_w, tex_h;  // where in it the picture ends
  int px_w, px_h;
  float vx0, vy0, vx1, vy1;
  float unit;
  OtPart* parts;
  int nparts;
  OtClip* clips;
  int nclips;
  uint32_t* px;  // the picture until there is a texture of it (otanim_open's alone)
  GfxCover* cover;  // and what of it can be seen through
  GfxTexture* other;  // otanim_open_site
  uint32_t* other_px;
  size_t room;  // that many bytes of clips may still come out of the file; 0: as many as there are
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

#define PARTS_MOST (16u << 20)  // inflated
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
      if (cap > PARTS_MOST) { free(buf); inflateEnd(&s); return 0; }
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
  unsigned char* fit = (unsigned char*)realloc(buf, total ? total : 1);
  if (fit) buf = fit;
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

// Whether the packed clip is the one called `wanted`: its name comes first.
static int clip_is(const unsigned char* chunk, size_t chunk_len, const char* wanted) {
  unsigned char head[80];
  z_stream s;
  memset(&s, 0, sizeof s);
  if (inflateInit2(&s, -15) != Z_OK) return 0;
  s.next_in = (Bytef*)chunk;
  s.avail_in = (uInt)chunk_len;
  s.next_out = head;
  s.avail_out = sizeof head;
  inflate(&s, Z_SYNC_FLUSH);
  const size_t got = sizeof head - s.avail_out, n = strlen(wanted);
  inflateEnd(&s);
  return got >= n + 2 && (size_t)(head[0] | (head[1] << 8)) == n && memcmp(head + 2, wanted, n) == 0;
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
    // Otanim.Blend: 0 Normal, 1 Additive, 2 Multiply, 3 Screen. OtanimView draws a Multiply as a Normal one; a Screen
    // is nearly an Additive one, and no published file has any.
    const uint8_t blend = rd_u8(&r);
    p.blend = blend == 1 || blend == 3 ? GFX_BLEND_ADD : GFX_BLEND_ALPHA;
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

// A packed clip that is read and inflated a piece at a time.
#define PACKED_BYTES (32u * 1024u)
#define SHRUNK_MOST 8  // old pixels a new one covers along a side
typedef struct {
  z_stream z;
  FILE* f;
  size_t left;        // of the chunk, still in the file
  size_t* room;       // Otanim.room, or NULL
  unsigned char* in;  // PACKED_BYTES
  int ended, err;
} Unpack;

static void unpack_more(Unpack* u) {
  const size_t n = u->left < PACKED_BYTES ? u->left : PACKED_BYTES;
  if (fread(u->in, 1, n, u->f) != n) u->err = 1;
  u->left -= n;
  u->z.next_in = u->in;
  u->z.avail_in = (uInt)n;
}

// The next `n` bytes, or as many as there are.
static size_t unpack(Unpack* u, unsigned char* to, size_t n) {
  if (u->room) {
    if (*u->room <= n) u->err = 1;
    else *u->room -= n;
  }
  u->z.next_out = to;
  u->z.avail_out = u->err ? 0 : (uInt)n;
  while (u->z.avail_out && !u->ended && !u->err) {
    if (!u->z.avail_in && u->left) unpack_more(u);
    const int rc = inflate(&u->z, Z_NO_FLUSH);
    if (rc == Z_STREAM_END) u->ended = 1;
    else if (rc != Z_OK) u->err = 1;  // Z_BUF_ERROR too: the chunk is over and the clip is not
  }
  return u->err && !u->z.avail_out ? 0 : n - u->z.avail_out;
}

// Adds to a frame's draws what they are the difference from: the same parts in the previous frame,
// which has been resolved.
static void resolve(unsigned char* frame, const unsigned char* before) {
  const unsigned n = get16(frame), had = get16(before);
  for (unsigned k = 0; k < n; ++k) {
    unsigned char* d = frame + 2 + k * DRAW_BYTES;
    if (!(d[2] & 1)) continue;
    // Nearly always it has the same place there.
    const int same = k < had && draw_part(before + 2 + k * DRAW_BYTES) == draw_part(d);
    int first = same;
    for (unsigned q = 0; q < k && first; ++q) first = draw_part(before + 2 + q * DRAW_BYTES) != draw_part(d);
    for (unsigned q = first ? k : 0; q < had; ++q) {
      const unsigned char* e = before + 2 + q * DRAW_BYTES;
      if (draw_part(e) != draw_part(d)) continue;
      for (int j = 7; j < DRAW_BYTES; j += 2) {
        const unsigned v = get16(d + j) + get16(e + j);
        d[j] = (unsigned char)v;
        d[j + 1] = (unsigned char)(v >> 8);
      }
      break;
    }
  }
}

#define SITE_DRAWS 512u  // in a frame: resolve compares each with each
static int parse_frames(OtClip* c, Unpack* u) {
  size_t size = BLOCK_LEAST, have = 0;  // of the last block; what it has from `at` on is not a whole frame
  unsigned char* at = NULL;
  for (uint32_t f = 0; f < c->frame_count;) {
    const size_t want = have < 2 ? 2 : 2 + (size_t)get16(at) * DRAW_BYTES;
    if (u->room && want > 2 + SITE_DRAWS * DRAW_BYTES) return 0;
    if (have >= want) {
      c->frames[f] = at;
      if (f) resolve(at, c->frames[f - 1]);
      ++f;
      at += want;
      have -= want;
      continue;
    }
    if (u->ended || u->err) return 0;
    if (c->blocks && size < BLOCK_MOST) size *= 2;
    const size_t room = size - sizeof(OtBlock) > want ? size - sizeof(OtBlock) : want;
    OtBlock* b = (OtBlock*)malloc(sizeof(OtBlock) + room);
    if (!b) return 0;
    if (have) memcpy(b->bytes, at, have);
    b->before = c->blocks;
    c->blocks = b;
    at = b->bytes;
    have += unpack(u, at + have, room - have);
  }
  return 1;
}

// The clip in the `left` bytes that follow in the file, of which `head` has the first `have` already.
static int parse_clip(OtClip* c, const unsigned char* head, size_t have, FILE* f, size_t left, size_t* room) {
  Unpack u;
  memset(&u, 0, sizeof u);
  if (inflateInit2(&u.z, -15) != Z_OK) return 0;
  u.z.next_in = (Bytef*)head;
  u.z.avail_in = (uInt)have;
  u.f = f;
  u.left = left;
  u.room = *room ? room : NULL;
  u.in = (unsigned char*)malloc(PACKED_BYTES);
  int ok = 0;
  unsigned char some[256];
  if (u.in && unpack(&u, some, 2) == 2) {
    size_t name = get16(some), at = 0;
    while (name && !u.ended && !u.err) {
      const size_t got = unpack(&u, some, name < sizeof some ? name : sizeof some);
      for (size_t k = 0; k < got && at + 1 < sizeof c->name; ++k) c->name[at++] = (char)some[k];
      name -= got;
    }
    c->name[at] = 0;
    Rd r;
    rd_init(&r, some, name ? 0 : unpack(&u, some, 13));
    c->fps = rd_f32(&r);
    c->loops = rd_u8(&r) & 1;
    c->frame_count = rd_u32(&r);
    c->loop_from = rd_u32(&r);
    // A frame is two bytes at least, and deflate makes no more than 1032 of one.
    if (!r.err && c->frame_count && c->frame_count / 516 <= have + left && (uint64_t)c->frame_count * sizeof *c->frames <= SIZE_MAX / 2 &&
        (!u.room || c->frame_count <= *u.room / sizeof *c->frames)) {
      c->frames = (unsigned char**)malloc((size_t)c->frame_count * sizeof *c->frames);
      ok = c->frames && parse_frames(c, &u);
    }
    // To the end of the chunk, which is where the next one starts, and of what is packed in it.
    while (ok && !u.ended && !u.err) unpack(&u, some, sizeof some);
    while (ok && u.left && !u.err) unpack_more(&u);
    if (u.err) ok = 0;
  }
  free(u.in);
  inflateEnd(&u.z);
  return ok;
}

// ---------------------------------------------------------------- the picture
// Its rows as they come; for a packed one also what unpacks them.
typedef struct {
  Otanim* a;
  int row;
  z_stream z;
  int unpacking, ended;
} PictureRd;

static int picture_begins(void* user, int w, int h, float ends_x, float ends_y) {
  Otanim* a = ((PictureRd*)user)->a;
  if (a->px || a->tex || w < 1 || h < 1 || w > STAGE_PICTURE_MOST || h > STAGE_PICTURE_MOST) return 0;
  if (!(ends_x > 0 && ends_x <= (float)w && ends_y > 0 && ends_y <= (float)h)) return 0;
  a->px = (uint32_t*)malloc((size_t)w * (size_t)h * 4);
  a->px_w = w;
  a->px_h = h;
  a->tex_w = ends_x;
  a->tex_h = ends_y;
  return a->px != NULL;
}

static int picture_row(void* user, const uint32_t* px) {
  PictureRd* r = (PictureRd*)user;
  if (r->row >= r->a->px_h) return 0;
  memcpy(r->a->px + (size_t)r->row++ * (size_t)r->a->px_w, px, (size_t)r->a->px_w * 4);
  return 1;
}

static int png_halved(PictureRd* r, FILE* f, size_t left) {
  const PngHalfSink sink = {picture_begins, picture_row, r};
  PngHalf* png = png_half_new(STAGE_PICTURE_MOST, &sink);
  unsigned char* some = (unsigned char*)malloc(PACKED_BYTES);
  int ok = png && some;
  while (ok && left) {
    const size_t n = left < PACKED_BYTES ? left : PACKED_BYTES;
    ok = fread(some, 1, n, f) == n && png_half_feed(png, some, n);
    left -= n;
  }
  ok = ok && png_half_whole(png);
  png_half_free(png);
  free(some);
  return ok;
}

// "TEXH", and the "TEXD"s after it.
static int packed_begins(PictureRd* r, const unsigned char* data, size_t n) {
  Rd in;
  rd_init(&in, data, n);
  const uint32_t w = rd_u32(&in), h = rd_u32(&in);
  const float ends_x = rd_f32(&in), ends_y = rd_f32(&in);
  if (in.err || w > STAGE_PICTURE_MOST || h > STAGE_PICTURE_MOST || !picture_begins(r, (int)w, (int)h, ends_x, ends_y)) return 0;
  if (inflateInit2(&r->z, -15) != Z_OK) return 0;
  r->unpacking = 1;
  r->z.next_out = (Bytef*)r->a->px;
  r->z.avail_out = (uInt)((size_t)w * h * 4);
  return 1;
}

static int packed_more(PictureRd* r, const unsigned char* data, size_t n) {
  if (!r->unpacking || r->ended) return 0;
  r->z.next_in = (Bytef*)data;
  r->z.avail_in = (uInt)n;
  const int rc = inflate(&r->z, Z_NO_FLUSH);
  r->ended = rc == Z_STREAM_END;
  return r->ended ? !r->z.avail_out : (rc == Z_OK || rc == Z_BUF_ERROR) && !r->z.avail_in;
}

// What a new pixel covers of the old ones along one side: from which on, and up to where in sixteenths of it each reaches.
typedef struct { uint16_t from, n; uint8_t weight[SHRUNK_MOST]; } Covers;
static Covers* covers_of(int size, int to) {
  Covers* all = (Covers*)calloc((size_t)to, sizeof *all);
  const float step = (float)size / (float)to;
  for (int i = 0; all && i < to; ++i) {
    Covers* c = &all[i];
    const float at = (float)i * step;
    c->from = (uint16_t)at;
    for (int done = 0; done < 16 && c->n < SHRUNK_MOST; ++c->n) {
      const int next = c->from + c->n + 1;
      int upto = next < size && c->n + 1 < SHRUNK_MOST ? (int)(((float)next - at) / step * 16 + 0.5f) : 16;
      if (upto > 16) upto = 16;
      c->weight[c->n] = (uint8_t)(upto - done);
      done = upto;
    }
  }
  return all;
}

// Every new pixel the mean by alpha of what it covers, in the place of the old ones. In whole numbers, and most of them
// without a division, as a megapixel takes the console a second otherwise.
static void scale_down(Otanim* a, float scale) {
  const int w = a->px_w, h = a->px_h;
  int to_w = (int)ceilf((float)w * scale), to_h = (int)ceilf((float)h * scale);
  if (!(scale > 0 && scale < 1) || (to_w >= w && to_h >= h)) return;
  if (to_w * (SHRUNK_MOST - 1) < w) to_w = w / (SHRUNK_MOST - 1) + 1;
  if (to_h * (SHRUNK_MOST - 1) < h) to_h = h / (SHRUNK_MOST - 1) + 1;
  uint32_t* line = (uint32_t*)malloc((size_t)to_w * 4);  // its place may be one that is still read
  Covers *across = covers_of(w, to_w), *down = covers_of(h, to_h);
  if (!line || !across || !down) {
    free(line);
    free(across);
    free(down);
    return;
  }
  for (int y = 0; y < to_h; ++y) {
    const Covers* v = &down[y];
    for (int x = 0; x < to_w; ++x) {
      const Covers* u = &across[x];
      const uint32_t* row = a->px + (size_t)v->from * (size_t)w + u->from;
      const uint32_t alpha = row[0] >> 24;
      uint32_t rb = 0, ag = 0, unlike = 0;
      for (int j = 0; j < v->n; ++j, row += w)
        for (int i = 0; i < u->n; ++i) {
          const uint32_t p = row[i], share = (uint32_t)v->weight[j] * u->weight[i];
          rb += (p & 0xFF00FF) * share;
          ag += (p >> 8 & 0xFF00FF) * share;
          unlike |= (p >> 24) ^ alpha;
        }
      if (!unlike) {
        line[x] = alpha ? ((rb + 0x800080) >> 8 & 0xFF00FF) | ((ag + 0x800080) & 0xFF00FF00) : 0;
        continue;
      }
      uint32_t sum[4] = {0};
      row -= (size_t)v->n * (size_t)w;
      for (int j = 0; j < v->n; ++j, row += w)
        for (int i = 0; i < u->n; ++i) {
          const uint32_t p = row[i], share = (uint32_t)v->weight[j] * u->weight[i] * (p >> 24);
          sum[0] += share * (p & 255);
          sum[1] += share * (p >> 8 & 255);
          sum[2] += share * (p >> 16 & 255);
          sum[3] += share;
        }
      line[x] = 0;
      if (!sum[3]) continue;
      const float over = 1.0f / (float)sum[3];
      for (int c = 0; c < 3; ++c) line[x] |= (uint32_t)((float)sum[c] * over + 0.5f) << (8 * c);
      line[x] |= (sum[3] + 128) >> 8 << 24;
    }
    memcpy(a->px + (size_t)y * (size_t)to_w, line, (size_t)to_w * 4);
  }
  free(line);
  free(across);
  free(down);
  a->tex_w *= (float)to_w / (float)w;
  a->tex_h *= (float)to_h / (float)h;
  a->px_w = to_w;
  a->px_h = to_h;
  uint32_t* fit = (uint32_t*)realloc(a->px, (size_t)to_w * (size_t)to_h * 4);
  if (fit) a->px = fit;
}

// ---------------------------------------------------------------- what scrolls
// A band goes by at 1.5 px a frame of upstream's 1920, 0.75 here: drawn between the pixels, a picture is as sharp as it
// is stored in one frame and blurred in the next, every fourth alike, and its fine lines flicker at 15 Hz. (At 1920
// they are twice as wide.) So what moves sideways is stored without the lines of one pixel that make the difference:
// -1 4 10 4 -1 sixteenths of a pixel and those beside it leaves nothing of them and nearly all of what is wider.
static uint32_t steady_pixel(const uint32_t* from[5]) {
  static const int WEIGHTS[5] = {-1, 4, 10, 4, -1};
  int sum[4] = {0};
  for (int k = 0; k < 5; ++k) {
    const uint32_t p = *from[k];
    const int share = WEIGHTS[k] * (int)(p >> 24);
    for (int c = 0; c < 3; ++c) sum[c] += share * (int)(p >> 8 * c & 255);
    sum[3] += share;
  }
  if (sum[3] <= 0) return 0;
  uint32_t out = 0;
  for (int c = 0; c < 3; ++c) {
    const int v = sum[c] <= 0 ? 0 : (sum[c] + sum[3] / 2) / sum[3];
    out |= (uint32_t)(v > 255 ? 255 : v) << 8 * c;
  }
  const int alpha = (sum[3] + 8) >> 4;
  return out | (uint32_t)(alpha > 255 ? 255 : alpha) << 24;
}

// `n` pixels of a row, whose ends are the part's: beyond them is another. `line` has room for them and four more.
static void steady_row(uint32_t* row, int n, uint32_t* line) {
  memcpy(line + 2, row, (size_t)n * 4);
  line[0] = line[1] = row[0];
  line[n + 2] = line[n + 3] = row[n - 1];
  int x = 0;
#ifdef __ARM_NEON
  for (; x + 4 <= n; x += 4) {
    const uint32_t* at = line + x;
    // Where all are opaque, as most are, or none is.
    uint32_t all = at[0], any = at[0];
    for (int k = 1; k < 8; ++k) all &= at[k], any |= at[k];
    if (!(any >> 24)) continue;
    if (all >> 24 == 255) {
      const uint8x16_t a = vreinterpretq_u8_u32(vld1q_u32(at)), b = vreinterpretq_u8_u32(vld1q_u32(at + 1)), c = vreinterpretq_u8_u32(vld1q_u32(at + 2)),
                       d = vreinterpretq_u8_u32(vld1q_u32(at + 3)), e = vreinterpretq_u8_u32(vld1q_u32(at + 4));
      int16x8_t low = vreinterpretq_s16_u16(vshlq_n_u16(vaddl_u8(vget_low_u8(b), vget_low_u8(d)), 2));
      int16x8_t high = vreinterpretq_s16_u16(vshlq_n_u16(vaddl_u8(vget_high_u8(b), vget_high_u8(d)), 2));
      low = vaddq_s16(low, vreinterpretq_s16_u16(vmull_u8(vget_low_u8(c), vdup_n_u8(10))));
      high = vaddq_s16(high, vreinterpretq_s16_u16(vmull_u8(vget_high_u8(c), vdup_n_u8(10))));
      low = vsubq_s16(low, vreinterpretq_s16_u16(vaddl_u8(vget_low_u8(a), vget_low_u8(e))));
      high = vsubq_s16(high, vreinterpretq_s16_u16(vaddl_u8(vget_high_u8(a), vget_high_u8(e))));
      vst1q_u32(row + x, vreinterpretq_u32_u8(vcombine_u8(vqrshrun_n_s16(low, 4), vqrshrun_n_s16(high, 4))));
      continue;
    }
    for (int k = 0; k < 4; ++k) row[x + k] = steady_pixel((const uint32_t*[5]){at + k, at + k + 1, at + k + 2, at + k + 3, at + k + 4});
  }
#endif
  for (; x < n; ++x) row[x] = steady_pixel((const uint32_t*[5]){line + x, line + x + 1, line + x + 2, line + x + 3, line + x + 4});
}

// Which parts go sideways from a frame to the next one, by a look at up to so many of a clip's frames.
#define STEADY_LOOKS 1024u
static void find_moving(const Otanim* a, uint8_t* moves) {
  for (int k = 0; k < a->nclips; ++k) {
    const OtClip* c = &a->clips[k];
    const uint32_t step = c->frame_count / STEADY_LOOKS + 1;
    for (uint32_t f = 0; f + 1 < c->frame_count; f += step) {
      const unsigned char *here = c->frames[f] + 2, *there = c->frames[f + 1] + 2;
      const unsigned n = get16(c->frames[f]), later = get16(c->frames[f + 1]);
      for (unsigned i = 0; i < n; ++i) {
        const unsigned char* d = here + i * DRAW_BYTES;
        const unsigned part = draw_part(d);
        if ((int)part >= a->nparts || moves[part]) continue;
        const unsigned char* e = i < later && draw_part(there + i * DRAW_BYTES) == part ? there + i * DRAW_BYTES : NULL;
        for (unsigned q = 0; q < later && !e; ++q)
          if (draw_part(there + q * DRAW_BYTES) == part) e = there + q * DRAW_BYTES;
        if (e && get16(d + 7) != get16(e + 7)) moves[part] = 1;
      }
    }
  }
}

static void steady(Otanim* a) {
  typedef struct { int x0, y0, x1, y1; } Place;
  uint8_t* moves = (uint8_t*)calloc((size_t)a->nparts, 1);
  Place* done = (Place*)malloc((size_t)a->nparts * sizeof *done);
  uint32_t* line = (uint32_t*)malloc(((size_t)a->px_w + 4) * 4);
  int n = 0;
  if (moves && done && line) find_moving(a, moves);
  for (int i = 0; moves && done && line && i < a->nparts; ++i) {
    if (!moves[i]) continue;
    const OtPart* p = &a->parts[i];
    const Place at = {(int)fmaxf(0, floorf(p->x0 + 0.01f)), (int)fmaxf(0, floorf(p->y0 + 0.01f)), (int)fminf((float)a->px_w, ceilf(p->x1 - 0.01f)),
                      (int)fminf((float)a->px_h, ceilf(p->y1 - 0.01f))};
    if (at.x1 - at.x0 < 4 || at.y1 <= at.y0) continue;
    // Many parts are the same piece of the picture, which is done once.
    int again = 0;
    for (int k = 0; k < n && !again; ++k) again = at.x0 < done[k].x1 - 1 && at.x1 > done[k].x0 + 1 && at.y0 < done[k].y1 - 1 && at.y1 > done[k].y0 + 1;
    if (again) continue;
    done[n++] = at;
    for (int y = at.y0; y < at.y1; ++y) steady_row(a->px + (size_t)y * (size_t)a->px_w + at.x0, at.x1 - at.x0, line);
  }
  free(moves);
  free(done);
  free(line);
}

static uint32_t get32(const unsigned char* p) { return get16(p) | get16(p + 2) << 16; }

uint32_t otanim_picture_bytes(const char* path, int picture) {
  FILE* f = fopen(path, "rb");
  if (!f) return 0;
  setvbuf(f, NULL, _IOFBF, 512);
  unsigned char tag[8], head[26];
  uint32_t bytes = 0;
  int w, h, ok = fread(tag, 1, 8, f) == 8 && !memcmp(tag, "OTAN", 4);
  while (ok && fread(tag, 1, 8, f) == 8) {
    if (!memcmp(tag, "TEXH", 4)) {
      if (fread(head, 1, 8, f) == 8 && get32(head) <= STAGE_PICTURE_MOST && get32(head + 4) <= STAGE_PICTURE_MOST) bytes = get32(head) * get32(head + 4) * 4;
      break;
    }
    if (!memcmp(tag, "TEXR", 4)) {
      if (fread(head, 1, sizeof head, f) == sizeof head && png_half_size(head, STAGE_PICTURE_MOST, &w, &h)) bytes = (uint32_t)w * (uint32_t)h * (picture == OTANIM_WHOLE ? 4 : 16);
      break;
    }
    ok = fseek(f, (long)get32(tag + 4), SEEK_CUR) == 0;
  }
  fclose(f);
  return bytes;
}

// ---------------------------------------------------------------- the file
typedef struct {
  const char* const* names;  // of the clips that are wanted, NULL for all there are
  int n;
  int keep;      // holds on to the picture's pixels
  int picture;   // OTANIM_WHOLE: to be halved
  int steady;    // OTANIM_STEADY
  float scale;
  size_t room;   // Otanim.room, of a file from the site
} OpenAs;

static Otanim* load(const char* path, const OpenAs* as) {
  FILE* f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "otanim: missing %s\n", path);
    return NULL;
  }
  setvbuf(f, NULL, _IONBF, 0);  // the pieces are large: straight to where they belong
  const int n = as->names ? as->n : OTANIM_MOST_CLIPS;
  Otanim* a = (Otanim*)calloc(1, sizeof(Otanim));
  if (a) a->clips = (OtClip*)calloc((size_t)n, sizeof *a->clips);
  if (!a || !a->clips) { free(a); fclose(f); return NULL; }
  a->vx0 = 0; a->vy0 = 0; a->vx1 = 1; a->vy1 = 1; a->unit = 1;
  a->nclips = as->names ? n : 0;
  const size_t room = as->room;
  a->room = room;
  long first = 0;  // where the first clip's chunk is
  uint32_t first_size = 0;

  // "OTAN", version, premultiplied flag; then chunks of a tag, a length and that many bytes. Of the
  // clips, which can be most of the file, only the start is read of those not asked for.
  unsigned char tag[8];
  unsigned char* chunk = NULL;
  PictureRd picture = {.a = a};
  Rd r;
  rd_init(&r, tag, sizeof tag);
  if (fread(tag, 1, 8, f) != 8 || memcmp(tag, "OTAN", 4) != 0) r.err = 1;
  while (!r.err && fread(tag, 1, 8, f) == 8) {
    const uint32_t count = get32(tag + 4);
    if (count > (room ? 8u : 64u) * 1024u * 1024u) { r.err = 1; break; }
    if (memcmp(tag, "CLIP", 4) == 0) {
      unsigned char head[512];
      int clip = 0;
      if (!first) {
        first = ftell(f);
        first_size = count;
      }
      const size_t have = fread(head, 1, count < sizeof head ? count : sizeof head, f);
      if (!as->names) {
        if ((clip = a->nclips) < n) ++a->nclips;
      } else {
        while (clip < n && (a->clips[clip].frames || !(as->names[clip] ? clip_is(head, have, as->names[clip]) : 1))) ++clip;
      }
      if (clip == n) {
        if (fseek(f, (long)(count - have), SEEK_CUR) != 0) r.err = 1;
        continue;
      }
      if (!parse_clip(&a->clips[clip], head, have, f, count - have, &a->room)) r.err = 1;
      continue;
    }
    if (memcmp(tag, "TEXR", 4) == 0 && as->picture == OTANIM_WHOLE) {
      if (!png_halved(&picture, f, count)) r.err = 1;
      continue;
    }
    chunk = (unsigned char*)malloc(count + 1);
    if (!chunk || fread(chunk, 1, count, f) != count) { r.err = 1; break; }
    if (memcmp(tag, "INFO", 4) == 0) {
      Rd ir;
      rd_init(&ir, chunk, count);
      a->vx0 = rd_f32(&ir);
      a->vy0 = rd_f32(&ir);
      a->vx1 = rd_f32(&ir);
      a->vy1 = rd_f32(&ir);
      a->unit = rd_f32(&ir);
    } else if (memcmp(tag, "TEXH", 4) == 0) {
      if (room || !packed_begins(&picture, chunk, count)) r.err = 1;  // only this game packs one
    } else if (memcmp(tag, "TEXD", 4) == 0) {
      if (!packed_more(&picture, chunk, count)) r.err = 1;
    } else if (memcmp(tag, "TEXR", 4) == 0 && !a->tex && !a->px) {
      if (as->keep) {
        a->px = pictures_decode_within(chunk, (int)count, room ? 1024 : 4096, &a->px_w, &a->px_h);
      } else {
        a->tex = gfx_texture_load_mem(chunk, (int)count);
        if (a->tex) {
          a->px_w = gfx_texture_width(a->tex);
          a->px_h = gfx_texture_height(a->tex);
        }
      }
      a->tex_w = (float)a->px_w;
      a->tex_h = (float)a->px_h;
    } else if (memcmp(tag, "PART", 4) == 0) {
      if ((!a->tex && !a->px) || a->parts || (picture.unpacking && !picture.ended)) r.err = 1;
      if (!r.err && a->px) scale_down(a, as->scale);
      if (!r.err && !parse_parts(a, chunk, count)) r.err = 1;
    }
    free(chunk);
    chunk = NULL;
  }
  free(chunk);
  if (room && !r.err && first && !a->clips[0].frames) {
    unsigned char head[512];
    const size_t have = first_size < sizeof head ? first_size : sizeof head;
    if (fseek(f, first, SEEK_SET) || fread(head, 1, have, f) != have || !parse_clip(&a->clips[0], head, have, f, first_size - have, &a->room)) r.err = 1;
  }
  fclose(f);
  if (picture.unpacking) inflateEnd(&picture.z);
  for (int i = 0; i < (room ? 1 : a->nclips); ++i)
    if (!a->clips[i].frames) r.err = 1;
  if (!(fabsf(a->vx0) < 1e5f && fabsf(a->vy0) < 1e5f && fabsf(a->vx1) < 1e5f && fabsf(a->vy1) < 1e5f && fabsf(a->unit) < 1e3f)) r.err = 1;
  if (r.err || (!a->tex && !a->px) || !a->parts || !a->nclips) {
    fprintf(stderr, "otanim: failed to load %s (clip %s)\n", path, as->names && as->names[0] ? as->names[0] : "");
    otanim_free(a);
    return NULL;
  }
  if (a->px && as->steady) steady(a);
  if (a->px) a->cover = gfx_cover_of(a->px, a->px_w, a->px_h, 1);
  return a;
}

Otanim* otanim_load(const char* dir, const char* name, const char* clip_name) {
  return otanim_load_clips(dir, name, &clip_name, 1);
}

Otanim* otanim_load_clips(const char* dir, const char* name, const char* const* clips, int n) {
  char path[512];
  snprintf(path, sizeof path, "%s/%s.otanim", dir, name);
  return n > 0 && n <= OTANIM_CLIPS ? load(path, &(OpenAs){.names = clips, .n = n, .scale = 1}) : NULL;
}

Otanim* otanim_open(const char* path, const char* const* clips, int n) {
  return n > 0 && n <= OTANIM_CLIPS ? load(path, &(OpenAs){.names = clips, .n = n, .keep = 1, .scale = 1}) : NULL;
}

Otanim* otanim_open_site(const char* path, const char* const* clips, int n, const uint8_t other[3][256]) {
  Otanim* a = n > 0 && n <= OTANIM_CLIPS ? load(path, &(OpenAs){.names = clips, .n = n, .keep = 1, .scale = 1, .room = 4u << 20}) : NULL;
  if (!a) return NULL;
  const size_t count = (size_t)a->px_w * (size_t)a->px_h;
  if (!(a->other_px = (uint32_t*)malloc(count * 4))) {
    otanim_free(a);
    return NULL;
  }
  for (size_t i = 0; i < count; ++i) {
    const uint32_t c = a->px[i];
    a->other_px[i] = OTPV_RGBA(other[0][c & 255], other[1][c >> 8 & 255], other[2][c >> 16 & 255], c >> 24);
  }
  return a;
}

Otanim* otanim_open_all(const char* path, int picture, float scale) {
  return load(path, &(OpenAs){.keep = 1, .picture = picture & ~OTANIM_STEADY, .steady = picture & OTANIM_STEADY, .scale = scale});
}

int otanim_clip_count(const Otanim* a) { return a ? a->nclips : 0; }
const char* otanim_clip_name(const Otanim* a, int clip) { return a->clips[clip].name; }

void otanim_free(Otanim* a) {
  if (!a) return;
  if (a->tex) gfx_texture_free(a->tex);
  free(a->parts);
  for (int i = 0; i < a->nclips; ++i) {
    free(a->clips[i].frames);
    for (OtBlock *b = a->clips[i].blocks, *before; b; b = before) {
      before = b->before;
      free(b);
    }
  }
  free(a->clips);
  free(a->px);
  if (a->other) gfx_texture_free(a->other);
  free(a->other_px);
  gfx_cover_free(a->cover);
  free(a);
}

int otanim_fits(const Otanim* a, float w, float h) {
  return fabsf(a->vx0) < 0.01f && fabsf(a->vy0) < 0.01f && fabsf(a->vx1 - w) < 0.01f && fabsf(a->vy1 - h) < 0.01f;
}

// Otanim.MarkOpaqueColumns, for every `step` units of the view both ways: w x h of them.
static void look_through(const Otanim* a, int clip, int frame, float step, uint8_t* cover, int w, int h) {
  const OtClip* c = &a->clips[clip];
  memset(cover, 0, (size_t)w * (size_t)h);
  if (!a->px || frame < 0 || frame >= (int)c->frame_count) return;
  const unsigned char* draws = c->frames[frame];
  const int tw = a->px_w, th = a->px_h;
  for (unsigned i = 0, n = get16(draws); i < n; ++i) {
    const unsigned char* d = draws + 2 + i * DRAW_BYTES;
    if ((int)draw_part(d) >= a->nparts || a->parts[draw_part(d)].blend || !draw_alpha(d)) continue;
    const OtPart* p = &a->parts[draw_part(d)];
    int16_t at[8];
    draw_at(d, at);
    for (int half = 0; half < 2; ++half) {
      const int k[3] = {0, 1 + half, 2 + half};
      float x[3], y[3];
      for (int j = 0; j < 3; ++j) {
        x[j] = ((float)at[2 * k[j]] * a->unit - a->vx0) / step;
        y[j] = (a->vy1 - (float)at[2 * k[j] + 1] * a->unit) / step;
      }
      const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
      if (fabsf(area) < 1e-6f) continue;
      const int x0 = (int)fmaxf(0, floorf(fminf(x[0], fminf(x[1], x[2])))), x1 = (int)fminf((float)w - 1, floorf(fmaxf(x[0], fmaxf(x[1], x[2]))));
      const int y0 = (int)fmaxf(0, floorf(fminf(y[0], fminf(y[1], y[2])))), y1 = (int)fminf((float)h - 1, floorf(fmaxf(y[0], fmaxf(y[1], y[2]))));
      for (int row = y0; row <= y1; ++row)
        for (int column = x0; column <= x1; ++column) {
          const float px = (float)column + 0.5f, py = (float)row + 0.5f;
          const float b = ((px - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (py - y[0])) / area;
          const float g = ((x[1] - x[0]) * (py - y[0]) - (px - x[0]) * (y[1] - y[0])) / area;
          if (b < 0 || g < 0 || b + g > 1) continue;
          int u = (int)(p->u[k[0]] * (1 - b - g) + p->u[k[1]] * b + p->u[k[2]] * g);
          int v = (int)(p->v[k[0]] * (1 - b - g) + p->v[k[1]] * b + p->v[k[2]] * g);
          u = u < 0 ? 0 : u >= tw ? tw - 1 : u;
          v = v < 0 ? 0 : v >= th ? th - 1 : v;
          const unsigned alpha = (a->px[v * tw + u] >> 24) * draw_alpha(d);
          const uint8_t value = (uint8_t)((alpha + 254) / 255);
          uint8_t* to = &cover[row * w + column];
          if (value > *to) *to = value;
        }
    }
  }
}

void otanim_cover(const Otanim* a, int clip, int frame, uint8_t* cover, int w, int h) { look_through(a, clip, frame, 1, cover, w, h); }

#define LOOK_STEP 6.0f
#define LOOK_FRAMES 8
int otanim_hides(const Otanim* a, int clip) {
  const int w = (int)((a->vx1 - a->vx0) / LOOK_STEP), h = (int)((a->vy1 - a->vy0) / LOOK_STEP);
  if (!a->px || w < 1 || h < 1 || w > 1024 || h > 1024) return 0;
  const uint32_t frames = a->clips[clip].frame_count;
  uint8_t* cover = (uint8_t*)malloc((size_t)w * (size_t)h);
  int hides = cover != NULL;
  for (uint32_t k = 0; k < LOOK_FRAMES && hides; ++k) {
    look_through(a, clip, (int)((uint64_t)(frames - 1) * k / (LOOK_FRAMES - 1)), LOOK_STEP, cover, w, h);
    hides = !memchr(cover, 0, (size_t)w * (size_t)h);
    for (int i = 0; i < w * h && hides; ++i) hides = cover[i] >= 250;
  }
  free(cover);
  return hides;
}

void otanim_make_ahead(Otanim* a) {
  if (!a || !a->px || !(a->tex = gfx_texture_ahead(a->px, a->px_w, a->px_h))) return;
  gfx_texture_cover(a->tex, a->cover);
  a->cover = NULL;
  free(a->px);
  a->px = NULL;
}

int otanim_make_texture(Otanim* a) {
  if (!a->tex) {
    a->tex = a->px ? gfx_texture_create(a->px, a->px_w, a->px_h) : NULL;
    if (a->tex) gfx_texture_cover(a->tex, a->cover);
    else gfx_cover_free(a->cover);
    a->cover = NULL;
    free(a->px);
    a->px = NULL;
  }
  return a->tex != NULL;
}

void otanim_draw_other(Otanim* a, int clip, double seconds, float area_x, float area_y, float area_w, float area_h, float alpha) {
  if (!a->other && a->other_px) {
    a->other = gfx_texture_create(a->other_px, a->px_w, a->px_h);
    free(a->other_px);
    a->other_px = NULL;
  }
  if (!a->other || !otanim_make_texture(a)) return;
  GfxTexture* const first = a->tex;
  a->tex = a->other;
  otanim_draw_clip(a, clip, seconds, area_x, area_y, area_w, area_h, alpha, 1.0f, NULL, 0);
  a->tex = first;
}

uint32_t otanim_texture_bytes(const Otanim* a) { return (uint32_t)a->px_w * (uint32_t)a->px_h * 4 * (a->other || a->other_px ? 2 : 1); }

void otanim_view(const Otanim* a, float* w, float* h) {
  *w = a->vx1 - a->vx0;
  *h = a->vy1 - a->vy0;
}

int otanim_clip_loop(const Otanim* a, int clip) {
  const OtClip* c = &a->clips[clip];
  return !c->loops ? -1 : c->loop_from < c->frame_count ? (int)c->loop_from : 0;
}

float otanim_fps(const Otanim* a) { return a ? a->clips[0].fps : 0.0f; }
int otanim_frame_count(const Otanim* a) { return a ? (int)a->clips[0].frame_count : 0; }
int otanim_clip_frames(const Otanim* a, int clip) { return (int)a->clips[clip].frame_count; }
float otanim_clip_fps(const Otanim* a, int clip) { return a->clips[clip].fps; }

// What of a four-cornered part is within the rectangle x0, y0, x1, y1 (Sutherland and Hodgman's way).
static void draw_cut(const GfxTexture* tex, const float xy[8], const float uv[8], const float cut[4], uint32_t tint) {
  float from[10][4], to[10][4];
  int n = 4;
  for (int k = 0; k < 4; ++k) {
    from[k][0] = xy[2 * k];
    from[k][1] = xy[2 * k + 1];
    from[k][2] = uv[2 * k];
    from[k][3] = uv[2 * k + 1];
  }
  for (int side = 0; side < 4 && n; ++side) {
    const int axis = side & 1;
    const float sign = side < 2 ? 1.0f : -1.0f;
    int m = 0;
    for (int k = 0; k < n; ++k) {
      const float *a = from[k], *b = from[(k + 1) % n];
      const float da = (a[axis] - cut[side]) * sign, db = (b[axis] - cut[side]) * sign;
      if (da >= 0) memcpy(to[m++], a, sizeof to[0]);
      if ((da >= 0) != (db >= 0)) {
        const float t = da / (da - db);
        for (int j = 0; j < 4; ++j) to[m][j] = a[j] + (b[j] - a[j]) * t;
        ++m;
      }
    }
    n = m;
    memcpy(from, to, sizeof from);
  }
  float txy[48], tuv[48];
  int t = 0;
  for (int k = 1; k + 1 < n; ++k)
    for (int j = 0; j < 3; ++j, ++t) {
      const float* p = from[j == 0 ? 0 : k + j - 1];
      txy[2 * t] = p[0];
      txy[2 * t + 1] = p[1];
      tuv[2 * t] = p[2];
      tuv[2 * t + 1] = p[3];
    }
  if (t) gfx_texture_draw_tris(tex, txy, tuv, t, tint);
}

void otanim_draw(Otanim* a, double seconds, float area_x, float area_y, float area_w,
                 float area_h, float alpha, float shade) {
  otanim_draw_clip(a, 0, seconds, area_x, area_y, area_w, area_h, alpha, shade, NULL, 0);
}

void otanim_draw_clip(Otanim* a, int clip, double seconds, float area_x, float area_y, float area_w,
                      float area_h, float alpha, float shade, const float (*cuts)[4], int ncuts) {
  if (!a || alpha <= 0.0f || !otanim_make_texture(a)) return;
  OtClip* c = &a->clips[clip];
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
  const uint32_t grey = (uint32_t)(shade * 255.0f + 0.5f);
  const float sx = area_w / vw, sy = area_h / vh;
  const unsigned char* draws = c->frames[frame];
  const unsigned char* later = next >= 0 && toward > 0.0f ? c->frames[next] : NULL;
  const unsigned count = get16(draws), later_count = later ? get16(later) : 0;
  for (unsigned i = 0; i < count; ++i) {
    const unsigned char* d = draws + 2 + i * DRAW_BYTES;
    if ((int)draw_part(d) >= a->nparts) continue;
    const OtPart* p = &a->parts[draw_part(d)];
    float corners[8];
    float da = (float)draw_alpha(d);
    int16_t here[8], there[8];
    draw_at(d, here);
    const unsigned char* match = NULL;
    // Usually it has the same place in the next frame.
    if (i < later_count && draw_part(later + 2 + i * DRAW_BYTES) == draw_part(d)) match = later + 2 + i * DRAW_BYTES;
    for (unsigned q = 0; q < later_count && !match; ++q)
      if (draw_part(later + 2 + q * DRAW_BYTES) == draw_part(d)) match = later + 2 + q * DRAW_BYTES;
    if (match) draw_at(match, there);
    for (int k = 0; k < 8; ++k) {
      float v = (float)here[k];
      if (match) v += ((float)there[k] - v) * toward;
      corners[k] = v * a->unit;
    }
    if (match) da += ((float)draw_alpha(match) - da) * toward;
    uint32_t tint[3] = {grey, grey, grey};
    if ((d[3] & d[4] & d[5]) != 255 || (match && (match[3] & match[4] & match[5]) != 255))  // rare
      for (int k = 0; k < 3; ++k) {
        const float from = (float)d[3 + k], to = match ? (float)match[3 + k] : from;
        tint[k] = (uint32_t)(from + (to - from) * toward) * grey / 255;
      }
    const float op = (da / 255.0f) * alpha;
    if (op <= 0.0f) continue;
    uint32_t opa = (uint32_t)(op * 255.0f);
    if (opa > 255) opa = 255;

    if (p->blend) gfx_set_blend((int)p->blend);
    // In the next frame as well: one that begins to turn is not the box around it on the way there.
    if (is_upright(here, p) && (!match || is_upright(there, p)) && !cuts && sx > 0) {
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
        // Not gfx_texture_draw_uv, which moves what is half a pixel off: these move by less in a frame.
        const GfxPiece piece = {p->x0, p->y0, p->x1 - p->x0, p->y1 - p->y0, left, top, right - left, bottom - top};
        gfx_texture_draw_pieces(a->tex, &piece, 1, OTPV_RGBA(tint[0], tint[1], tint[2], opa));
      }
    } else {
      float xy[8], uv[8];
      for (int k = 0; k < 4; ++k) {
        xy[2 * k] = area_x + (corners[2 * k] - a->vx0) * sx;
        xy[2 * k + 1] = area_y + (a->vy1 - corners[2 * k + 1]) * sy;
        uv[2 * k] = p->u[k];
        uv[2 * k + 1] = p->v[k];
      }
      if (!cuts) gfx_texture_draw_quad(a->tex, xy, uv, OTPV_RGBA(tint[0], tint[1], tint[2], opa));
      for (int k = 0; k < ncuts; ++k) draw_cut(a->tex, xy, uv, cuts[k], OTPV_RGBA(tint[0], tint[1], tint[2], opa));
    }
    if (p->blend) gfx_set_blend(GFX_BLEND_ALPHA);
  }
}
