#include "curtain.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "menu_clips.h"
#include "skin.h"
#include "ui_font.h"

#define PICTURE(name) "global/rainbow_transition/" name ".png"
// curtain_bake.py: each star in a cell of its own, and where the hint is written
#define STAR_CELL 56
#define HINT_X 316
#define HINT_Y 80
#define HINT_W 328
#define HINT_H 78

// SongTransition.Stars: centre x, centre y, scale of 128
static const float STARS[11][3] = {
    {209.75f, 542.55f, 0.59998f},  {92.35f, 283.00f, 0.47829f},   {154.20f, 330.75f, 0.26784f},
    {292.35f, 246.35f, 0.44998f},  {1259.00f, 201.85f, 0.78998f}, {1845.70f, 228.45f, 0.37422f},
    {1791.70f, 268.40f, 0.24998f}, {1388.50f, 664.80f, 0.44713f}, {1821.20f, 423.20f, 0.56000f},
    {1472.00f, 607.70f, 0.25038f}, {552.60f, 628.95f, 0.74998f}};

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// ---------------------------------------------------------------- texts
// TextMesh Pro's mobile SDF shader with the UI faces' outline material (UiFonts/*SDF Outline.mat): the
// glyph in its colour, black for SkinUi.OutlineWidth of an em around it, both edges 1 / 0.7071 pixels
// soft. A text is one picture, so that its outline does not show through its letters as it fades.
#define OUTLINE_EM 0.125f
#define EDGE 0.70710678f

typedef struct {
  char text[256];
  int error;
  GfxTexture* tex;
  int x, y;  // on the screen
} TextPicture;
static TextPicture g_title, g_subtitle, g_status;

static uint32_t next_char(const char** at) {
  const uint8_t* p = (const uint8_t*)*at;
  uint32_t c = *p++;
  if (c >= 0xC0) {
    c &= c < 0xE0 ? 0x1F : c < 0xF0 ? 0x0F : 0x07;
    while ((*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3Fu);
  }
  *at = (const char*)p;
  return c;
}

// Lays one glyph over what `ink` holds: how much of the text's own colour, and how much of anything.
static void lay_glyph(const GfxGlyph* g, int gx, int gy, float outline, float (*ink)[2], int w, int h) {
  const int m = (int)ceilf(outline + 1.5f), bw = g->w + 2 * m, bh = g->h + 2 * m;
  const int side = 2 * m + 1;
  float* far = (float*)malloc((size_t)(bw * bh + side * side) * sizeof *far);  // pixels outside the glyph's edge
  if (!far) return;
  float* reach = far + bw * bh;  // from one pixel to those about it
  for (int i = 0; i < side * side; ++i) reach[i] = sqrtf((float)((i % side - m) * (i % side - m) + (i / side - m) * (i / side - m)));
  for (int i = 0; i < bw * bh; ++i) far[i] = 1e9f;
#define COVER(x, y) ((x) < 0 || (y) < 0 || (x) >= g->w || (y) >= g->h ? 0.0f : (float)g->cover[(y) * g->w + (x)] / 255.0f)
  for (int y = 0; y < g->h; ++y)
    for (int x = 0; x < g->w; ++x) {
      const float c = COVER(x, y);
      if (c <= 0) continue;
      float* own = &far[(y + m) * bw + x + m];
      if (c < 1) {
        *own = 0.5f - c;
      } else {
        float in = 2;
        int bare = 0;  // clear pixels about it; with none, one of the partly covered is nearer to any
        for (int k = 0; k < 9; ++k) {
          const float n = COVER(x + k % 3 - 1, y + k / 3 - 1);
          bare |= n <= 0;
          if (n < 1) in = fminf(in, (k & 1 ? 1.0f : 1.41421356f) + n - 0.5f);
        }
        *own = -in;
        if (!bare) continue;
      }
      for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
          float* at = &far[(y + j) * bw + x + i];
          const float d = reach[j * side + i] + 0.5f - c;
          if (d < *at && COVER(x + i - m, y + j - m) <= 0) *at = d;
        }
    }
#undef COVER
  for (int y = 0; y < bh; ++y)
    for (int x = 0; x < bw; ++x) {
      const int tx = gx + g->left - m + x, ty = gy + g->top - m + y;
      if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
      const float all = clamp01(0.5f + EDGE * (outline - far[y * bw + x])), own = clamp01(0.5f - EDGE * far[y * bw + x]);
      float* o = ink[ty * w + tx];
      o[0] = own * all + o[0] * (1 - all);
      o[1] = all + o[1] * (1 - all);
    }
  free(far);
}

