#include "gfx.h"

#include <math.h>
#include <psp2/gxm.h>
#include <stdlib.h>
#include <vita2d.h>

// Internal libvita2d GXP shaders and active fragment program slots (verified via arm-vita-eabi-nm).
extern const SceGxmProgram color_v_gxp_start;
extern const SceGxmProgram texture_v_gxp_start;
extern const SceGxmProgram color_f_gxp_start;
extern const SceGxmProgram texture_f_gxp_start;
extern const SceGxmProgram texture_tint_f_gxp_start;
extern SceGxmFragmentProgram* _vita2d_colorFragmentProgram;
extern SceGxmFragmentProgram* _vita2d_textureFragmentProgram;
extern SceGxmFragmentProgram* _vita2d_textureTintFragmentProgram;

static SceGxmShaderPatcherId g_pid_color_f, g_pid_tex_f, g_pid_textint_f;
static int g_blend_ready = 0;
static SceGxmFragmentProgram* g_fp_alpha[3];
static SceGxmFragmentProgram* g_fp_add[3];
static SceGxmFragmentProgram* g_fp_mul[3];

struct GfxTexture {
  vita2d_texture* tex;
  int w;
  int h;
};

static vita2d_pvf* g_pvf = NULL;
static vita2d_font* g_fonts[GFX_FONT_FACES] = {NULL, NULL};
static int g_cur_face = 0;

static void init_blend_programs(void) {
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  if (!patcher) return;
  vita2d_set_blend_mode_add(0);
  g_fp_alpha[0] = _vita2d_colorFragmentProgram;
  g_fp_alpha[1] = _vita2d_textureFragmentProgram;
  g_fp_alpha[2] = _vita2d_textureTintFragmentProgram;

  static const SceGxmBlendInfo k_add = {
      SCE_GXM_COLOR_MASK_ALL,
      SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
      SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE,
      SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
  };
  static const SceGxmBlendInfo k_mul = {
      SCE_GXM_COLOR_MASK_ALL,
      SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
      SCE_GXM_BLEND_FACTOR_DST_COLOR, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE,
  };

  if (sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &g_pid_color_f) < 0) return;
  if (sceGxmShaderPatcherRegisterProgram(patcher, &texture_f_gxp_start, &g_pid_tex_f) < 0) return;
  if (sceGxmShaderPatcherRegisterProgram(patcher, &texture_tint_f_gxp_start, &g_pid_textint_f) < 0) return;

  sceGxmShaderPatcherCreateFragmentProgram(
      patcher, g_pid_color_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &k_add, &color_v_gxp_start, &g_fp_add[0]);
  sceGxmShaderPatcherCreateFragmentProgram(
      patcher, g_pid_tex_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &k_add, &texture_v_gxp_start, &g_fp_add[1]);
  sceGxmShaderPatcherCreateFragmentProgram(
      patcher, g_pid_textint_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &k_add, &texture_v_gxp_start, &g_fp_add[2]);

  sceGxmShaderPatcherCreateFragmentProgram(
      patcher, g_pid_color_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &k_mul, &color_v_gxp_start, &g_fp_mul[0]);
  sceGxmShaderPatcherCreateFragmentProgram(
      patcher, g_pid_tex_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &k_mul, &texture_v_gxp_start, &g_fp_mul[1]);
  sceGxmShaderPatcherCreateFragmentProgram(
      patcher, g_pid_textint_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
      SCE_GXM_MULTISAMPLE_NONE, &k_mul, &texture_v_gxp_start, &g_fp_mul[2]);

  g_blend_ready = (g_fp_add[0] && g_fp_add[1] && g_fp_add[2] &&
                   g_fp_mul[0] && g_fp_mul[1] && g_fp_mul[2]);
}

static void fini_blend_programs(void) {
  if (!g_blend_ready) return;
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  _vita2d_colorFragmentProgram = g_fp_alpha[0];
  _vita2d_textureFragmentProgram = g_fp_alpha[1];
  _vita2d_textureTintFragmentProgram = g_fp_alpha[2];
  for (int i = 0; i < 3; ++i) {
    if (g_fp_add[i]) { sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_add[i]); g_fp_add[i] = NULL; }
    if (g_fp_mul[i]) { sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_mul[i]); g_fp_mul[i] = NULL; }
  }
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_color_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_tex_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_textint_f);
  g_blend_ready = 0;
}

void gfx_font_load(int face, const char* path) {
  if (face < 0 || face >= GFX_FONT_FACES || !path) return;
  if (g_fonts[face]) { vita2d_free_font(g_fonts[face]); g_fonts[face] = NULL; }
  g_fonts[face] = vita2d_load_font_file(path);
}

