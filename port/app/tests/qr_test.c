// QrCode.cs's codes, read back the way a phone does: from the standard's tables and none of the encoder's code. And
// panel_qr: what it puts on the screen is the code, in squares that are all alike.   qr_test
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "about.h"
#include "draw.h"
#include "qr.h"

extern const uint32_t* gfx_soft_pixels(void);  // three floats each
extern void gfx_soft_clear(uint32_t color);

static int s_failed;
static void want(const char* what, int got, int expected) {
  if (got == expected) return;
  if (++s_failed <= 20) printf("FAIL %s: %d, want %d\n", what, got, expected);
}

// ---- the standard (ISO/IEC 18004), level M, versions 1 to 9 ----
static const int TOTAL[10] = {0, 26, 44, 70, 100, 134, 172, 196, 242, 292};  // codewords
static const int LEFT_OVER[10] = {0, 0, 7, 7, 7, 7, 7, 0, 0, 0};             // modules that they leave
static const int CHECKS[10] = {0, 10, 16, 26, 18, 24, 16, 18, 22, 22};       // of the codewords of a block
static const int BLOCKS[10] = {0, 1, 1, 1, 2, 2, 4, 4, 4, 5};
static const int BYTES[10] = {0, 14, 26, 42, 62, 84, 106, 122, 152, 180};    // that there is room for
static const int CENTRES[10][3] = {{0}, {0}, {6, 18}, {6, 22}, {6, 26}, {6, 30}, {6, 34}, {6, 22, 38}, {6, 24, 42}, {6, 26, 46}};
static const int FORMAT[8] = {0x5412, 0x5125, 0x5E7C, 0x5B4B, 0x45F9, 0x40CE, 0x4F97, 0x4AA0};  // of the eight masks
static const int VERSION[10] = {0, 0, 0, 0, 0, 0, 0, 0x07C94, 0x085BC, 0x09A99};

static int masked(int mask, int i, int j) {  // row i, column j
  switch (mask) {
    case 0: return (i + j) % 2 == 0;
    case 1: return i % 2 == 0;
    case 2: return j % 3 == 0;
    case 3: return (i + j) % 3 == 0;
    case 4: return (i / 2 + j / 3) % 2 == 0;
    case 5: return (i * j) % 2 + (i * j) % 3 == 0;
    case 6: return ((i * j) % 2 + (i * j) % 3) % 2 == 0;
    default: return ((i + j) % 2 + (i * j) % 3) % 2 == 0;
  }
}

// What a module that carries no data has to be; FREE for the others.
enum { FREE = 2, SAID = 3 };  // SAID: the format's and the version's
static uint8_t s_map[QR_MAX_SIZE][QR_MAX_SIZE];
static void stamp(int top, int left, const char* const* picture, int rows) {
  for (int i = 0; i < rows; ++i)
    for (int j = 0; picture[i][j]; ++j) s_map[top + i][left + j] = (uint8_t)(picture[i][j] == '#');
}
static void map_of(int version) {
  static const char* const NW[8] = {"#######.", "#.....#.", "#.###.#.", "#.###.#.", "#.###.#.", "#.....#.", "#######.", "........"};
  static const char* const NE[8] = {".#######", ".#.....#", ".#.###.#", ".#.###.#", ".#.###.#", ".#.....#", ".#######", "........"};
  static const char* const SW[8] = {"........", "#######.", "#.....#.", "#.###.#.", "#.###.#.", "#.###.#.", "#.....#.", "#######."};
  static const char* const AT[5] = {"#####", "#...#", "#.#.#", "#...#", "#####"};
  const int n = 17 + 4 * version, *at = CENTRES[version];
  memset(s_map, FREE, sizeof s_map);
  for (int k = 8; k < n - 8; ++k) s_map[6][k] = s_map[k][6] = (uint8_t)(k % 2 == 0);
  for (int a = 0; a < 3 && at[a]; ++a)
    for (int b = 0; b < 3 && at[b]; ++b) {
      const int last = at[2] ? 2 : 1;
      if ((a == 0 && b == 0) || (a == 0 && b == last) || (a == last && b == 0)) continue;  // the finders'
      stamp(at[a] - 2, at[b] - 2, AT, 5);
    }
  stamp(0, 0, NW, 8);
  stamp(0, n - 8, NE, 8);
  stamp(n - 8, 0, SW, 8);
  for (int k = 0; k < 9; ++k) {
    if (k != 6) s_map[8][k] = s_map[k][8] = SAID;
    if (k < 8) s_map[8][n - 1 - k] = SAID;
    if (k < 7) s_map[n - 1 - k][8] = SAID;
  }
  s_map[n - 8][8] = 1;
  if (version >= 7)
    for (int k = 0; k < 18; ++k) s_map[k / 3][n - 11 + k % 3] = s_map[n - 11 + k % 3][k / 3] = SAID;
}