static void text_free(TextPicture* t) {
  gfx_texture_free(t->tex);
  memset(t, 0, sizeof *t);
}

// Writes `text` about (cx, cy); a text wider than `max_w` is smaller, in proportion.
static void text_make(TextPicture* t, const char* text, int error, float cx, float cy, float size, float max_w) {
  if (!text) text = "";
  if (!strncmp(t->text, text, sizeof t->text - 1) && t->error == error) return;
  text_free(t);
  snprintf(t->text, sizeof t->text, "%s", text);
  t->error = error;
  gfx_set_font(ui_font_pick(t->text));
  float px = size * 0.5f, width = 0;
  GfxGlyph g;
  for (const char* p = t->text; *p;) width += gfx_glyph_advance(next_char(&p), px);
  if (width <= 0) return;
  const float fit = fminf(1, DSW(max_w) / width);
  px *= fit;
  width *= fit;
  const float outline = OUTLINE_EM * px, left = DSX(cx) - width * 0.5f;
  // the middle of the line lies halfway between the face's ascent and descent
  const int face = ui_font_pick(t->text);
  const float base = DSY(cy) + px * (GFX_FONT_BASELINE(face) - 0.5f);
  const int margin = (int)ceilf(outline + px * 0.5f) + 2;
  t->x = (int)floorf(left) - margin;
  t->y = (int)floorf(base - px * 1.2f) - margin;
  const int w = (int)ceilf(width) + 2 * margin + 1, h = (int)ceilf(px * 1.7f) + 2 * margin;
  float(*ink)[2] = (float(*)[2])calloc((size_t)(w * h), sizeof *ink);
  uint32_t* px32 = (uint32_t*)malloc((size_t)(w * h) * 4);
  float pen = left;
  for (const char* p = t->text; ink && px32 && *p;) {
    const float ox = floorf(pen), oy = floorf(base);
    if (gfx_glyph(next_char(&p), px, pen - ox, base - oy, &g)) {
      if (g.cover) lay_glyph(&g, (int)ox - t->x, (int)oy - t->y, outline, ink, w, h);
      pen += g.advance;
    }
    free(g.cover);
  }
  if (ink && px32) {
    // SongLoadingScene: Color(1, 0.35, 0.35) for an error
    const float light = error ? 0.100481f : 1.0f;  // 0.35 as light
    for (int i = 0; i < w * h; ++i) {
      const float a = ink[i][1], own = a > 0 ? ink[i][0] / a : 0;
      float v[2] = {own, own * light};
      for (int k = 0; k < 2; ++k) v[k] = v[k] <= 0.0031308f ? v[k] * 12.92f : 1.055f * powf(v[k], 1 / 2.4f) - 0.055f;
      const uint32_t r = (uint32_t)(v[0] * 255 + 0.5f), o = (uint32_t)(v[1] * 255 + 0.5f);
      px32[i] = OTPV_RGBA(r, o, o, (uint32_t)(a * 255 + 0.5f));
    }
    t->tex = gfx_texture_create(px32, w, h);
  }
  free(px32);
  free(ink);
}

static void text_draw(const TextPicture* t, float alpha) {
  if (t->tex) gfx_texture_draw(t->tex, (float)t->x, (float)t->y, (float)gfx_texture_width(t->tex), (float)gfx_texture_height(t->tex), white_a(alpha));
}

int curtain_load(const char* title, const char* subtitle) {
  static const char* const PICTURES[] = {PICTURE("rainbow_bg_top"), PICTURE("rainbow_bg"), PICTURE("glow"), PICTURE("stars"),
                                         PICTURE("chara_left"), PICTURE("chara_right"), PICTURE("band"), PICTURE("hint")};
  static int step;
  const int pictures = (int)(sizeof PICTURES / sizeof *PICTURES);
  if (step == 0) curtain_status("", 0);
  if (step < pictures) skin_get(PICTURES[step]);
  else if (step == pictures) text_make(&g_title, title, 0, 960, 382, 64, 1920);
  else if (step == pictures + 1) text_make(&g_subtitle, subtitle, 0, 960, 462, 40, 1920);
  else {
    step = 0;
    return 0;
  }
  ++step;
  return 1;
}

void curtain_status(const char* text, int error) { text_make(&g_status, text, error, 960, 524, 34, 1600); }

