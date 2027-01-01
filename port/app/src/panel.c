#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "lang.h"
#include "text.h"
#include "ui_font.h"

#define CORNER_STEPS 10

void panel_shaded_box(uint32_t shade, float x, float y, float w, float h, float radius, uint32_t color) {
  gfx_shaded_box(shade, DSX(x), DSY(y), DSW(w), DSH(h), DSW(radius), color);
}

void panel_box(float x, float y, float w, float h, float radius, uint32_t color) {
  gfx_round_rect(DSX(x), DSY(y), DSW(w), DSH(h), DSW(radius), color);
}

// The band between two closed outlines of the same number of points.
static void band(const float* outer, const float* inner, int points, uint32_t color) {
  float xy[4 * (CORNER_STEPS + 1) * 12];
  int n = 0;
  for (int i = 0; i < points; ++i) {
    const int k = (i + 1) % points;
    const float* quad[6] = {outer + 2 * i, outer + 2 * k, inner + 2 * i, inner + 2 * i, outer + 2 * k, inner + 2 * k};
    for (int v = 0; v < 6; ++v) {
      xy[n++] = quad[v][0];
      xy[n++] = quad[v][1];
    }
  }
  gfx_solid_tris(xy, n / 2, color);
}

void panel_rim(float x, float y, float w, float h, float radius, uint32_t color) {
  const float r = DSW(fminf(radius, fminf(w, h) * 0.5f)), thick = DSW(radius) * 14.0f / 64.0f;
  const float left = DSX(x) + r, right = DSX(x + w) - r, top = DSY(y) + r, bottom = DSY(y + h) - r;
  const float cx[4] = {right, left, left, right}, cy[4] = {bottom, bottom, top, top};
  float outer[8 * (CORNER_STEPS + 1)], inner[8 * (CORNER_STEPS + 1)];
  int n = 0;
  for (int c = 0; c < 4; ++c)
    for (int s = 0; s <= CORNER_STEPS; ++s, ++n) {
      const float a = 1.5707963f * ((float)c + (float)s / CORNER_STEPS), ca = cosf(a), sa = sinf(a);
      outer[2 * n] = cx[c] + ca * r;
      outer[2 * n + 1] = cy[c] + sa * r;
      inner[2 * n] = cx[c] + ca * (r - thick);
      inner[2 * n + 1] = cy[c] + sa * (r - thick);
    }
  band(outer, inner, n, color);
}

static void ellipse(float cx, float cy, float w, float h, float out[2 * 4 * (CORNER_STEPS + 1)]) {
  const int points = 4 * (CORNER_STEPS + 1);
  for (int i = 0; i < points; ++i) {
    const float a = 6.2831853f * (float)i / (float)points;
    out[2 * i] = DSX(cx + w * 0.5f * cosf(a));
    out[2 * i + 1] = DSY(cy + h * 0.5f * sinf(a));
  }
}

void panel_dot(float cx, float cy, float w, float h, uint32_t color) {
  const int points = 4 * (CORNER_STEPS + 1);
  float edge[8 * (CORNER_STEPS + 1)], xy[6 * 4 * (CORNER_STEPS + 1)];
  ellipse(cx, cy, w, h, edge);
  for (int i = 0; i < points; ++i) {
    const int k = (i + 1) % points;
    const float tri[6] = {DSX(cx), DSY(cy), edge[2 * i], edge[2 * i + 1], edge[2 * k], edge[2 * k + 1]};
    memcpy(xy + 6 * i, tri, sizeof tri);
  }
  gfx_solid_tris(xy, 3 * points, color);
}

void panel_ring(float cx, float cy, float w, float h, uint32_t color) {
  float outer[8 * (CORNER_STEPS + 1)], inner[8 * (CORNER_STEPS + 1)];
  ellipse(cx, cy, w * 63.0f / 64.0f, h * 63.0f / 64.0f, outer);
  ellipse(cx, cy, w * 53.0f / 64.0f, h * 53.0f / 64.0f, inner);
  band(outer, inner, 4 * (CORNER_STEPS + 1), color);
}

void panel_stroke(float x, float y, float length, float thick, float degrees, uint32_t color) {
  const float a = degrees * 0.0174532925f, c = cosf(a), s = sinf(a), t = thick * 0.5f;
  const float px[4] = {x - s * t, x + c * length - s * t, x + c * length + s * t, x + s * t};
  const float py[4] = {y + c * t, y + s * length + c * t, y + s * length - c * t, y - c * t};
  static const int order[6] = {0, 1, 2, 0, 2, 3};
  float xy[12];
  for (int i = 0; i < 6; ++i) {
    xy[2 * i] = DSX(px[order[i]]);
    xy[2 * i + 1] = DSY(py[order[i]]);
  }
  gfx_solid_tris(xy, 6, color);
}