static uint8_t s_power[512];
static int s_log[256];
static int times(int a, int b) { return a && b ? s_power[s_log[a] + s_log[b]] : 0; }

static int s_masks[8];  // how often each was met

// The bytes that it carries, or NULL and why it cannot be read.
static const char* read_code(const QrCode* qr, const char** why) {
  static char text[256];
  const int n = qr->size, version = (n - 17) / 4;
#define BAD(reason) return *why = reason, NULL
  if (version < 1 || version > 9 || n != 17 + 4 * version) BAD("its size");
  map_of(version);
  int first = 0, second = 0, free = 0;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      if (qr->dark[i][j] > 1) BAD("neither dark nor light");
      free += s_map[i][j] == FREE;
      if (s_map[i][j] < FREE && s_map[i][j] != qr->dark[i][j]) BAD("finders, timing, alignment");
    }
  if (free != TOTAL[version] * 8 + LEFT_OVER[version]) BAD("the modules for data");  // the map itself

  // The format's fifteen bits from the highest on: to the right and up round the first finder; up and to the right.
  static const int ROUND[15][2] = {{8, 0}, {8, 1}, {8, 2}, {8, 3}, {8, 4}, {8, 5}, {8, 7}, {8, 8}, {7, 8}, {5, 8}, {4, 8}, {3, 8}, {2, 8}, {1, 8}, {0, 8}};
  for (int k = 0; k < 15; ++k) {
    first = first << 1 | qr->dark[ROUND[k][0]][ROUND[k][1]];
    second = second << 1 | (k < 7 ? qr->dark[n - 1 - k][8] : qr->dark[8][n - 15 + k]);
  }
  int mask = 0;
  while (mask < 8 && FORMAT[mask] != first) ++mask;
  if (mask == 8) BAD("the format");
  if (first != second) BAD("the format's second copy");
  ++s_masks[mask];
  if (version >= 7) {
    int above = 0, beside = 0;
    for (int k = 17; k >= 0; --k) {
      above = above << 1 | qr->dark[k / 3][n - 11 + k % 3];
      beside = beside << 1 | qr->dark[n - 11 + k % 3][k / 3];
    }
    if (above != VERSION[version] || beside != above) BAD("the version");
  }

  // Two columns at a time from the right, up, down, up; the vertical timing's is none of them.
  uint8_t raw[292] = {0};
  int bits = 0, up = 1;
  for (int right = n - 1; right > 0; right -= 2, up = !up) {
    if (right == 6) --right;
    for (int step = 0; step < n; ++step)
      for (int j = right; j >= right - 1; --j) {
        const int i = up ? n - 1 - step : step;
        if (s_map[i][j] != FREE) continue;
        const int bit = qr->dark[i][j] ^ masked(mask, i, j);
        if (bits < TOTAL[version] * 8) raw[bits / 8] |= (uint8_t)(bit << (7 - bits % 8));
        else if (bit) BAD("the modules left over");
        ++bits;
      }
  }

  // Dealt out to the blocks in turn: the data, of which the last ones have a codeword more, then the checks.
  const int blocks = BLOCKS[version], checks = CHECKS[version], longer = TOTAL[version] % blocks, data = TOTAL[version] / blocks - checks;
  uint8_t block[5][160], all[292];
  int have[5] = {0}, at = 0, count = 0;
  for (int k = 0; k <= data; ++k)
    for (int b = 0; b < blocks; ++b)
      if (k < data || b >= blocks - longer) block[b][have[b]++] = raw[at++];
  for (int k = 0; k < checks; ++k)
    for (int b = 0; b < blocks; ++b) block[b][have[b]++] = raw[at++];
  for (int b = 0; b < blocks; ++b) {
    for (int k = 0; k < checks; ++k) {
      int sum = 0;
      for (int i = 0; i < have[b]; ++i) sum = times(sum, s_power[k]) ^ block[b][i];
      if (sum) BAD("a block's checks");
    }
    memcpy(all + count, block[b], (size_t)(have[b] - checks));
    count += have[b] - checks;
  }

  // Bytes (0100), how many, they themselves, 0000, and EC 11 EC .. to the end.
  const int length = (all[0] & 15) << 4 | all[1] >> 4;
  if (all[0] >> 4 != 4 || length + 2 > count) BAD("its kind or its length");
  for (int i = 0; i < length; ++i) text[i] = (char)(all[i + 1] << 4 | all[i + 2] >> 4);
  text[length] = 0;
  if (all[length + 1] & 15) BAD("the end of its bytes");
  for (int i = length + 2, pad = 0xEC; i < count; ++i, pad ^= 0xEC ^ 0x11)
    if (all[i] != pad) BAD("what fills it up");
