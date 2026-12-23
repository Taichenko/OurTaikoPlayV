#include "webp.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "webp_tables.h"

namespace {

using namespace webp_tables;

uint32_t le(const unsigned char* p, int bytes) {
  uint32_t v = 0;
  for (int i = 0; i < bytes; ++i) v |= (uint32_t)p[i] << (8 * i);
  return v;
}

int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
uint8_t byte_of(int v) { return (uint8_t)clamp(v, 0, 255); }

// ---------------------------------------------------------------- VP8 (RFC 6386), key frames alone

class BoolReader {
 public:
  BoolReader() = default;
  BoolReader(const unsigned char* data, size_t size) : at_(data), end_(data + size) {}

  int get(int prob) {
    if (bits_ < 0) fill();
    const uint32_t split = 1 + (((range_ - 1) * (uint32_t)prob) >> 8);
    const uint64_t big = (uint64_t)split << bits_;
    int bit = 0;
    if (value_ >= big) {
      value_ -= big;
      range_ -= split;
      bit = 1;
    } else {
      range_ = split;
    }
    const int shift = __builtin_clz(range_) - 24;
    range_ <<= shift;
    bits_ -= shift;
    return bit;
  }
  uint32_t bits(int n) {
    uint32_t v = 0;
    while (n--) v = v << 1 | (uint32_t)get(128);
    return v;
  }
  int with_sign(int n) {
    const int v = (int)bits(n);
    return get(128) ? -v : v;
  }
  int maybe(int n) { return get(128) ? with_sign(n) : 0; }

