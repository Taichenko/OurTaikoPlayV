#include "png_half.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define SIDE_MOST 16384  // as far as upstream's textures go
#define OVERS (4 * 255 + 1)

struct PngHalf {
  PngHalfSink sink;
  int most;
  // The file: its signature, then chunks of a length, a tag, that many bytes and a sum of 4.
  uint8_t head[13];
  int have;  // of `head`
  enum { AT_SIGNATURE, AT_CHUNK, AT_HEADER, AT_DATA, AT_REST, AT_SUM } at;
  uint32_t left;  // of the chunk
  int failed, ended;
  // The picture.
  int w, h, channels, by;
  z_stream z;
  int inflating;
  uint8_t *line, *before;  // a filter's number, then the row
  size_t line_bytes, line_have;
  int row;                 // of the picture's, those that are through
  int to_w, to_h;
  uint32_t* sums;          // of the rows that make one: alpha, then the colours by alpha
  uint32_t* out;
  float over[OVERS];       // 1 / n
};

static uint32_t big32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static int divided_by(int w, int h, int most) {
  int by = 2;
  while ((w + by - 1) / by > most || (h + by - 1) / by > most) ++by;
  return by;
}

int png_half_size(const uint8_t head[26], int most, int* w, int* h) {
  if (memcmp(head, "\x89PNG\r\n\x1a\n", 8) != 0 || memcmp(head + 12, "IHDR", 4) != 0) return 0;
  const uint32_t from_w = big32(head + 16), from_h = big32(head + 20);
  if (!from_w || !from_h || from_w > SIDE_MOST || from_h > SIDE_MOST) return 0;
  const int by = divided_by((int)from_w, (int)from_h, most);
  *w = ((int)from_w + by - 1) / by;
  *h = ((int)from_h + by - 1) / by;
  return 1;
}

PngHalf* png_half_new(int most, const PngHalfSink* sink) {
  PngHalf* p = (PngHalf*)calloc(1, sizeof *p);
  if (!p) return NULL;
  p->sink = *sink;
  p->most = most;
  for (int i = 1; i < OVERS; ++i) p->over[i] = 1.0f / (float)i;
  return p;
}

void png_half_free(PngHalf* p) {
  if (!p) return;
  if (p->inflating) inflateEnd(&p->z);
  free(p->line);
  free(p->before);
  free(p->sums);
  free(p->out);
  free(p);
}

int png_half_whole(const PngHalf* p) { return !p->failed && p->h > 0 && p->row == p->h; }

static int begin(PngHalf* p) {
  const uint32_t w = big32(p->head), h = big32(p->head + 4);
  const int kind = p->head[9];
  p->channels = kind == 0 ? 1 : kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 0;
  if (!w || !h || w > SIDE_MOST || h > SIDE_MOST || p->head[8] != 8 || !p->channels || p->head[10] || p->head[11] || p->head[12] || p->w) return 0;
  p->w = (int)w;
  p->h = (int)h;
  p->by = divided_by(p->w, p->h, p->most);
  p->to_w = (p->w + p->by - 1) / p->by;
  p->to_h = (p->h + p->by - 1) / p->by;
  p->line_bytes = 1 + (size_t)p->w * (size_t)p->channels;
  p->line = (uint8_t*)calloc(1, p->line_bytes);
  p->before = (uint8_t*)calloc(1, p->line_bytes);
  p->sums = (uint32_t*)calloc((size_t)p->to_w * 4, sizeof *p->sums);
  p->out = (uint32_t*)malloc((size_t)p->to_w * sizeof *p->out);
  if (!p->line || !p->before || !p->sums || !p->out || inflateInit(&p->z) != Z_OK) return 0;
  p->inflating = 1;
  return p->sink.begin(p->sink.user, p->to_w, p->to_h, (float)p->w / (float)p->by, (float)p->h / (float)p->by);
}