#undef BAD
  return text;
}

static uint32_t s_seed = 69;
static int any(int of) {  // the same ones everywhere
  s_seed = s_seed * 1664525u + 1013904223u;
  return (int)((s_seed >> 16) % (uint32_t)of);
}

static uint32_t s_digest = 2166136261u;
static QrCode s_code;
static void check(const char* text, int version) {
  const int length = (int)strlen(text);
  memset(&s_code, 0xAA, sizeof s_code);
  const int made = qr_encode(&s_code, text);
  want("a code for it", made, version > 0);
  want("its modules a side", s_code.size, version ? 17 + 4 * version : 0);
  s_digest = (s_digest ^ (uint32_t)s_code.size) * 16777619u;
  if (!made || !version) return;
  for (int i = 0; i < s_code.size; ++i)
    for (int j = 0; j < s_code.size; ++j) s_digest = (s_digest ^ s_code.dark[i][j]) * 16777619u;
  const char *why = "", *got = read_code(&s_code, &why);
  if (got && !strcmp(got, text)) return;
  if (++s_failed <= 20) printf("FAIL %d bytes, version %d: %s\n", length, version, got ? "other bytes" : why);
}

static void lengths(void) {
  for (int n = 0; n <= 183; ++n) {
    int version = 1;
    while (version < 10 && BYTES[version] < n) ++version;
    char text[200] = "";
    for (int kind = 0; kind < 6; ++kind) {
      for (int i = 0; i < n; ++i) text[i] = (char)(kind == 0 ? 'a' : kind == 1 ? 0xFF : kind == 2 ? 1 + any(255) : ' ' + any(95));
      check(text, version % 10);
    }
  }
}

#define PAGE "https://sso.ourtaiko.org/game/authorize/?code=%s&lang=%s"
static void sign_in_pages(void) {
  static const char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  static const struct { const char* lang; int version; } IN[3] = {{"zh-Hans", 5}, {"en", 4}, {"ja", 4}};
  for (int l = 0; l < 3; ++l) {
    char text[200], code[9] = "ABCD2345";
    for (int k = 0; k < 400; ++k) {
      snprintf(text, sizeof text, PAGE, code, IN[l].lang);
      check(text, IN[l].version);
      for (int i = 0; i < 8; ++i) code[i] = LETTERS[k < 36 ? (k + i) % 36 : any(36)];
    }
  }
}