const char* curtain_status_text(void) { return g_status.text; }

void curtain_free(void) {
  text_free(&g_title);
  text_free(&g_subtitle);
  text_free(&g_status);
  gfx_glyph_done();
  skin_evict(PICTURE(""));
}

// ---------------------------------------------------------------- the clip
// SongTransition.ShowTime: the frame of loading_song.
static float frame_at(float t, int opening) {
  t = fmaxf(0, fminf(CURTAIN_SEC, t));
  return opening ? 60 + 49 * t / CURTAIN_SEC : 5 + 50 * t / CURTAIN_SEC;
}

int curtain_covers(float t, int opening) {
  const float f = frame_at(t, opening);
  return f >= 35 && f <= 78;
}

static void picture(const char* rel, float x, float y, float alpha) {
  GfxTexture* t = skin_get(rel);
  if (t && alpha > 0.002f) gfx_texture_draw(t, x, y, (float)gfx_texture_width(t), (float)gfx_texture_height(t), white_a(alpha));
}

static void half(float left, float cx, float sx) {
  GfxTexture* t = skin_get(PICTURE("rainbow_bg_top"));
  gfx_texture_smooth(t);
  gfx_texture_draw_uv(t, left, 0, 480, 540, DSX(cx - 480 * sx), DSY(0), DSW(960 * sx), 540, WHITE);
}

// SongTransition.Show, layer by layer.
void curtain_draw(float t, int opening) {
  const float f = frame_at(t, opening);
  const float info = opening ? clamp01(1 - fmaxf(0, t) / 0.133f) : clamp01((t - 0.266f) / 0.266f);
  const float don = lumen_sample(&otpv_load_don_a, f, 0), katsu = lumen_sample(&otpv_load_katsu_a, f, 0);
  const int covers = curtain_covers(t, opening);
  if (!covers) {
    half(0, lumen_sample(&otpv_load_left_tx, f, 0), lumen_sample(&otpv_load_left_sx, f, 0));
    half(480, lumen_sample(&otpv_load_right_tx, f, 0), lumen_sample(&otpv_load_right_sx, f, 0));
    if (info <= 0.002f && don <= 0.002f && katsu <= 0.002f && !g_status.tex) return;
  }
  gfx_linear_begin(!covers);
  if (covers) picture(PICTURE("rainbow_bg"), 0, DSY(0), 1);
  gfx_set_blend(GFX_BLEND_ADD);
  picture(PICTURE("glow"), 0, DSY(568), lumen_sample(&otpv_load_glow_a, f, 0));
  gfx_set_blend(GFX_BLEND_ALPHA);
  GfxTexture* stars = skin_get(PICTURE("stars"));
  const float shine = lumen_sample(&otpv_load_stars_a, f, 0);
  for (int i = 0; stars && shine > 0.002f && i < 11; ++i) {
    const float side = 128 * STARS[i][2];
    gfx_texture_draw_uv(stars, 0, (float)(i * STAR_CELL), STAR_CELL, STAR_CELL, floorf(DSX(STARS[i][0] - side * 0.5f)),
                        floorf(DSY(STARS[i][1] - side * 0.5f)), STAR_CELL, STAR_CELL, white_a(shine));
  }
  picture(PICTURE("chara_left"), DSX(lumen_sample(&otpv_load_don_tx, f, 0) - 280), DSY(lumen_sample(&otpv_load_don_ty, f, 0) - 280),
          don);
  picture(PICTURE("chara_right"), DSX(lumen_sample(&otpv_load_katsu_tx, f, 0) - 280),
          DSY(lumen_sample(&otpv_load_katsu_ty, f, 0) - 280), katsu);
  if (info > 0.002f) {
    // the band opens (0.25 -> 1 wide) and squashes shut (-> 1.5 wide, 0.1 high)
    const float w = 1600 * (opening ? 1.5f - 0.5f * info : 0.25f + 0.75f * info), h = 256 * (opening ? 0.1f + 0.9f * info : 1);
    GfxTexture* band = skin_get(PICTURE("band"));
    if (band) gfx_texture_draw(band, DSX(960 - w * 0.5f), DSY(400 - h * 0.5f), DSW(w), DSH(h), white_a(info));
    picture(PICTURE("hint"), HINT_X, DSY(568) + HINT_Y, info);
    text_draw(&g_title, info);
    text_draw(&g_subtitle, info);
  }
  text_draw(&g_status, 1);  // it does not fade
  gfx_linear_end();
}