static int paeth(int a, int b, int c) {
  const int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static inline __attribute__((always_inline)) int unfilter_by(PngHalf* p, const size_t step) {
  uint8_t* to = p->line + 1;
  const uint8_t* up = p->before + 1;
  const size_t n = p->line_bytes - 1;
  switch (p->line[0]) {
    case 0: break;
    case 1: for (size_t i = step; i < n; ++i) to[i] = (uint8_t)(to[i] + to[i - step]); break;
    case 2: for (size_t i = 0; i < n; ++i) to[i] = (uint8_t)(to[i] + up[i]); break;
    case 3:
      for (size_t i = 0; i < step && i < n; ++i) to[i] = (uint8_t)(to[i] + up[i] / 2);
      for (size_t i = step; i < n; ++i) to[i] = (uint8_t)(to[i] + (to[i - step] + up[i]) / 2);
      break;
    case 4:
      for (size_t i = 0; i < step && i < n; ++i) to[i] = (uint8_t)(to[i] + up[i]);
      for (size_t i = step; i < n; ++i) to[i] = (uint8_t)(to[i] + paeth(to[i - step], up[i], up[i - step]));
      break;
    default: return 0;
  }
  return 1;
}

// Nearly every picture has four channels, which the compiler does better by when it knows.
static int unfilter(PngHalf* p) { return p->channels == 4 ? unfilter_by(p, 4) : unfilter_by(p, (size_t)p->channels); }

// Adds the row to the sums, and once there are as many as make one hands that out: the mean by alpha.
static int take_line(PngHalf* p) {
  if (p->row >= p->h || !unfilter(p)) return 0;
  const uint8_t* from = p->line + 1;
  const int colour = p->channels > 2, has_alpha = !(p->channels & 1);
  uint32_t* sum = p->sums;
  int x = 0;
  if (p->channels == 4 && p->by == 2)
    for (; x + 1 < p->w; x += 2, from += 8, sum += 4) {
      const uint32_t a = from[3], b = from[7];
      if (!(a | b)) continue;
      sum[0] += a + b;
      sum[1] += a * from[0] + b * from[4];
      sum[2] += a * from[1] + b * from[5];
      sum[3] += a * from[2] + b * from[6];
    }
  for (int k = 0; x < p->w; ++x, from += p->channels) {
    const uint32_t alpha = has_alpha ? from[p->channels - 1] : 255;
    if (alpha) {
      sum[0] += alpha;
      sum[1] += alpha * from[0];
      sum[2] += alpha * from[colour ? 1 : 0];
      sum[3] += alpha * from[colour ? 2 : 0];
    }
    if (++k == p->by) k = 0, sum += 4;
  }
  uint8_t* was = p->before;
  p->before = p->line;
  p->line = was;
  if (++p->row % p->by && p->row < p->h) return 1;
  const int rows = (p->row - 1) % p->by + 1;
  for (x = 0; x < p->to_w; ++x) {
    const uint32_t* s = p->sums + 4 * x;
    const uint32_t alpha = s[0];
    if (!alpha) {
      p->out[x] = 0;
      continue;
    }
    // The console divides whole numbers in software.
    const float over = alpha < OVERS ? p->over[alpha] : 1.0f / (float)alpha;
    const uint32_t of = (uint32_t)(rows * (x + 1 < p->to_w ? p->by : p->w - x * p->by));
    p->out[x] = (uint32_t)((float)s[1] * over + 0.5f) | (uint32_t)((float)s[2] * over + 0.5f) << 8 | (uint32_t)((float)s[3] * over + 0.5f) << 16 |
                (of == 4 ? (alpha + 2) >> 2 : (alpha + of / 2) / of) << 24;
  }
  memset(p->sums, 0, (size_t)p->to_w * 4 * sizeof *p->sums);
  return p->sink.row(p->sink.user, p->out);
}

static int take_data(PngHalf* p, const uint8_t* data, size_t n) {
  p->z.next_in = (Bytef*)data;
  p->z.avail_in = (uInt)n;
  while (!p->ended && (p->z.avail_in || p->line_have == p->line_bytes)) {
    if (p->line_have == p->line_bytes) {
      if (!take_line(p)) return 0;
      p->line_have = 0;
    }
    p->z.next_out = p->line + p->line_have;
    p->z.avail_out = (uInt)(p->line_bytes - p->line_have);
    const int rc = inflate(&p->z, Z_NO_FLUSH);
    p->line_have = p->line_bytes - p->z.avail_out;
    if (rc == Z_STREAM_END) p->ended = 1;
    else if (rc != Z_OK && rc != Z_BUF_ERROR) return 0;
  }
  if (p->ended && p->line_have == p->line_bytes) {
    p->line_have = 0;
    return p->row >= p->h || take_line(p);
  }
  return 1;
}

int png_half_feed(PngHalf* p, const void* data, size_t n) {
  const uint8_t* from = (const uint8_t*)data;
  while (n && !p->failed) {
    const int want = p->at == AT_SIGNATURE || p->at == AT_CHUNK ? 8 : p->at == AT_HEADER ? 13 : p->at == AT_SUM ? 4 : 0;
    if (want) {
      size_t some = (size_t)(want - p->have);
      if (some > n) some = n;
      memcpy(p->head + p->have, from, some);
      from += some;
      n -= some;
      p->have += (int)some;
      if (p->have < want) break;
      p->have = 0;
      if (p->at == AT_SIGNATURE) {
        if (memcmp(p->head, "\x89PNG\r\n\x1a\n", 8) != 0) p->failed = 1;
        p->at = AT_CHUNK;
      } else if (p->at == AT_CHUNK) {
        p->left = big32(p->head);
        const int header = !memcmp(p->head + 4, "IHDR", 4), pixels = !memcmp(p->head + 4, "IDAT", 4);
        if (header != (p->w == 0) || (header && p->left != 13)) p->failed = 1;  // it is the first and the only one
        p->at = header ? AT_HEADER : !p->left ? AT_SUM : pixels ? AT_DATA : AT_REST;
      } else if (p->at == AT_HEADER) {
        if (!begin(p)) p->failed = 1;
        p->at = AT_SUM;
      } else {
        p->at = AT_CHUNK;
      }
      continue;
    }
    const size_t some = p->left < n ? p->left : n;
    if (p->at == AT_DATA && !take_data(p, from, some)) p->failed = 1;
    from += some;
    n -= some;
    p->left -= (uint32_t)some;
    if (!p->left) p->at = AT_SUM;
  }
  return !p->failed;
}