void panel_glass(float x, float y, float w, float h, float alpha) {
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, with_alpha(OTPV_RGBA(3, 5, 13, 87), alpha));
  // Glass.shader: the blurred screen under nine tenths of the tint, which the picture has already. Once it is there
  // to the full, nothing of what is behind it has to be drawn.
  const GfxTexture* behind = gfx_glass();
  if (behind) {
    enum { POINTS = 4 * (CORNER_STEPS + 1) };
    const float r = DSW(GLASS_CORNER), left = DSX(x), top = DSY(y), right = DSX(x + w), bottom = DSY(y + h);
    const float cx[4] = {right - r, left + r, left + r, right - r}, cy[4] = {bottom - r, bottom - r, top + r, top + r};
    const float ku = (float)gfx_texture_width(behind) / OTPV_SCREEN_W, kv = (float)gfx_texture_height(behind) / OTPV_SCREEN_H;
    float edge[2 * POINTS], xy[6 * POINTS], uv[6 * POINTS];
    for (int i = 0; i < POINTS; ++i) {
      const int c = i / (CORNER_STEPS + 1);
      const float a = 1.5707963f * ((float)c + (float)(i % (CORNER_STEPS + 1)) / CORNER_STEPS);
      edge[2 * i] = cx[c] + cosf(a) * r;
      edge[2 * i + 1] = cy[c] + sinf(a) * r;
    }
    for (int i = 0; i < POINTS; ++i) {
      const int k = (i + 1) % POINTS;
      const float tri[6] = {(left + right) * 0.5f, (top + bottom) * 0.5f, edge[2 * i], edge[2 * i + 1], edge[2 * k], edge[2 * k + 1]};
      for (int j = 0; j < 6; ++j) {
        xy[6 * i + j] = tri[j];
        uv[6 * i + j] = tri[j] * (j & 1 ? kv : ku);
      }
    }
    gfx_texture_draw_tris(behind, xy, uv, 3 * POINTS, white_a(alpha));
  } else {
    panel_box(x, y, w, h, GLASS_CORNER, with_alpha(GFX_GLASS_TINT, alpha));
  }
  panel_rim(x, y, w, h, GLASS_CORNER, with_alpha(GLASS_RIM, alpha));
}

void panel_text_left(float x, float cy, float size, float max_w, uint32_t col, const char* s) {
  if (!s || !*s) return;
  float w = sel_text_width(size, s);
  if (max_w > 0 && w > max_w) {
    size *= max_w / w;
    w = max_w;
  }
  sel_text_c(x + w * 0.5f, cy, size, col, 0, s);
}

#define LINE_PITCH (81.75f / 64.0f)  // PangWa SDF's line height

static int wrap(int draws, float cx, float top, float size, float max_w, uint32_t col, int outline, const char* s) {
  const float pitch = size * LINE_PITCH;
  char line[256];
  int used = 0, lines = 0;
  float width = 0;
  int space = 0;  // where the line's last word begins, 0 without one
  const int by_words = lang_now() == LANG_EN;
  if (!s) return 0;
  const int face = ui_font_pick(s);
  while (*s) {
    int n = 1;
    while ((s[n] & 0xC0) == 0x80) ++n;
    char one[8] = {0};
    memcpy(one, s, (size_t)(n < 7 ? n : 7));
    const float w = text_width_in(face, size, one);
    if (*s == '\n' || (used && width + w > max_w) || used + n >= (int)sizeof line) {
      const int within = by_words && (unsigned char)*s < 0x80 && *s != '\n' && *s != ' ' && space;  // a word: it goes on whole
      if (within) s -= used - space;
      line[within ? space : used] = 0;
      if (draws) sel_text_c(cx, top + pitch * ((float)lines + 0.5f), size, col, outline, line);
      ++lines;
      used = space = 0;
      width = 0;
      if (*s == '\n' || (by_words && *s == ' ')) { ++s; continue; }
      if (within) continue;
    }
    memcpy(line + used, s, (size_t)n);
    used += n;
    width += w;
    s += n;
    if (one[0] == ' ') space = used;
    else if (n > 1) space = 0;
  }
  if (used) {
    line[used] = 0;
    if (draws) sel_text_c(cx, top + pitch * ((float)lines + 0.5f), size, col, outline, line);
    ++lines;
  }
  return lines;
}

int panel_text_wrap(float cx, float top, float size, float max_w, uint32_t col, int outline, const char* s) {
  return wrap(1, cx, top, size, max_w, col, outline, s);
}

float panel_text_height(float size, float max_w, const char* s) { return size * LINE_PITCH * (float)wrap(0, 0, 0, size, max_w, 0, 0, s); }

// What a phone reads is pixels: each module is the same whole number of them, where at 3.1 one in ten would be a third
// wider. 3 pixels a side are left to the round corners, which would cut into the quiet zone.
void panel_qr(float left, float top, float size, const QrCode* qr, float alpha) {
  panel_box(left, top, size, size, 20, with_alpha(WHITE, alpha));
  const int n = qr->size, module = (int)(DSW(size) - 6) / (n + 8);
  const float rest = (DSW(size) - (float)(module * n)) * 0.5f;
  const float x0 = floorf(DSX(left) + rest + 0.5f), y0 = floorf(DSY(top) + rest + 0.5f);
  uint64_t dark[QR_MAX_SIZE] = {0};  // a bit a module, until it is drawn
  for (int row = 0; row < n; ++row)
    for (int k = 0; k < n; ++k) dark[row] |= (uint64_t)qr->dark[row][k] << k;
  // A run goes down as far as the rows have all of it, for a fifth fewer rectangles. None lies on another: that would
  // show while the code fades in.
  for (int row = 0; row < n; ++row)
    while (dark[row]) {
      const int from = __builtin_ctzll(dark[row]), wide = __builtin_ctzll(~(dark[row] >> from));
      const uint64_t run = ((1ull << wide) - 1) << from;
      int end = row;
      while (end < n && (dark[end] & run) == run) dark[end++] ^= run;
      gfx_rect(x0 + (float)(module * from), y0 + (float)(module * row), (float)(module * wide), (float)(module * (end - row)),
               with_alpha(OTPV_RGB(0, 0, 0), alpha));
    }
}

int panel_hit(int x, int y, float left, float top, float w, float h) {
  return (float)x >= left && (float)x < left + w && (float)y >= top && (float)y < top + h;
}