void gfx_set_font(int face) {
  if (face >= 0 && face < GFX_FONT_FACES) g_cur_face = face;
}

int gfx_font_loaded(int face) {
  return (face >= 0 && face < GFX_FONT_FACES && g_fonts[face] != NULL) ? 1 : 0;
}

void gfx_vita_init(void) {
  vita2d_init();
  vita2d_set_clear_color(OTPV_RGB(18, 22, 42));
  init_blend_programs();
  g_pvf = vita2d_load_default_pvf();
}

void gfx_vita_fini(void) {
  fini_blend_programs();
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    if (g_fonts[i]) { vita2d_free_font(g_fonts[i]); g_fonts[i] = NULL; }
  }
  if (g_pvf) {
    vita2d_free_pvf(g_pvf);
    g_pvf = NULL;
  }
  vita2d_fini();
}

void gfx_vita_begin(void) {
  vita2d_start_drawing();
  vita2d_clear_screen();
}

void gfx_vita_end(void) {
  vita2d_disable_clipping();
  vita2d_end_drawing();
  vita2d_swap_buffers();
}

static uint32_t lerp_color(uint32_t a, uint32_t b, float t) {
  const float ar = (float)(a & 0xFF), ag = (float)((a >> 8) & 0xFF);
  const float ab = (float)((a >> 16) & 0xFF), aa = (float)((a >> 24) & 0xFF);
  const float br = (float)(b & 0xFF), bg = (float)((b >> 8) & 0xFF);
  const float bb = (float)((b >> 16) & 0xFF), ba = (float)((b >> 24) & 0xFF);
  return OTPV_RGBA((uint32_t)(ar + (br - ar) * t), (uint32_t)(ag + (bg - ag) * t),
                   (uint32_t)(ab + (bb - ab) * t), (uint32_t)(aa + (ba - aa) * t));
}

void gfx_rect(float x, float y, float w, float h, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  vita2d_draw_rectangle(x, y, w, h, color);
}

void gfx_rect_outline(float x, float y, float w, float h, float thick, uint32_t color) {
  gfx_rect(x, y, w, thick, color);
  gfx_rect(x, y + h - thick, w, thick, color);
  gfx_rect(x, y + thick, thick, h - thick * 2.0f, color);
  gfx_rect(x + w - thick, y + thick, thick, h - thick * 2.0f, color);
}

void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  if (r <= 0.5f) { gfx_rect(x, y, w, h, color); return; }
  if (r > w * 0.5f) r = w * 0.5f;
  if (r > h * 0.5f) r = h * 0.5f;
  // Single non-overlapping triangle fan so translucent fills never double-blend at corners.
  const int seg = 8;
  const int count = (seg + 1) * 4;
  vita2d_color_vertex* v = (vita2d_color_vertex*)vita2d_pool_memalign(
      (unsigned int)count * sizeof(vita2d_color_vertex), sizeof(vita2d_color_vertex));
  if (!v) { gfx_rect(x, y, w, h, color); return; }
  const float cx[4] = {x + w - r, x + r, x + r, x + w - r};
  const float cy[4] = {y + h - r, y + h - r, y + r, y + r};
  const float a0[4] = {0.0f, 1.5707963f, 3.1415926f, 4.7123890f};
  int idx = 0;
  for (int c = 0; c < 4; ++c) {
    for (int s = 0; s <= seg; ++s) {
      const float a = a0[c] + (1.5707963f * (float)s / (float)seg);
      v[idx].x = cx[c] + cosf(a) * r;
      v[idx].y = cy[c] + sinf(a) * r;
      v[idx].z = 0.5f;
      v[idx].color = color;
      ++idx;
    }
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, (size_t)count);
}

void gfx_circle(float cx, float cy, float r, uint32_t color) {
  if (r <= 0.0f) return;
  vita2d_draw_fill_circle(cx, cy, r, color);
}