// ---- panel_qr ----
static const float* pixel(int x, int y) { return (const float*)gfx_soft_pixels() + ((size_t)y * OTPV_SCREEN_W + (size_t)x) * 3; }
static int same(const float* a, const float* b) { return !memcmp(a, b, 3 * sizeof *a); }

// `module`: how many pixels one has to be.
static void shown(const char* text, float left, float top, float size, int module) {
  char what[120];
  snprintf(what, sizeof what, "%.30s at %g, %g, %g", text, (double)left, (double)top, (double)size);
  QrCode qr;
  qr_encode(&qr, text);
  const int n = qr.size, before = s_failed;
  int x0 = 0, y0 = 0;
  for (int faded = 0; faded < 2; ++faded) {
    gfx_soft_clear(OTPV_RGB(30, 60, 90));
    panel_qr(left, top, size, &qr, faded ? 0.5f : 1.0f);
    if (!faded) {  // the first finder's corner
      const float none[3] = {0, 0, 0};
      for (int at = 0; at < OTPV_SCREEN_W * OTPV_SCREEN_H && !x0; ++at)
        if (same(pixel(at % OTPV_SCREEN_W, at / OTPV_SCREEN_W), none)) x0 = at % OTPV_SCREEN_W, y0 = at / OTPV_SCREEN_W;
      const float l = (float)x0 - DSX(left), t = (float)y0 - DSY(top), all = DSW(size) - (float)(n * module);
      want(what, fabsf(all - 2 * l) <= 1 && fabsf(all - 2 * t) <= 1, 1);  // in the middle
    }
    float dark[3], light[3];
    memcpy(dark, pixel(x0, y0), sizeof dark);
    memcpy(light, pixel(x0 - 1, y0), sizeof light);
    want(what, dark[0] < light[0] && (faded || light[0] == 1), 1);
    int others = 0;
    for (int y = -4 * module; y < (n + 4) * module; ++y)
      for (int x = -4 * module; x < (n + 4) * module; ++x) {
        const int in = x >= 0 && y >= 0 && x < n * module && y < n * module;
        others += !same(pixel(x0 + x, y0 + y), in && qr.dark[y / module][x / module] ? dark : light);
      }
    want(what, others, 0);
  }
  if (s_failed > before) printf("  (%d modules, the first at %d, %d)\n", n, x0, y0);
}

int main(void) {
  for (int i = 0, x = 1; i < 255; ++i, x = x & 128 ? (x << 1) ^ 0x11D : x << 1) {
    s_power[i] = s_power[i + 255] = (uint8_t)x;
    s_log[x] = i;
  }
  lengths();
  sign_in_pages();
  for (int mask = 0; mask < 8; ++mask) want("a mask that is met", s_masks[mask] > 0, 1);
  want("the codes that QrCode.cs makes of the same texts", s_digest == 0x82621A30u, 1);

  char page[3][200];
  for (int l = 0; l < 3; ++l) snprintf(page[l], sizeof page[l], PAGE, "ABCD2345", l == 0 ? "zh-Hans" : l == 1 ? "en" : "ja");
  shown(page[0], 786, 300, 388, 4);
  shown(page[0], 740, 276, 440, 4);
  shown(page[0], 740, 276, 462, 5);
  shown(page[0], 740, 276, 461, 4);
  shown(page[0], 741, 277, 372, 4);
  shown(page[0], 741, 277, 371, 3);
  shown(page[1], 786, 300, 388, 4);
  shown(page[2], 740, 276, 440, 5);
  shown(about_url(ABOUT_GITHUB), 740, 276, 440, 5);  // page_card_draw's
  shown(about_url(ABOUT_FEEDBACK), 740, 276, 440, 5);
  char longest[181] = "";
  memset(longest, 'a', 180);
  shown(longest, 13, 15, 500, 4);
  shown(longest, 740, 276, 134, 1);

  printf("masks met:");
  for (int mask = 0; mask < 8; ++mask) printf(" %d", s_masks[mask]);
  printf("\nqr_test: %d failed\n", s_failed);
  return s_failed != 0;
}
