#include "qr.h"

#include <string.h>

// Level M, versions 1 to 9: error correction bytes a block, and how many blocks.
static const uint8_t ECC_PER_BLOCK[10] = {0, 10, 16, 26, 18, 24, 16, 18, 22, 22};
static const uint8_t BLOCKS[10] = {0, 1, 1, 1, 2, 2, 4, 4, 4, 5};
#define MAX_CODEWORDS 292  // version 9

typedef struct {
  QrCode* qr;
  int version;
  uint8_t fixed[QR_MAX_SIZE][QR_MAX_SIZE];  // finder, timing, alignment, format and version modules
} Builder;

static int raw_bits(int version) {
  int bits = (16 * version + 128) * version + 64;
  if (version >= 2) {
    const int align = version / 7 + 2;
    bits -= (25 * align - 10) * align - 55;
    if (version >= 7) bits -= 36;
  }
  return bits;
}
static int data_codewords(int version) { return raw_bits(version) / 8 - ECC_PER_BLOCK[version] * BLOCKS[version]; }

static uint8_t gf_multiply(uint8_t x, uint8_t y) {
  int z = 0;
  for (int i = 7; i >= 0; --i) {
    z = (z << 1) ^ ((z >> 7) * 0x11D);
    z ^= ((y >> i) & 1) * x;
  }
  return (uint8_t)z;
}

static void reed_solomon(const uint8_t* data, int size, int degree, uint8_t* remainder) {
  uint8_t divisor[30] = {0};
  uint8_t root = 1;
  divisor[degree - 1] = 1;
  for (int i = 0; i < degree; ++i) {
    for (int j = 0; j < degree; ++j) {
      divisor[j] = gf_multiply(divisor[j], root);
      if (j + 1 < degree) divisor[j] ^= divisor[j + 1];
    }
    root = gf_multiply(root, 2);
  }
  memset(remainder, 0, (size_t)degree);
  for (int i = 0; i < size; ++i) {
    const uint8_t factor = data[i] ^ remainder[0];
    memmove(remainder, remainder + 1, (size_t)(degree - 1));
    remainder[degree - 1] = 0;
    for (int j = 0; j < degree; ++j) remainder[j] ^= gf_multiply(divisor[j], factor);
  }
}

static void set_fixed(Builder* b, int x, int y, int dark) {
  if (x < 0 || y < 0 || x >= b->qr->size || y >= b->qr->size) return;
  b->qr->dark[y][x] = (uint8_t)!!dark;
  b->fixed[y][x] = 1;
}

static void draw_format(Builder* b, int mask) {
  const int size = b->qr->size;
  int rest = mask;  // level M is 0
  for (int i = 0; i < 10; ++i) rest = (rest << 1) ^ ((rest >> 9) * 0x537);
  const int bits = ((mask << 10) | rest) ^ 0x5412;
#define BIT(i) ((bits >> (i)) & 1)
  for (int i = 0; i <= 5; ++i) set_fixed(b, 8, i, BIT(i));
  set_fixed(b, 8, 7, BIT(6));
  set_fixed(b, 8, 8, BIT(7));
  set_fixed(b, 7, 8, BIT(8));
  for (int i = 9; i < 15; ++i) set_fixed(b, 14 - i, 8, BIT(i));
  for (int i = 0; i < 8; ++i) set_fixed(b, size - 1 - i, 8, BIT(i));
  for (int i = 8; i < 15; ++i) set_fixed(b, 8, size - 15 + i, BIT(i));
#undef BIT
  set_fixed(b, 8, size - 8, 1);
}

static void draw_patterns(Builder* b) {
  const int size = b->qr->size, version = b->version;
  for (int i = 0; i < size; ++i) {
    set_fixed(b, 6, i, i % 2 == 0);
    set_fixed(b, i, 6, i % 2 == 0);
  }
  const int corners[3][2] = {{3, 3}, {size - 4, 3}, {3, size - 4}};
  for (int c = 0; c < 3; ++c)
    for (int dy = -4; dy <= 4; ++dy)
      for (int dx = -4; dx <= 4; ++dx) {
        const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, d = ax > ay ? ax : ay;
        set_fixed(b, corners[c][0] + dx, corners[c][1] + dy, d != 2 && d != 4);
      }
  if (version >= 2) {
    const int count = version / 7 + 2;
    int at[3] = {6, size - 7, size - 7};
    if (count == 3) at[1] = 6 + (size - 13) / 2;
    for (int i = 0; i < count; ++i)
      for (int j = 0; j < count; ++j) {
        if ((!i && !j) || (!i && j == count - 1) || (i == count - 1 && !j)) continue;
        for (int dy = -2; dy <= 2; ++dy)
          for (int dx = -2; dx <= 2; ++dx) set_fixed(b, at[i] + dx, at[j] + dy, dx == 2 || dx == -2 || dy == 2 || dy == -2 || (!dx && !dy));
      }
  }
  draw_format(b, 0);  // keeps its place; drawn again with the mask
  if (version >= 7) {
    int rest = version;
    for (int i = 0; i < 12; ++i) rest = (rest << 1) ^ ((rest >> 11) * 0x1F25);
    const int bits = (version << 12) | rest;
    for (int i = 0; i < 18; ++i) {
      const int p = size - 11 + i % 3, q = i / 3;
      set_fixed(b, p, q, (bits >> i) & 1);
      set_fixed(b, q, p, (bits >> i) & 1);
    }
  }
}