void gfx_circle_outline(float cx, float cy, float r, float thick, uint32_t color) {
  if (r <= 0.0f || thick <= 0.0f) return;
  const int segs = 36;
  const float inner = (r - thick > 0.0f) ? (r - thick) : 0.0f;
  const float step = 6.283185307f / (float)segs;
  for (int i = 0; i < segs; ++i) {
    const float a0 = (float)i * step;
    const float a1 = a0 + step;
    const float c0 = cosf(a0), s0 = sinf(a0);
    const float c1 = cosf(a1), s1 = sinf(a1);
    const float ix0 = cx + c0 * inner, iy0 = cy + s0 * inner;
    const float ox0 = cx + c0 * r, oy0 = cy + s0 * r;
    const float ix1 = cx + c1 * inner, iy1 = cy + s1 * inner;
    const float ox1 = cx + c1 * r, oy1 = cy + s1 * r;
    vita2d_draw_line(ox0, oy0, ox1, oy1, color);
    if (thick > 1.5f) {
      vita2d_draw_line(ix0, iy0, ix1, iy1, color);
      const float mid = (r + inner) * 0.5f;
      vita2d_draw_line(cx + c0 * mid, cy + s0 * mid, cx + c1 * mid, cy + s1 * mid, color);
    }
    if (thick > 3.5f) {
      const float m1 = inner + thick * 0.25f, m2 = inner + thick * 0.75f;
      vita2d_draw_line(cx + c0 * m1, cy + s0 * m1, cx + c1 * m1, cy + s1 * m1, color);
      vita2d_draw_line(cx + c0 * m2, cy + s0 * m2, cx + c1 * m2, cy + s1 * m2, color);
    }
  }
}

void gfx_grad_v(float x, float y, float w, float h, uint32_t top, uint32_t bot, int bands) {
  if (bands < 1) bands = 1;
  const float bh = h / (float)bands;
  for (int i = 0; i < bands; ++i) {
    const float t = (bands == 1) ? 0.0f : (float)i / (float)(bands - 1);
    gfx_rect(x, y + bh * (float)i, w, bh + 1.0f, lerp_color(top, bot, t));
  }
}

void gfx_set_blend(int mode) {
  if (!g_blend_ready) {
    vita2d_set_blend_mode_add(mode == GFX_BLEND_ADD || mode == GFX_BLEND_SCREEN);
    return;
  }
  SceGxmFragmentProgram* const* set = (mode == GFX_BLEND_ADD || mode == GFX_BLEND_SCREEN) ? g_fp_add
                                    : (mode == GFX_BLEND_MULTIPLY) ? g_fp_mul
                                    : g_fp_alpha;
  _vita2d_colorFragmentProgram = set[0];
  _vita2d_textureFragmentProgram = set[1];
  _vita2d_textureTintFragmentProgram = set[2];
}

void gfx_clip(int on, float x, float y, float w, float h) {
  if (!on) {
    vita2d_disable_clipping();
    return;
  }
  int x0 = (int)x, y0 = (int)y, x1 = (int)(x + w), y1 = (int)(y + h);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > OTPV_SCREEN_W) x1 = OTPV_SCREEN_W;
  if (y1 > OTPV_SCREEN_H) y1 = OTPV_SCREEN_H;
  vita2d_enable_clipping();
  vita2d_set_clip_rectangle(x0, y0, x1, y1);
}

void gfx_text(float x, float y, uint32_t color, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  vita2d_font* f = g_fonts[g_cur_face];
  if (f) {
    const unsigned int px = (unsigned int)(scale * 18.0f + 0.5f);
    // vita2d_font_draw_text takes the baseline; our callers pass the top of the em box.
    vita2d_font_draw_text(f, (int)x, (int)(y + (float)px * 0.8f), color, px < 4 ? 4 : px, utf8);
    return;
  }
  if (!g_pvf) return;
  vita2d_pvf_draw_text(g_pvf, (int)x, (int)(y + 15.0f * scale), color, scale, utf8);
}

void gfx_text_shadow(float x, float y, uint32_t color, uint32_t shadow, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  const float off = (scale > 1.2f) ? 2.0f : 1.0f;
  gfx_text(x + off, y + off, shadow, scale, utf8);
  gfx_text(x, y, color, scale, utf8);
}

float gfx_text_width(float scale, const char* utf8) {
  if (!utf8 || !*utf8) return 0.0f;
  vita2d_font* f = g_fonts[g_cur_face];
  if (f) {
    const unsigned int px = (unsigned int)(scale * 18.0f + 0.5f);
    return (float)vita2d_font_text_width(f, px < 4 ? 4 : px, utf8);
  }
  if (!g_pvf) return 0.0f;
  return (float)vita2d_pvf_text_width(g_pvf, scale, utf8);
}

void gfx_text_center(float cx, float y, uint32_t color, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  const float w = gfx_text_width(scale, utf8);
  gfx_text(cx - w * 0.5f, y, color, scale, utf8);
}