 private:
  // value_ holds the window's eight bits and `bits_` more under them.
  void fill() {
    while (bits_ < 32) {
      value_ = value_ << 8 | (at_ < end_ ? *at_++ : 0);  // past the end there are zeros
      bits_ += 8;
    }
  }
  const unsigned char *at_ = nullptr, *end_ = nullptr;
  uint64_t value_ = 0;
  uint32_t range_ = 255;
  int bits_ = -8;
};

enum { B_DC, B_TM, B_VE, B_HE, B_RD, B_VR, B_LD, B_VL, B_HD, B_HU };

const uint8_t ZIGZAG[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
const uint8_t BANDS[17] = {0, 1, 2, 3, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 7, 0};

struct Quant { int y1[2], y2[2], uv[2]; };

struct Block {  // what the loop filter needs of a macroblock
  uint8_t level, inner_level, high_edge, inner;
};

class Vp8 {
 public:
  bool decode(const unsigned char* data, size_t size, int limit, Picture* out);

 private:
  typedef uint8_t Probs[3][11];

  int tokens(BoolReader& in, const Probs* bands, int context, const int quant[2], int n, int16_t* out);
  bool residuals(BoolReader& in, int mx, bool split, const Quant& q, int16_t* coefs);
  void predict_block(uint8_t* at, int stride, int mode, const uint8_t* above_right);
  void predict_square(uint8_t* at, int stride, int size, int mode, int mx, int my);
  void add(const int16_t* in, uint8_t* at, int stride);
  void filter(int type);
  void show(Picture* out) const;

  int w_ = 0, h_ = 0, mw_ = 0, mh_ = 0, ys_ = 0, cs_ = 0;
  // The planes, each with a row above and a column to the left of the picture's; four more to the right.
  std::vector<uint8_t> plane_[3];
  uint8_t* origin_[3] = {};
  uint8_t probs_[4][8][3][11];
  std::vector<uint8_t> above_modes_, above_nz_;  // 4 a macroblock; 9 (y 4, u 2, v 2, y2)
  uint8_t left_modes_[4], left_nz_[9];
  std::vector<Block> blocks_;
};

int large_value(BoolReader& in, const uint8_t* p) {
  static const uint8_t EXTRA[4][12] = {{173, 148, 140, 0}, {176, 155, 140, 135, 0}, {180, 157, 141, 134, 130, 0},
                                       {254, 254, 243, 230, 196, 177, 153, 140, 133, 130, 129, 0}};
  if (!in.get(p[3])) return !in.get(p[4]) ? 2 : 3 + in.get(p[5]);
  if (!in.get(p[6])) {
    if (!in.get(p[7])) return 5 + in.get(159);
    const int high = in.get(165);
    return 7 + 2 * high + in.get(145);
  }
  const int high = in.get(p[8]), category = 2 * high + in.get(p[9 + high]);
  int v = 0;
  for (const uint8_t* e = EXTRA[category]; *e; ++e) v += v + in.get(*e);
  return v + 3 + (8 << category);
}

// Returns where the block's coefficients ended.
int Vp8::tokens(BoolReader& in, const Probs* bands, int context, const int quant[2], int n, int16_t* out) {
  const uint8_t* p = bands[BANDS[n]][context];
  for (; n < 16; ++n) {
    if (!in.get(p[0])) return n;
    while (!in.get(p[1])) {
      p = bands[BANDS[++n]][0];
      if (n == 16) return 16;
    }
    int v;
    if (!in.get(p[2])) {
      v = 1;
      p = bands[BANDS[n + 1]][1];
    } else {
      v = large_value(in, p);
      p = bands[BANDS[n + 1]][2];
    }
    out[ZIGZAG[n]] = (int16_t)((in.get(128) ? -v : v) * quant[n > 0]);
  }
  return 16;
}

// The macroblock's 24 blocks, y's DCs in their places; false when there is nothing in any.
bool Vp8::residuals(BoolReader& in, int mx, bool split, const Quant& q, int16_t* coefs) {
  uint8_t *above = &above_nz_[(size_t)mx * 9], *left = left_nz_;
  bool any = false;
  int first = 0, type = 3;
  if (!split) {
    int16_t dc[16] = {0}, t[16];
    above[8] = left[8] = tokens(in, probs_[1], above[8] + left[8], q.y2, 0, dc) > 0;
    for (int i = 0; i < 4; ++i) {
      const int a0 = dc[i] + dc[12 + i], a1 = dc[4 + i] + dc[8 + i], a2 = dc[4 + i] - dc[8 + i], a3 = dc[i] - dc[12 + i];
      t[i] = (int16_t)(a0 + a1);
      t[8 + i] = (int16_t)(a0 - a1);
      t[4 + i] = (int16_t)(a3 + a2);
      t[12 + i] = (int16_t)(a3 - a2);
    }
    for (int i = 0; i < 4; ++i) {
      const int16_t* r = t + 4 * i;
      const int a0 = r[0] + 3 + r[3], a1 = r[1] + r[2], a2 = r[1] - r[2], a3 = r[0] + 3 - r[3];
      coefs[64 * i] = (int16_t)((a0 + a1) >> 3);
      coefs[64 * i + 16] = (int16_t)((a3 + a2) >> 3);
      coefs[64 * i + 32] = (int16_t)((a0 - a1) >> 3);
      coefs[64 * i + 48] = (int16_t)((a3 - a2) >> 3);
    }
    first = 1;
    type = 0;
  }
  auto block = [&](int kind, uint8_t& a, uint8_t& l, const int quant[2], int from, int16_t* out) {
    const int end = tokens(in, probs_[kind], a + l, quant, from, out);
    a = l = end > from;
    any = any || end > 1 || out[0];
  };
  for (int i = 0; i < 16; ++i) block(type, above[i & 3], left[i >> 2], q.y1, first, coefs + 16 * i);
  for (int c = 0; c < 2; ++c)
    for (int i = 0; i < 4; ++i)
      block(2, above[4 + 2 * c + (i & 1)], left[4 + 2 * c + (i >> 1)], q.uv, 0, coefs + 16 * (16 + 4 * c + i));
  return any;
}

void Vp8::add(const int16_t* in, uint8_t* at, int stride) {
  auto by1 = [](int v) { return (int)(((int64_t)v * 20091) >> 16) + v; };
  auto by2 = [](int v) { return (int)(((int64_t)v * 35468) >> 16); };
  int t[16];
  for (int i = 0; i < 4; ++i) {
    const int a = in[i] + in[8 + i], b = in[i] - in[8 + i];
    const int c = by2(in[4 + i]) - by1(in[12 + i]), d = by1(in[4 + i]) + by2(in[12 + i]);
    t[4 * i] = a + d;
    t[4 * i + 1] = b + c;
    t[4 * i + 2] = b - c;
    t[4 * i + 3] = a - d;
  }
  for (int y = 0; y < 4; ++y, at += stride) {
    const int a = t[y] + 4 + t[8 + y], b = t[y] + 4 - t[8 + y];
    const int c = by2(t[4 + y]) - by1(t[12 + y]), d = by1(t[4 + y]) + by2(t[12 + y]);
    at[0] = byte_of(at[0] + ((a + d) >> 3));
    at[1] = byte_of(at[1] + ((b + c) >> 3));
    at[2] = byte_of(at[2] + ((b - c) >> 3));
    at[3] = byte_of(at[3] + ((a - d) >> 3));
  }
}

void true_motion(uint8_t* at, int stride, int size) {
  const uint8_t* top = at - stride;
  for (int y = 0; y < size; ++y, at += stride)
    for (int x = 0; x < size; ++x) at[x] = byte_of(at[-1] + top[x] - top[-1]);
}

void Vp8::predict_block(uint8_t* at, int s, int mode, const uint8_t* above_right) {
  uint8_t e[13];  // the edge from the lowest on the left, L K J I, over the corner X to A..H
  for (int i = 0; i < 4; ++i) e[i] = at[(3 - i) * s - 1];
  for (int i = 0; i < 5; ++i) e[4 + i] = at[-s - 1 + i];
  memcpy(e + 9, above_right, 4);
  const uint8_t *x = e + 4, *top = e + 5;
  auto two = [](int a, int b) { return (uint8_t)((a + b + 1) >> 1); };
  auto three = [](int a, int b, int c) { return (uint8_t)((a + 2 * b + c + 2) >> 2); };
  auto around = [&](int i) { return three(x[i - 1], x[i], x[i + 1]); };  // about the i-th from the corner
  auto between = [&](int i) { return two(x[i], x[i + 1]); };
  switch (mode) {
    case B_DC: {
      int sum = 4;
      for (int i = 0; i < 4; ++i) sum += top[i] + e[i];
      for (int y = 0; y < 4; ++y) memset(at + y * s, sum >> 3, 4);
      break;
    }
    case B_TM: true_motion(at, s, 4); break;
    case B_VE:
      for (int y = 0; y < 4; ++y)
        for (int i = 0; i < 4; ++i) at[y * s + i] = around(i + 1);
      break;
    case B_HE:
      for (int y = 0; y < 4; ++y) memset(at + y * s, y < 3 ? around(-1 - y) : three(e[1], e[0], e[0]), 4);
      break;
    case B_RD:
      for (int y = 0; y < 4; ++y)
        for (int i = 0; i < 4; ++i) at[y * s + i] = around(i - y);
      break;
    case B_LD:
      for (int y = 0; y < 4; ++y)
        for (int i = 0; i < 4; ++i) at[y * s + i] = i + y < 6 ? around(i + y + 2) : three(top[6], top[7], top[7]);
      break;
    case B_VR:
      for (int i = 0; i < 4; ++i) at[i] = between(i);
      for (int i = 0; i < 4; ++i) at[s + i] = around(i);
      for (int y = 2; y < 4; ++y) {
        at[y * s] = around(1 - y);
        memcpy(at + y * s + 1, at + (y - 2) * s, 3);
      }
      break;
    case B_VL:
      for (int i = 0; i < 4; ++i) {
        at[i] = between(i + 1);
        at[s + i] = around(i + 2);
        if (i < 3) at[2 * s + i] = between(i + 2);
        if (i < 3) at[3 * s + i] = around(i + 3);
      }
      at[2 * s + 3] = around(6);
      at[3 * s + 3] = around(7);
      break;
    case B_HD:
      for (int y = 0; y < 4; ++y) {
        at[y * s] = two(x[-y - 1], x[-y]);
        at[y * s + 1] = around(-y);
      }
      at[2] = around(1);
      at[3] = around(2);
      for (int y = 1; y < 4; ++y) memcpy(at + y * s + 2, at + (y - 1) * s, 2);
      break;
    default: {  // B_HU
      const int i = e[3], j = e[2], k = e[1], l = e[0];
      const uint8_t up[10] = {two(i, j), three(i, j, k), two(j, k), three(j, k, l), two(k, l), three(k, l, l),
                              (uint8_t)l, (uint8_t)l, (uint8_t)l, (uint8_t)l};
      for (int y = 0; y < 4; ++y) memcpy(at + y * s, up + 2 * y, 4);
      break;
    }
  }
}

void Vp8::predict_square(uint8_t* at, int stride, int size, int mode, int mx, int my) {
  if (mode == B_TM) return true_motion(at, stride, size);
  if (mode == B_VE) {
    for (int y = 0; y < size; ++y) memcpy(at + y * stride, at - stride, (size_t)size);
  } else if (mode == B_HE) {
    for (int y = 0; y < size; ++y) memset(at + y * stride, at[y * stride - 1], (size_t)size);
  } else {
    int sum = 0, n = 0;
    if (my) for (int i = 0; i < size; ++i, ++n) sum += at[i - stride];
    if (mx) for (int i = 0; i < size; ++i, ++n) sum += at[i * stride - 1];
    const int dc = n ? (sum + n / 2) / n : 128;
    for (int y = 0; y < size; ++y) memset(at + y * stride, dc, (size_t)size);
  }
}

// ---- the loop filter: `d` steps across the edge, `along` along it

int signed8(int v) { return clamp(v, -128, 127); }

void filter2(uint8_t* p, int d) {
  const int a = 3 * (p[0] - p[-d]) + signed8(p[-2 * d] - p[d]);
  p[-d] = byte_of(p[-d] + clamp((a + 3) >> 3, -16, 15));
  p[0] = byte_of(p[0] - clamp((a + 4) >> 3, -16, 15));
}

bool over(const uint8_t* p, int d, int limit) { return 4 * abs(p[-d] - p[0]) + abs(p[-2 * d] - p[d]) > limit; }

void simple_edge(uint8_t* p, int d, int along, int limit) {
  for (int i = 0; i < 16; ++i, p += along)
    if (!over(p, d, 2 * limit + 1)) filter2(p, d);
}

void edge(uint8_t* p, int d, int along, int n, int limit, int inner, int high, bool whole) {
  for (int i = 0; i < n; ++i, p += along) {
    if (over(p, d, 2 * limit + 1)) continue;
    bool rough = false;
    for (int k = -4; k < 3 && !rough; ++k) rough = k != -1 && abs(p[k * d] - p[(k + 1) * d]) > inner;
    if (rough) continue;
    if (abs(p[-2 * d] - p[-d]) > high || abs(p[d] - p[0]) > high) {
      filter2(p, d);
    } else if (whole) {
      const int a = signed8(3 * (p[0] - p[-d]) + signed8(p[-2 * d] - p[d]));
      for (int k = 0, by = 27; k < 3; ++k, by -= 9) {
        const int step = (by * a + 63) >> 7;
        p[(-1 - k) * d] = byte_of(p[(-1 - k) * d] + step);
        p[k * d] = byte_of(p[k * d] - step);
      }
    } else {
      const int a = 3 * (p[0] - p[-d]), a1 = clamp((a + 4) >> 3, -16, 15), a2 = clamp((a + 3) >> 3, -16, 15), a3 = (a1 + 1) >> 1;
      p[-2 * d] = byte_of(p[-2 * d] + a3);
      p[-d] = byte_of(p[-d] + a2);
      p[0] = byte_of(p[0] - a1);
      p[d] = byte_of(p[d] - a3);
    }
  }
}

void Vp8::filter(int type) {
  for (int my = 0; my < mh_; ++my)
    for (int mx = 0; mx < mw_; ++mx) {
      const Block& b = blocks_[(size_t)(my * mw_ + mx)];
      if (!b.level) continue;
      const int limit = 2 * b.level + b.inner_level;
      for (int down = 0; down < 2; ++down) {
        const bool outer = down ? my > 0 : mx > 0;
        for (int c = 0; c < (type == 1 ? 1 : 3); ++c) {
          const int size = c ? 8 : 16, stride = c ? cs_ : ys_, d = down ? stride : 1, along = down ? 1 : stride;
          uint8_t* at = origin_[c] + my * size * stride + mx * size;
          if (type == 1) {
            if (outer) simple_edge(at, d, along, limit + 4);
            for (int k = 4; b.inner && k < 16; k += 4) simple_edge(at + k * d, d, along, limit);
          } else {
            if (outer) edge(at, d, along, size, limit + 4, b.inner_level, b.high_edge, true);
            for (int k = 4; b.inner && k < size; k += 4) edge(at + k * d, d, along, size, limit, b.inner_level, b.high_edge, false);
          }
        }
      }
    }
}

// The colours of BT.601, the chroma spread as libwebp does it: nine parts of the nearest, three of
// each beside it and one of the one across.
void Vp8::show(Picture* out) const {
  out->w = w_;
  out->h = h_;
  out->px.resize((size_t)w_ * (size_t)h_);
  for (int y = 0; y < h_; ++y) {
    const int near = y >> 1, last = (h_ + 1) / 2 - 1, far = clamp(y & 1 ? near + 1 : near - 1, 0, last);
    const uint8_t* luma = origin_[0] + y * ys_;
    uint32_t* to = &out->px[(size_t)y * (size_t)w_];
    for (int x = 0; x < w_; ++x) {
      const int nx = x >> 1, fx = clamp(x & 1 ? nx + 1 : nx - 1, 0, (w_ + 1) / 2 - 1);
      int uv[2];
      for (int c = 0; c < 2; ++c) {
        const uint8_t *n = origin_[1 + c] + near * cs_, *f = origin_[1 + c] + far * cs_;
        uv[c] = nx == fx ? (3 * n[nx] + f[nx] + 2) >> 2 : (((n[nx] + 3 * n[fx] + 3 * f[nx] + f[fx] + 8) >> 3) + n[nx]) >> 1;
      }
      const int l = (luma[x] * 19077) >> 8, u = uv[0], v = uv[1];
      const int r = l + ((v * 26149) >> 8) - 14234, g = l - ((u * 6419) >> 8) - ((v * 13320) >> 8) + 8708, b = l + ((u * 33050) >> 8) - 17685;
      to[x] = 0xFF000000u | (uint32_t)byte_of(b >> 6) << 16 | (uint32_t)byte_of(g >> 6) << 8 | byte_of(r >> 6);
    }
  }
}

bool Vp8::decode(const unsigned char* data, size_t size, int limit, Picture* out) {
  if (size < 10) return false;
  const uint32_t tag = le(data, 3);
  if ((tag & 1) || memcmp(data + 3, "\x9d\x01\x2a", 3) || tag >> 5 > size - 10) return false;
  w_ = (int)(le(data + 6, 2) & 0x3FFF);
  h_ = (int)(le(data + 8, 2) & 0x3FFF);
  if (!w_ || !h_ || w_ > limit || h_ > limit) return false;
  mw_ = (w_ + 15) >> 4;
  mh_ = (h_ + 15) >> 4;
  const unsigned char *rest = data + 10 + (tag >> 5), *end = data + size;
  BoolReader in(data + 10, tag >> 5);

  in.bits(2);  // the colour space, and whether values need clamping: they get it anyhow
  int segment_quant[4] = {0}, segment_level[4] = {0}, segment_probs[3] = {255, 255, 255};
  const bool segments = in.get(128);
  bool segment_map = false, absolute = true;
  if (segments) {
    segment_map = in.get(128);
    if (in.get(128)) {
      absolute = in.get(128);
      for (int& v : segment_quant) v = in.maybe(7);
      for (int& v : segment_level) v = in.maybe(6);
    }
    if (segment_map)
      for (int& p : segment_probs) p = in.get(128) ? (int)in.bits(8) : 255;
  }
  const bool simple = in.get(128);
  const int level = (int)in.bits(6), sharpness = (int)in.bits(3);
  int by_frame = 0, by_split = 0, not_ours = 0;  // other frames, other ways to split
  const bool deltas = in.get(128);
  if (deltas && in.get(128))
    for (int i = 0; i < 8; ++i)
      if (in.get(128)) (i == 0 ? by_frame : i == 4 ? by_split : not_ours) = in.with_sign(6);
  const int parts = 1 << in.bits(2);
  const int q0 = (int)in.bits(7);
  int dq[5];  // y1 dc, y2 dc, y2 ac, uv dc, uv ac
  for (int& v : dq) v = in.maybe(4);
  Quant quant[4];
  for (int i = 0; i < 4; ++i) {
    const int q = !segments ? q0 : absolute ? segment_quant[i] : q0 + segment_quant[i];
    auto at = [&](int d, int most = 127) { return clamp(q + d, 0, most); };
    quant[i] = {{DC_QUANT[at(dq[0])], AC_QUANT[at(0)]},
                {DC_QUANT[at(dq[1])] * 2, std::max(8, (AC_QUANT[at(dq[2])] * 101581) >> 16)},
                {DC_QUANT[at(dq[3], 117)], AC_QUANT[at(dq[4])]}};
  }
  in.get(128);  // whether the probabilities outlive this frame
  const uint8_t *update = COEF_UPDATE_PROBS, *initial = COEF_PROBS;
  for (uint8_t* p = &probs_[0][0][0][0]; p < &probs_[0][0][0][0] + 1056; ++p, ++update, ++initial)
    *p = in.get(*update) ? (uint8_t)in.bits(8) : *initial;
  const bool skips = in.get(128);
  const int skip_prob = skips ? (int)in.bits(8) : 0;

  if (end - rest < 3 * (parts - 1)) return false;
  BoolReader part[8];
  const unsigned char* at = rest + 3 * (parts - 1);
  for (int i = 0; i < parts; ++i) {
    const size_t left = (size_t)(end - at), n = i < parts - 1 ? std::min<size_t>(left, le(rest + 3 * i, 3)) : left;
    part[i] = BoolReader(at, n);
    at += n;
  }

  ys_ = mw_ * 16 + 8;
  cs_ = mw_ * 8 + 8;
  for (int c = 0; c < 3; ++c) {
    const int stride = c ? cs_ : ys_;
    plane_[c].assign((size_t)stride * (size_t)((c ? 8 : 16) * mh_ + 1), 129);
    memset(plane_[c].data(), 127, (size_t)stride);  // above the picture, its corner too
    origin_[c] = plane_[c].data() + stride + 1;
  }
  above_modes_.assign((size_t)mw_ * 4, B_DC);
  above_nz_.assign((size_t)mw_ * 9, 0);
  blocks_.assign((size_t)(mw_ * mh_), Block());

  for (int my = 0; my < mh_; ++my) {
    memset(left_modes_, B_DC, sizeof left_modes_);
    memset(left_nz_, 0, sizeof left_nz_);
    for (int mx = 0; mx < mw_; ++mx) {
      const int segment = !segment_map ? 0 : !in.get(segment_probs[0]) ? in.get(segment_probs[1]) : 2 + in.get(segment_probs[2]);
      const bool skip = skips && in.get(skip_prob);
      const bool split = !in.get(145);
      uint8_t modes[16], *above = &above_modes_[(size_t)mx * 4];
      if (split) {
        for (int i = 0; i < 16; ++i) {
          const uint8_t* p = MODE_PROBS + (above[i & 3] * 10 + left_modes_[i >> 2]) * 9;
          int m;
          if (!in.get(p[0])) m = B_DC;
          else if (!in.get(p[1])) m = B_TM;
          else if (!in.get(p[2])) m = B_VE;
          else if (!in.get(p[3])) m = !in.get(p[4]) ? B_HE : !in.get(p[5]) ? B_RD : B_VR;
          else if (!in.get(p[6])) m = B_LD;
          else if (!in.get(p[7])) m = B_VL;
          else m = !in.get(p[8]) ? B_HD : B_HU;
          modes[i] = above[i & 3] = left_modes_[i >> 2] = (uint8_t)m;
        }
      } else {
        modes[0] = (uint8_t)(in.get(156) ? (in.get(128) ? B_TM : B_HE) : (in.get(163) ? B_VE : B_DC));
        memset(above, modes[0], 4);
        memset(left_modes_, modes[0], 4);
      }
      const int chroma = !in.get(142) ? B_DC : !in.get(114) ? B_VE : in.get(183) ? B_TM : B_HE;

      int16_t coefs[24 * 16] = {0};
      bool any = false;
      if (!skip) {
        any = residuals(part[my & (parts - 1)], mx, split, quant[segment], coefs);
      } else {  // a split one has no y2, and leaves what is known of it
        memset(&above_nz_[(size_t)mx * 9], 0, split ? 8 : 9);
        memset(left_nz_, 0, split ? 8 : 9);
      }

      uint8_t* y = origin_[0] + my * 16 * ys_ + mx * 16;
      if (split) {
        uint8_t corner[4];  // above and to the right of the macroblock, for all four blocks at that side
        if (!my || mx < mw_ - 1) memcpy(corner, y - ys_ + 16, 4);
        else memset(corner, y[-ys_ + 15], 4);
        if (!my) memset(corner, 127, 4);
        for (int i = 0; i < 16; ++i) {
          uint8_t* b = y + (i >> 2) * 4 * ys_ + (i & 3) * 4;
          predict_block(b, ys_, modes[i], (i & 3) == 3 ? corner : b - ys_ + 4);
          add(coefs + 16 * i, b, ys_);
        }
      } else {
        predict_square(y, ys_, 16, modes[0], mx, my);
        for (int i = 0; any && i < 16; ++i) add(coefs + 16 * i, y + (i >> 2) * 4 * ys_ + (i & 3) * 4, ys_);
      }
      for (int c = 1; c < 3; ++c) {
        uint8_t* to = origin_[c] + my * 8 * cs_ + mx * 8;
        predict_square(to, cs_, 8, chroma, mx, my);
        for (int i = 0; any && i < 4; ++i) add(coefs + 16 * (12 + 4 * c + i), to + (i >> 1) * 4 * cs_ + (i & 1) * 4, cs_);
      }

      int strength = !segments ? level : absolute ? segment_level[segment] : level + segment_level[segment];
      if (deltas) strength += by_frame + (split ? by_split : 0);
      strength = clamp(strength, 0, 63);
      int inner = sharpness > 0 ? std::min(strength >> (sharpness > 4 ? 2 : 1), 9 - sharpness) : strength;
      blocks_[(size_t)(my * mw_ + mx)] = {(uint8_t)strength, (uint8_t)std::max(1, inner),
                                          (uint8_t)(strength >= 40 ? 2 : strength >= 15 ? 1 : 0), (uint8_t)(split || any)};
    }
  }
  if (level) filter(simple ? 1 : 2);
  show(out);
  return true;
}

// ---------------------------------------------------------------- VP8L

class BitReader {
 public:
  BitReader(const unsigned char* data, size_t size) : at_(data), end_(data + size) {}
  uint32_t peek() {  // at least 24 bits, zeros past the end
    while (have_ <= 56) {
      if (at_ < end_) value_ |= (uint64_t)*at_++ << have_;
      else ++past_;
      have_ += 8;
    }
    return (uint32_t)value_;
  }
  void skip(int n) {
    value_ >>= n;
    have_ -= n;
  }
  uint32_t bits(int n) {
    const uint32_t v = peek() & ((1u << n) - 1);
    skip(n);
    return v;
  }
  bool ended() const { return past_ * 8 > have_; }

 private:
  const unsigned char *at_, *end_;
  uint64_t value_ = 0;
  int have_ = 0, past_ = 0;
};

// A canonical code: up to FAST bits looked up, the longer ones walked.
class Code {
 public:
  bool build(const std::vector<uint8_t>& lengths) {
    int count[16] = {0}, used = 0, only = 0;
    for (size_t i = 0; i < lengths.size(); ++i)
      if (lengths[i]) {
        ++count[lengths[i]];
        ++used;
        only = (int)i;
      }
    if (!used) return false;
    if (used == 1) {  // it takes no bits at all
      for (Entry& e : fast_) e = {(uint16_t)only, 0};
      return true;
    }
    int code = 0, left = 1;
    for (int n = 1; n < 16; ++n) {
      left = 2 * left - count[n];
      if (left < 0) return false;
      code = (code + count[n - 1]) << 1;
      first_[n] = code;
      offset_[n] = n > 1 ? offset_[n - 1] + count[n - 1] : 0;
      count_[n] = count[n];
    }
    if (left) return false;
    sorted_.resize((size_t)used);
    int next[16];
    memcpy(next, offset_, sizeof next);
    for (Entry& e : fast_) e = {0, 255};
    for (size_t i = 0; i < lengths.size(); ++i) {
      const int n = lengths[i];
      if (!n) continue;
      const int order = next[n]++;
      sorted_[(size_t)order] = (uint16_t)i;
      if (n > FAST) continue;
      const int c = first_[n] + order - offset_[n];
      int reversed = 0;
      for (int b = 0; b < n; ++b) reversed |= ((c >> b) & 1) << (n - 1 - b);
      for (int k = reversed; k < 1 << FAST; k += 1 << n) fast_[k] = {(uint16_t)i, (uint8_t)n};
    }
    return true;
  }
  int read(BitReader& in) const {
    uint32_t v = in.peek();
    const Entry& e = fast_[v & ((1 << FAST) - 1)];
    if (e.length != 255) {
      in.skip(e.length);
      return e.symbol;
    }
    int code = 0;
    for (int n = 1; n < 16; ++n, v >>= 1) {
      code = code << 1 | (int)(v & 1);
      const int k = code - first_[n];
      if (k >= 0 && k < count_[n]) {
        in.skip(n);
        return sorted_[(size_t)(offset_[n] + k)];
      }
    }
    in.skip(15);
    return 0;
  }

 private:
  enum { FAST = 8 };
  struct Entry { uint16_t symbol; uint8_t length; };
  Entry fast_[1 << FAST];
  int first_[16] = {0}, offset_[16] = {0}, count_[16] = {0};
  std::vector<uint16_t> sorted_;
};

typedef std::vector<uint32_t> Pixels;  // alpha, red, green, blue from the top

class Vp8l {
 public:
  Vp8l(const unsigned char* data, size_t size) : in_(data, size) {}
  bool header(int* w, int* h) {
    if (in_.bits(8) != 0x2F) return false;
    *w = (int)in_.bits(14) + 1;
    *h = (int)in_.bits(14) + 1;
    in_.bits(1);
    return in_.bits(3) == 0;
  }
  bool picture(int w, int h, Pixels* out);

 private:
  struct Group { Code code[5]; };  // green with lengths and the cache, red, blue, alpha, distance
  struct Transform { int type, w, bits; Pixels data; };

  bool code(size_t symbols, Code* out);
  bool image(int w, int h, bool top, Pixels* out);
  int number(int symbol) {
    if (symbol < 4) return symbol + 1;
    const int extra = (symbol - 2) >> 1;
    return ((2 + (symbol & 1)) << extra) + (int)in_.bits(extra) + 1;
  }

  BitReader in_;
};

int shares(int n, int bits) { return (n + (1 << bits) - 1) >> bits; }

bool Vp8l::code(size_t symbols, Code* out) {
  std::vector<uint8_t> lengths(symbols, 0);
  if (in_.bits(1)) {
    const uint32_t two = in_.bits(1), first = in_.bits(in_.bits(1) ? 8 : 1), second = two ? in_.bits(8) : first;
    if (first >= symbols || second >= symbols) return false;
    lengths[first] = lengths[second] = 1;
    return out->build(lengths);
  }
  static const uint8_t ORDER[19] = {17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
  std::vector<uint8_t> of_lengths(19, 0);
  const int n = (int)in_.bits(4) + 4;
  for (int i = 0; i < n; ++i) of_lengths[ORDER[i]] = (uint8_t)in_.bits(3);
  Code meta;
  if (!meta.build(of_lengths)) return false;
  size_t most = symbols;
  if (in_.bits(1)) most = 2 + in_.bits(2 + 2 * (int)in_.bits(3));
  uint8_t before = 8;
  for (size_t i = 0; i < symbols && most; --most) {
    const int s = meta.read(in_);
    if (s < 16) {
      lengths[i++] = (uint8_t)s;
      if (s) before = (uint8_t)s;
      continue;
    }
    size_t repeat = s == 16 ? 3 + in_.bits(2) : s == 17 ? 3 + in_.bits(3) : 11 + in_.bits(7);
    if (i + repeat > symbols) return false;
    while (repeat--) lengths[i++] = s == 16 ? before : 0;
  }
  return !in_.ended() && out->build(lengths);
}

bool Vp8l::image(int w, int h, bool top, Pixels* out) {
  int cache_bits = 0;
  if (in_.bits(1) && ((cache_bits = (int)in_.bits(4)) < 1 || cache_bits > 11)) return false;
  Pixels which;
  int group_bits = 0, groups = 1;
  if (top && in_.bits(1)) {
    group_bits = (int)in_.bits(3) + 2;
    if (!image(shares(w, group_bits), shares(h, group_bits), false, &which)) return false;
    for (uint32_t& v : which) {
      v = (v >> 8) & 0xFFFF;
      groups = std::max(groups, (int)v + 1);
    }
  }
  // Only the groups that some block uses are kept; the others are read past.
  std::vector<int> place((size_t)groups, which.empty() ? 0 : -1);
  int used = which.empty() ? 1 : 0;
  for (uint32_t v : which)
    if (place[v] < 0) place[v] = used++;
  std::vector<Group> group((size_t)used);
  const size_t cache_size = cache_bits ? (size_t)1 << cache_bits : 0;
  for (int i = 0; i < groups; ++i) {
    const size_t symbols[5] = {256 + 24 + cache_size, 256, 256, 256, 40};
    Code unused;
    for (int k = 0; k < 5; ++k)
      if (!code(symbols[k], place[(size_t)i] < 0 ? &unused : &group[(size_t)place[(size_t)i]].code[k])) return false;
  }

  Pixels cache(cache_size, 0);
  auto keep = [&](uint32_t v) { if (cache_bits) cache[(0x1E35A7BDu * v) >> (32 - cache_bits)] = v; };
  const size_t total = (size_t)w * (size_t)h;
  const int across = group_bits ? shares(w, group_bits) : 0;
  out->resize(total);
  uint32_t* px = out->data();
  for (size_t i = 0; i < total;) {
    const int x = (int)(i % (size_t)w), y = (int)(i / (size_t)w);
    const Group& g = group[which.empty() ? 0 : (size_t)place[which[(size_t)((y >> group_bits) * across + (x >> group_bits))]]];
    const int s = g.code[0].read(in_);
    if (s < 256) {
      const uint32_t red = (uint32_t)g.code[1].read(in_), blue = (uint32_t)g.code[2].read(in_), alpha = (uint32_t)g.code[3].read(in_);
      keep(px[i++] = alpha << 24 | red << 16 | (uint32_t)s << 8 | blue);
    } else if (s < 256 + 24) {
      const size_t length = (size_t)number(s - 256);
      const int far = number(g.code[4].read(in_));
      int64_t back = far - 120;
      if (far <= 120) back = std::max(1, (NEAR[far - 1] >> 4) * w + 8 - (NEAR[far - 1] & 15));
      if (back > (int64_t)i || length > total - i) return false;
      for (size_t k = 0; k < length; ++k, ++i) keep(px[i] = px[i - (size_t)back]);
    } else {
      if ((size_t)(s - 280) >= cache_size) return false;
      keep(px[i++] = cache[(size_t)(s - 280)]);
    }
    if (in_.ended()) return false;
  }
  return true;
}

uint32_t each(uint32_t a, uint32_t b, uint32_t c, int (*f)(int, int, int)) {
  uint32_t out = 0;
  for (int k = 0; k < 32; k += 8) out |= (uint32_t)(f((a >> k) & 255, (b >> k) & 255, (c >> k) & 255) & 255) << k;
  return out;
}
uint32_t sum_of(uint32_t a, uint32_t b) {
  return (((a & 0xFF00FF00u) + (b & 0xFF00FF00u)) & 0xFF00FF00u) | (((a & 0x00FF00FFu) + (b & 0x00FF00FFu)) & 0x00FF00FFu);
}
uint32_t mean(uint32_t a, uint32_t b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }

uint32_t predicted(int mode, uint32_t l, const uint32_t* above) {
  const uint32_t t = above[0];
  if (mode == 2) return t;  // in the first column, where there is nothing before it
  const uint32_t tl = above[-1], tr = above[1];
  switch (mode) {
    case 1: return l;
    case 3: return tr;
    case 4: return tl;
    case 5: return mean(mean(l, tr), t);
    case 6: return mean(l, tl);
    case 7: return mean(l, t);
    case 8: return mean(tl, t);
    case 9: return mean(t, tr);
    case 10: return mean(mean(l, tl), mean(t, tr));
    case 11: {
      int d = 0;
      for (int k = 0; k < 32; k += 8) {
        const int c = (tl >> k) & 255;
        d += abs((int)((l >> k) & 255) - c) - abs((int)((t >> k) & 255) - c);
      }
      return d <= 0 ? t : l;
    }
    case 12: return each(l, t, tl, [](int a, int b, int c) { return clamp(a + b - c, 0, 255); });
    case 13: return each(mean(l, t), tl, 0, [](int a, int b, int) { return clamp(a + (a - b) / 2, 0, 255); });
    default: return 0xFF000000u;
  }
}

bool Vp8l::picture(int w, int h, Pixels* out) {
  std::vector<Transform> transforms;
  unsigned seen = 0;
  while (in_.bits(1)) {
    Transform t;
    t.type = (int)in_.bits(2);
    t.w = w;
    t.bits = 0;
    if (seen & 1u << t.type) return false;
    seen |= 1u << t.type;
    if (t.type == 0 || t.type == 1) {
      t.bits = (int)in_.bits(3) + 2;
      if (!image(shares(w, t.bits), shares(h, t.bits), false, &t.data)) return false;
    } else if (t.type == 3) {
      const int colors = (int)in_.bits(8) + 1;
      t.bits = colors > 16 ? 0 : colors > 4 ? 1 : colors > 2 ? 2 : 3;
      if (!image(colors, 1, false, &t.data)) return false;
      for (size_t i = 1; i < t.data.size(); ++i) t.data[i] = sum_of(t.data[i], t.data[i - 1]);
      t.data.resize(256, 0);
      w = shares(w, t.bits);
    }
    transforms.push_back(std::move(t));
  }
  if (!image(w, h, true, out)) return false;
  for (size_t n = transforms.size(); n--;) {
    const Transform& t = transforms[n];
    uint32_t* px = out->data();
    const int across = shares(t.w, t.bits);
    if (t.type == 0) {
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < t.w; ++x, ++px) {
          const int mode = !y ? (x ? 1 : 0) : !x ? 2 : (int)((t.data[(size_t)((y >> t.bits) * across + (x >> t.bits))] >> 8) & 15);
          *px = sum_of(*px, y ? predicted(mode, x ? px[-1] : 0, px - t.w) : x ? px[-1] : 0xFF000000u);
        }
    } else if (t.type == 1) {
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < t.w; ++x, ++px) {
          const uint32_t m = t.data[(size_t)((y >> t.bits) * across + (x >> t.bits))];
          auto part = [](uint32_t by, uint32_t v) { return ((int8_t)by * (int8_t)v) >> 5; };
          const uint32_t green = *px >> 8;
          const uint32_t red = ((*px >> 16) + (uint32_t)part(m, green)) & 255;
          const uint32_t blue = (*px + (uint32_t)part(m >> 8, green) + (uint32_t)part(m >> 16, red)) & 255;
          *px = (*px & 0xFF00FF00u) | red << 16 | blue;
        }
    } else if (t.type == 2) {
      for (size_t i = 0; i < out->size(); ++i) {
        const uint32_t green = (px[i] >> 8) & 255;
        px[i] = (px[i] & 0xFF00FF00u) | (((px[i] & 0x00FF00FFu) + (green << 16 | green)) & 0x00FF00FFu);
      }
    } else {
      Pixels wide((size_t)t.w * (size_t)h);
      const int width = 8 >> t.bits;
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < t.w; ++x) {
          const uint32_t packed = (px[(size_t)y * (size_t)across + (size_t)(x >> t.bits)] >> 8) & 255;
          wide[(size_t)y * (size_t)t.w + (size_t)x] = t.data[(packed >> ((x & ((1 << t.bits) - 1)) * width)) & ((1u << width) - 1)];
        }
      out->swap(wide);
    }
  }
  return true;
}

