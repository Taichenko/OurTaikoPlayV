// The console's renderer, by a GPU made up on the CPU (fake_gxm.h): that the picture is the one that drawing everything
// in its order gives, with the opaque parts of pictures cut out, sent first and hiding what is under them; and that
// it does not hang on how the GPU rounds what is at one depth. Needs VitaSDK's headers.
#include "fake_gxm.h"

#include "../src/gfx_vita2d.c"

static float in_order[960 * 544][3];

static float any(float from, float to) { return from + (to - from) * (float)rand() / (float)RAND_MAX; }

enum { W = 512, H = 256, SHEETS = 3 };
static uint32_t s_px[SHEETS][W * H];
static GfxTexture *s_cut[SHEETS], *s_whole[SHEETS];  // the same pictures, and nothing known of where these are opaque

static void paint(uint32_t* px, int sheet) {  // opaque shapes with soft edges, on nothing or, the last, on a ground
  for (int i = 0; i < W * H; ++i) px[i] = sheet == SHEETS - 1 ? 0xFF406080u : 0x00FFFFFFu;
  for (int n = 0; n < 6; ++n) {
    const float x = any(60, W - 60), y = any(40, H - 40), r = any(30, 110);
    const uint32_t color = (uint32_t)rand() & 0xFFFFFFu;
    for (int i = 0; i < W * H; ++i) {
      const float a = r - hypotf((float)(i % W) - x, (float)(i / W) - y) + 0.5f;
      if (a > 0 && (a >= 1 || px[i] >> 24 < (uint32_t)(a * 255))) px[i] = color | (uint32_t)(fminf(1, a) * 255) << 24;
    }
  }
}

// One picture of layers: `ordered`, each draw on its own as it comes, else as the game has it.
static void scene(unsigned seed, int ordered) {
  GfxTexture** const sheets = ordered ? s_whole : s_cut;
  srand(seed);
  gfx_vita_begin();
  gfx_rect(0, 0, 960, 544, OTPV_RGB(40, 20, 60));
  for (int i = 0; i < 40; ++i) {
    const int kind = rand() % 8;
    const uint32_t faded = rand() % 3 ? 0xFFFFFFFFu : OTPV_RGBA(255, 255, 255, 1 + rand() % 254);
    const uint32_t color = ((uint32_t)rand() & 0xFFFFFFu) | (rand() % 2 ? 0xFF000000u : 0x78000000u);
    const float x = any(-100, 800), y = any(-60, 440), w = any(100, 600), h = any(60, 300);
    const GfxTexture* tex = sheets[rand() % SHEETS];
    if (kind == 0) gfx_rect(x, y, w, h, color);
    else if (kind == 1) gfx_round_rect(x, y, w, h, 20, color);
    else if (kind == 2) gfx_texture_draw_quad(tex, (float[8]){x, y, x + w, y + 30, x + w - 40, y + h, x - 20, y + h - 10}, (float[8]){0, 0, W, 0, W, H, 0, H}, faded);
    else {
      GfxPiece p[4];
      for (int k = 0; k < 4; ++k) p[k] = (GfxPiece){0, 0, W, H, x + w * (float)k, y, w, h};  // side by side, as in a strip
      if (kind == 3) gfx_set_blend(GFX_BLEND_ADD);
      gfx_texture_draw_pieces(tex, p, 4, faded);
      gfx_set_blend(GFX_BLEND_ALPHA);
    }
    if (ordered) flush();
  }
  gfx_vita_end();
}

static float value(float light) { return 255 * (light <= 0.0031308f ? light * 12.92f : 1.055f * powf(light, 1 / 2.4f) - 0.055f); }

static int unlike(const char* what, unsigned seed) {
  int n = 0;
  float most = 0;
  for (int i = 0; i < 960 * 544; ++i) {
    float d = 0;
    for (int k = 0; k < 3; ++k)
      if (gxm_picture[i][k] != in_order[i][k]) d = fmaxf(d, fabsf(value(gxm_picture[i][k]) - value(in_order[i][k])));
    most = fmaxf(most, d);
    n += d > 14;  // an alpha of 254 is taken for opaque (gfx_cover.h): on white, 13 values of a black
  }
  printf("scene %u, %s: %d pixels are others, by up to %.1f\n", seed, what, n, (double)most);
  return n;
}

int main(void) {
  gfx_vita_init();
  for (int i = 0; i < SHEETS; ++i) {
    paint(s_px[i], i);
    s_whole[i] = gfx_texture_create(s_px[i], W, H);
    s_cut[i] = gfx_texture_create(s_px[i], W, H);
    gfx_texture_cover(s_cut[i], gfx_cover_of(s_px[i], W, H, 0));
  }
  int bad = 0, equal = 0;
  for (unsigned seed = 1; seed <= 12; ++seed) {
    scene(seed, 1);
    memcpy(in_order, gxm_picture, sizeof in_order);
    scene(seed, 0);
    equal += gxm_equal;
    bad += unlike("as one list", seed);
    gxm_rounds = 1;
    scene(seed, 0);
    bad += unlike("with depths that are rounded", seed);
    gxm_rounds = 0;
    gxm_equal_fails = 1;
    scene(seed, 0);
    bad += unlike("where the same depth does not show", seed);
    gxm_equal_fails = 0;
  }
  printf("%d pixels hang on what is there at the very same depth\n", equal);
  if (!gfx_cover_made) printf("no picture was cut\n");
  return bad || equal || !gfx_cover_made;
}