void gfx_text_center_shadow(float cx, float y, uint32_t color, uint32_t shadow, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  const float w = gfx_text_width(scale, utf8);
  gfx_text_shadow(cx - w * 0.5f, y, color, shadow, scale, utf8);
}

// ---------------------------------------------------------------- textures
GfxTexture* gfx_texture_load(const char* path) {
  if (!path || !*path) return NULL;
  vita2d_texture* t = vita2d_load_PNG_file(path);
  if (!t) return NULL;
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  g->tex = t;
  g->w = (int)vita2d_texture_get_width(t);
  g->h = (int)vita2d_texture_get_height(t);
  return g;
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  if (tex->tex) vita2d_free_texture(tex->tex);
  free(tex);
}

int gfx_texture_width(const GfxTexture* tex) { return tex ? tex->w : 0; }
int gfx_texture_height(const GfxTexture* tex) { return tex ? tex->h : 0; }

void gfx_texture_draw_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex || !tex->tex || sw == 0.0f || sh <= 0.0f || dw <= 0.0f || dh <= 0.0f) return;
  // vita2d's part_scale takes a scale, not a size; negative sw mirrors horizontally.
  if (sw < 0.0f) {
    vita2d_draw_texture_tint_part_scale(tex->tex, dx + dw, dy, sx + sw, sy, -sw, sh,
                                        -dw / (-sw), dh / sh, tint);
    return;
  }
  vita2d_draw_texture_tint_part_scale(tex->tex, dx, dy, sx, sy, sw, sh,
                                      dw / sw, dh / sh, tint);
}

void gfx_texture_draw(const GfxTexture* tex, float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex) return;
  gfx_texture_draw_uv(tex, 0.0f, 0.0f, (float)tex->w, (float)tex->h, dx, dy, dw, dh, tint);
}

void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8],
                           uint32_t tint) {
  if (!tex || !tex->tex || !xy || !uv || tex->w <= 0 || tex->h <= 0) return;
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)vita2d_pool_memalign(
      4 * sizeof(vita2d_texture_vertex), sizeof(vita2d_texture_vertex));
  if (!v) return;
  const float inv_w = 1.0f / (float)tex->w;
  const float inv_h = 1.0f / (float)tex->h;
  for (int i = 0; i < 4; ++i) {
    v[i].x = xy[2 * i];
    v[i].y = xy[2 * i + 1];
    v[i].z = 0.5f;
    v[i].u = uv[2 * i] * inv_w;
    v[i].v = uv[2 * i + 1] * inv_h;
  }
  vita2d_draw_array_textured(tex->tex, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, 4, tint);
}

void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts,
                           uint32_t tint) {
  if (!tex || !tex->tex || !xy || !uv || tex->w <= 0 || tex->h <= 0 || nverts < 3) return;
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)vita2d_pool_memalign(
      (unsigned int)nverts * sizeof(vita2d_texture_vertex), sizeof(vita2d_texture_vertex));
  if (!v) return;
  const float inv_w = 1.0f / (float)tex->w;
  const float inv_h = 1.0f / (float)tex->h;
  for (int i = 0; i < nverts; ++i) {
    v[i].x = xy[2 * i];
    v[i].y = xy[2 * i + 1];
    v[i].z = 0.5f;
    v[i].u = uv[2 * i] * inv_w;
    v[i].v = uv[2 * i + 1] * inv_h;
  }
  vita2d_draw_array_textured(tex->tex, SCE_GXM_PRIMITIVE_TRIANGLES, v, (unsigned int)nverts,
                             tint);
}

void gfx_solid_tris(const float* xy, int nverts, uint32_t color) {
  if (!xy || nverts < 3) return;
  vita2d_color_vertex* v = (vita2d_color_vertex*)vita2d_pool_memalign(
      (unsigned int)nverts * sizeof(vita2d_color_vertex), sizeof(vita2d_color_vertex));
  if (!v) return;
  for (int i = 0; i < nverts; ++i) {
    v[i].x = xy[2 * i];
    v[i].y = xy[2 * i + 1];
    v[i].z = 0.5f;
    v[i].color = color;
  }
  vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLES, v, (size_t)nverts);
}

GfxTexture* gfx_texture_load_mem(const void* png_data, int png_size) {
  if (!png_data || png_size <= 0) return NULL;
  vita2d_texture* t = vita2d_load_PNG_buffer(png_data);
  if (!t) return NULL;
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  g->tex = t;
  g->w = (int)vita2d_texture_get_width(t);
  g->h = (int)vita2d_texture_get_height(t);
  return g;
}