// ---------------------------------------------------------------- the file

bool read_alpha(const unsigned char* data, size_t size, Picture* out) {
  if (size < 1) return false;
  const int packing = data[0] & 3, filter = (data[0] >> 2) & 3;
  const size_t total = out->px.size();
  std::vector<uint8_t> alpha(total);
  if (packing == 0) {
    if (size - 1 < total) return false;
    memcpy(alpha.data(), data + 1, total);
  } else if (packing == 1) {
    Pixels px;
    if (!Vp8l(data + 1, size - 1).picture(out->w, out->h, &px)) return false;
    for (size_t i = 0; i < total; ++i) alpha[i] = (uint8_t)(px[i] >> 8);
  } else {
    return false;
  }
  const int w = out->w;
  for (size_t i = 0; filter && i < total; ++i) {
    const bool first = i % (size_t)w == 0, top = i < (size_t)w;
    const int left = first ? 0 : alpha[i - 1], above = top ? 0 : alpha[i - (size_t)w];
    int by;
    if (top) by = left;
    else if (first) by = above;
    else by = filter == 1 ? left : filter == 2 ? above : clamp(left + above - alpha[i - (size_t)w - 1], 0, 255);
    alpha[i] = (uint8_t)(alpha[i] + by);
  }
  for (size_t i = 0; i < total; ++i) out->px[i] = (out->px[i] & 0xFFFFFFu) | (uint32_t)alpha[i] << 24;
  return true;
}

}  // namespace

