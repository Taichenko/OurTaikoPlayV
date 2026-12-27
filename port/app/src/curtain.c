#include "curtain.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"
#include "lang.h"
#include "menu_clips.h"
#include "skin.h"
#include "text.h"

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

static struct Line {
  char text[256];
  float cy, size, max_w;
  int error;
} g_title = {.cy = 382, .size = 64, .max_w = 1920}, g_subtitle = {.cy = 462, .size = 40, .max_w = 1920},
  g_status = {.cy = 524, .size = 34, .max_w = 1600};

static void line_set(struct Line* l, const char* text, int error) {
  snprintf(l->text, sizeof l->text, "%s", text ? text : "");
  l->error = error;
}

// About x 960; a text wider than its room is smaller, in proportion. SongLoadingScene: Color(1, 0.35, 0.35)
// for an error.
static float line_px(const struct Line* l, const char* text) { return l->size * 0.5f * fminf(1, l->max_w / fmaxf(1, text_width(l->size, text))); }
static void line_draw(const struct Line* l, float alpha) {
  const float px = line_px(l, l->text);
  text_draw(DSX(960) - text_width(px, l->text) * 0.5f, DSY(l->cy), px, with_alpha(l->error ? OTPV_RGB(255, 89, 89) : WHITE, alpha), 1, l->text);
}

int curtain_ahead(const char* title, const char* subtitle) {
  return text_ahead(line_px(&g_title, title), 1, title) & text_ahead(line_px(&g_subtitle, subtitle), 1, subtitle);
}

int curtain_status_ahead(const char* text) { return text_ahead(g_status.size * 0.5f, 1, text); }  // one that fits

int curtain_load(const char* title, const char* subtitle, int wait) {
  static const char* const PICTURES[] = {PICTURE("rainbow_bg_top"), PICTURE("rainbow_bg"), PICTURE("glow"), PICTURE("stars"),
                                         PICTURE("chara_left"), PICTURE("chara_right"), PICTURE("band"), PICTURE("hint")};
  static int step;
  const int pictures = (int)(sizeof PICTURES / sizeof *PICTURES);
  static const char* const STATES[] = {N_("正在检查服务器…"), N_("等待中"), N_("校验中"), N_("已缓存"), NC_("file", "完成")};  // online_prepare's
  if (step == 0) curtain_status("", 0);
  curtain_ahead(title, subtitle);
  for (int i = 0; i < 5; ++i) curtain_status_ahead(trc(STATES[i]));
  curtain_status_ahead(tr("谱面 %s　音频 %s"));
  curtain_status_ahead(tr("正在加载音频…"));
  curtain_status_ahead("0123456789.%(/)KMB");
  // Those that are there already are in use, or the later ones would put them out again where memory is short.
  for (int i = 0; i < step && i < pictures && !wait; ++i) skin_want(PICTURES[i]);
  if (step < pictures && !wait && !skin_want(PICTURES[step])) return -1;
  if (step < pictures) {
    const int patient = skin_patient(0);
    skin_get(PICTURES[step]);
    skin_patient(patient);
  } else {
    line_set(&g_title, title, 0);
    line_set(&g_subtitle, subtitle, 0);
    step = 0;
    return 0;
  }
  ++step;
  return 1;
}

void curtain_status(const char* text, int error) { line_set(&g_status, text, error); }

const char* curtain_status_text(void) { return g_status.text; }

void curtain_free(void) {
  line_set(&g_title, "", 0);
  line_set(&g_subtitle, "", 0);
  line_set(&g_status, "", 0);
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
  gfx_texture_draw_uv(t, left, 0, 480, 540, DSX(cx - 480 * sx), DSY(0), DSW(960 * sx), 540, WHITE);
}

// SongTransition.InfoAlpha
float curtain_info(float t, int opening) { return opening ? clamp01(1 - fmaxf(0, t) / 0.133f) : clamp01((t - 0.266f) / 0.266f); }

static int g_hintless;
void curtain_hintless(int on) { g_hintless = on; }

// SongTransition.Show, layer by layer.
void curtain_draw(float t, int opening) {
  const float f = frame_at(t, opening), info = curtain_info(t, opening);
  const float don = lumen_sample(&otpv_load_don_a, f, 0), katsu = lumen_sample(&otpv_load_katsu_a, f, 0);
  const int covers = curtain_covers(t, opening);
  if (!covers) {
    half(0, lumen_sample(&otpv_load_left_tx, f, 0), lumen_sample(&otpv_load_left_sx, f, 0));
    half(480, lumen_sample(&otpv_load_right_tx, f, 0), lumen_sample(&otpv_load_right_sx, f, 0));
  } else {
    picture(PICTURE("rainbow_bg"), 0, DSY(0), 1);
  }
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
    if (!g_hintless) picture(PICTURE("hint"), HINT_X, DSY(568) + HINT_Y, info);
    line_draw(&g_title, info);
    line_draw(&g_subtitle, info);
  }
  text_moving(strchr(g_status.text, '%') != NULL);  // another text with every percent
  line_draw(&g_status, 1);  // it does not fade
  text_moving(0);
  if (covers) {
    gfx_rect(0, 0, OTPV_SCREEN_W, DSY(0), OTPV_RGB(0, 0, 0));
    gfx_rect(0, DSY(1080), OTPV_SCREEN_W, DSY(0), OTPV_RGB(0, 0, 0));
  }
}