static void draw_codewords(Builder* b, const uint8_t* data, int count) {
  const int size = b->qr->size;
  int i = 0;
  for (int right = size - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int v = 0; v < size; ++v)
      for (int j = 0; j < 2; ++j) {
        const int x = right - j, y = ((right + 1) & 2) == 0 ? size - 1 - v : v;
        if (b->fixed[y][x] || i >= count * 8) continue;
        b->qr->dark[y][x] = (data[i >> 3] >> (7 - (i & 7))) & 1;
        ++i;
      }
  }
}

static void apply_mask(Builder* b, int mask) {
  for (int y = 0; y < b->qr->size; ++y)
    for (int x = 0; x < b->qr->size; ++x) {
      int flip = 0;
      switch (mask) {
        case 0: flip = (x + y) % 2 == 0; break;
        case 1: flip = y % 2 == 0; break;
        case 2: flip = x % 3 == 0; break;
        case 3: flip = (x + y) % 3 == 0; break;
        case 4: flip = (x / 3 + y / 2) % 2 == 0; break;
        case 5: flip = x * y % 2 + x * y % 3 == 0; break;
        case 6: flip = (x * y % 2 + x * y % 3) % 2 == 0; break;
        case 7: flip = ((x + y) % 2 + x * y % 3) % 2 == 0; break;
      }
      if (!b->fixed[y][x]) b->qr->dark[y][x] ^= (uint8_t)flip;
    }
}

static int penalty(const QrCode* qr) {
  static const uint8_t FINDER[2][11] = {{1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0}, {0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1}};
  const int size = qr->size;
  int total = 0, dark = 0;
  for (int turned = 0; turned < 2; ++turned)
    for (int a = 0; a < size; ++a) {
#define AT(k) (turned ? qr->dark[k][a] : qr->dark[a][k])
      int run = 0;
      for (int k = 0; k < size; ++k) {
        run = k && AT(k) == AT(k - 1) ? run + 1 : 1;
        if (run == 5) total += 3;
        else if (run > 5) ++total;
      }
      for (int k = 0; k + 11 <= size; ++k)
        for (int f = 0; f < 2; ++f) {
          int same = 1;
          for (int i = 0; i < 11 && same; ++i) same = AT(k + i) == FINDER[f][i];
          if (same) total += 40;
        }
#undef AT
    }
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      dark += qr->dark[y][x];
      if (x + 1 < size && y + 1 < size && qr->dark[y][x] == qr->dark[y][x + 1] && qr->dark[y][x] == qr->dark[y + 1][x] &&
          qr->dark[y][x] == qr->dark[y + 1][x + 1])
        total += 3;
    }
  const int all = size * size, off = dark * 20 - all * 10;
  return total + ((off < 0 ? -off : off) + all - 1) / all * 10 - (off ? 10 : 0);
}

int qr_encode(QrCode* qr, const char* text) {
  memset(qr, 0, sizeof *qr);
  const int length = (int)strlen(text);
  Builder b = {qr, 1, {{0}}};
  while (b.version <= 9 && length + 2 > data_codewords(b.version)) ++b.version;
  if (b.version > 9) return 0;
  qr->size = 17 + 4 * b.version;

  // 0100, the count, the bytes, 0000, then the two pad bytes in turn
  uint8_t data[MAX_CODEWORDS] = {0};
  const int capacity = data_codewords(b.version);
  data[0] = (uint8_t)(0x40 | (length >> 4));
  data[1] = (uint8_t)(length << 4);
  for (int i = 0; i < length; ++i) {
    data[i + 1] |= (uint8_t)((uint8_t)text[i] >> 4);
    data[i + 2] = (uint8_t)((uint8_t)text[i] << 4);
  }
  for (int i = length + 2; i < capacity; ++i) data[i] = (i - length) % 2 ? 0x11 : 0xEC;

  // The blocks, the longer ones last, interleaved with their error correction.
  uint8_t all[MAX_CODEWORDS], ecc[5][30];
  const int blocks = BLOCKS[b.version], degree = ECC_PER_BLOCK[b.version], codewords = raw_bits(b.version) / 8;
  const int shorter = capacity / blocks, longer = capacity % blocks;
  int starts[6] = {0}, n = 0;
  for (int k = 0; k < blocks; ++k) {
    const int size = shorter + (k >= blocks - longer);
    starts[k + 1] = starts[k] + size;
    reed_solomon(data + starts[k], size, degree, ecc[k]);
  }
  for (int i = 0; i <= shorter; ++i)
    for (int k = 0; k < blocks; ++k)
      if (starts[k] + i < starts[k + 1]) all[n++] = data[starts[k] + i];
  for (int i = 0; i < degree; ++i)
    for (int k = 0; k < blocks; ++k) all[n++] = ecc[k][i];

  draw_patterns(&b);
  draw_codewords(&b, all, codewords);
  int best = 0, least = 1 << 30;
  for (int mask = 0; mask < 8; ++mask) {
    apply_mask(&b, mask);
    draw_format(&b, mask);
    const int score = penalty(qr);
    if (score < least) { least = score; best = mask; }
    apply_mask(&b, mask);
  }
  apply_mask(&b, best);
  draw_format(&b, best);
  return 1;
}