bool webp_is(const unsigned char* data, size_t size) {
  return size >= 16 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4);
}

bool webp_decode(const unsigned char* data, size_t size, int limit, Picture* out) {
  if (!webp_is(data, size)) return false;
  size = std::min<size_t>(size, (size_t)le(data + 4, 4) + 8);
  const unsigned char* alpha = nullptr;
  size_t alpha_size = 0;
  for (size_t at = 12; at + 8 <= size;) {
    const unsigned char* chunk = data + at + 8;
    const size_t n = le(data + at + 4, 4);
    if (n > size - at - 8) return false;
    if (!memcmp(data + at, "ANMF", 4)) return false;
    if (!memcmp(data + at, "ALPH", 4)) {
      alpha = chunk;
      alpha_size = n;
    } else if (!memcmp(data + at, "VP8 ", 4)) {
      return Vp8().decode(chunk, n, limit, out) && (!alpha || read_alpha(alpha, alpha_size, out));
    } else if (!memcmp(data + at, "VP8L", 4)) {
      Vp8l in(chunk, n);
      if (!in.header(&out->w, &out->h) || out->w > limit || out->h > limit || !in.picture(out->w, out->h, &out->px)) return false;
      for (uint32_t& v : out->px) v = (v & 0xFF00FF00u) | (v & 255) << 16 | ((v >> 16) & 255);
      return true;
    }
    at += 8 + n + (n & 1);
  }
  return false;
}
