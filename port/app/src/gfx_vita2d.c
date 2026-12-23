#include "gfx.h"

#include <math.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vita2d.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

// Internal libvita2d GXP shaders and active fragment program slots (verified via arm-vita-eabi-nm).
extern const SceGxmProgram color_v_gxp_start;
extern const SceGxmProgram texture_v_gxp_start;
extern const SceGxmProgram color_f_gxp_start;
extern const SceGxmProgram texture_f_gxp_start;
extern const SceGxmProgram texture_tint_f_gxp_start;
extern SceGxmFragmentProgram* _vita2d_colorFragmentProgram;
extern SceGxmFragmentProgram* _vita2d_textureFragmentProgram;
extern SceGxmFragmentProgram* _vita2d_textureTintFragmentProgram;
extern SceGxmVertexProgram* _vita2d_colorVertexProgram;
extern SceGxmVertexProgram* _vita2d_textureVertexProgram;
extern const SceGxmProgramParameter* _vita2d_colorWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureTintColorParam;
extern void matrix_init_orthographic(float* m, float left, float right, float bottom, float top,
                                     float near, float far);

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

static void model_fini(void);

static vita2d_pvf* g_pvf = NULL;
static vita2d_font* g_fonts[GFX_FONT_FACES];
// vita2d keeps each font's glyphs in one 512x512 atlas that never lets go of any, and silently skips
// the characters that no longer fit. Every character is counted here at the size it came in with, and
// a font whose atlas is nearly full is opened afresh between frames (refresh_fonts).
#define ATLAS_FULL (512 * 512 * 6 / 10)
#define REFRESH_US 2000000u  // no more often than this, should one screen hold too much by itself
static struct {
  char path[128];
  uint32_t seen[0x10000 / 32];
  int area;
  uint64_t opened;
} g_atlas[GFX_FONT_FACES];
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
  if (path != g_atlas[face].path) snprintf(g_atlas[face].path, sizeof g_atlas[face].path, "%s", path);
  memset(g_atlas[face].seen, 0, sizeof g_atlas[face].seen);
  g_atlas[face].area = 0;
  g_atlas[face].opened = sceKernelGetProcessTimeWide();
}

static void count_glyphs(const char* utf8, int px) {
  for (const uint8_t* p = (const uint8_t*)utf8; *p;) {
    uint32_t c = *p++;
    if (c >= 0xC0) {
      c &= c < 0xE0 ? 0x1F : 0x0F;
      while ((*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3Fu);
    }
    c &= 0xFFFF;
    uint32_t* word = &g_atlas[g_cur_face].seen[c >> 5];
    if (*word >> (c & 31) & 1) continue;
    *word |= 1u << (c & 31);
    g_atlas[g_cur_face].area += (px + 2) * (px + 2);
  }
}

static void refresh_fonts(void) {
  const uint64_t now = sceKernelGetProcessTimeWide();
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    if (!g_fonts[i] || g_atlas[i].area < ATLAS_FULL || now - g_atlas[i].opened < REFRESH_US) continue;
    vita2d_wait_rendering_done();
    gfx_font_load(i, g_atlas[i].path);
  }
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

// The GPU is up to two frames behind (vita2d's display queue), so a texture given back may still be
// read: its memory goes FREE_AFTER frames later.
#define FREE_AFTER 4
typedef struct Freed {
  struct Freed* next;
  vita2d_texture* tex;
  unsigned frame;
} Freed;
static Freed* g_freed;
static unsigned g_frame;
static vita2d_texture* g_linear_screen;
static int g_linear_state;  // 0 not tried, 1 ready, -1 failed
static int g_linear;        // drawing into it
static int g_linear_kept;
// The buffer on the display, and the ones there before. vita2d turns three of them round and tells only
// the one last swapped to: a frame is drawn into the one from two swaps earlier.
static void* g_shown[3];
static int g_drawing;

static void free_older_than(unsigned age) {
  for (Freed** at = &g_freed; *at;) {
    Freed* f = *at;
    if (g_frame - f->frame < age) { at = &f->next; continue; }
    *at = f->next;
    vita2d_free_texture(f->tex);
    free(f);
  }
}

static void free_later(vita2d_texture* tex) {
  Freed* f = (Freed*)malloc(sizeof *f);
  if (!f) return;  // lost rather than pulled away from the GPU
  f->tex = tex;
  f->frame = g_frame;
  f->next = g_freed;
  g_freed = f;
}

// Frees all of it at once, waiting for the GPU; what the frame being drawn uses has to stay.
static int free_now(void) {
  if (!g_freed) return 0;
  vita2d_wait_rendering_done();
  free_older_than(g_drawing ? 1 : 0);
  return 1;
}

void gfx_vita_fini(void) {
  free_now();
  model_fini();
  if (g_linear_screen) vita2d_free_texture(g_linear_screen);
  g_linear_screen = NULL;
  gfx_glyph_done();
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
  ++g_frame;
  free_older_than(FREE_AFTER);
  refresh_fonts();
  g_shown[2] = g_shown[1];
  g_shown[1] = g_shown[0];
  g_shown[0] = vita2d_get_current_fb();
  vita2d_start_drawing();
  g_drawing = 1;
  vita2d_clear_screen();
}

void gfx_vita_end(void) {
  vita2d_disable_clipping();
  vita2d_end_drawing();
  g_drawing = 0;
  vita2d_common_dialog_update();  // the keyboard, when it is up
  vita2d_swap_buffers();
}

// ---------------------------------------------------------------- linear light
// The GPU does the conversions itself: a texture in gamma mode is read as light, a surface in gamma
// mode stores light as the values the display wants, and in between the blending is of light.
static int linear_create(void) {
  g_linear_screen = vita2d_create_empty_texture_rendertarget(OTPV_SCREEN_W, OTPV_SCREEN_H, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
  if (!g_linear_screen) return 0;
  // Blending leaves alphas under 1 in it; it is shown as opaque all the same.
  sceGxmTextureSetFormat(&g_linear_screen->gxm_tex, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR);
  if (sceGxmColorSurfaceSetGammaMode(&g_linear_screen->gxm_sfc, SCE_GXM_COLOR_SURFACE_GAMMA_BGR) < 0) return 0;
  // Half of white over black: 188 as light, 128 where the surface's mode went unheeded. Vita3K shows
  // the CPU nothing of what its GPU drew.
  vita2d_start_drawing_advanced(g_linear_screen, 0);
  vita2d_draw_rectangle(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
  vita2d_draw_rectangle(0, 0, 64, 64, OTPV_RGBA(255, 255, 255, 128));
  vita2d_end_drawing();
  vita2d_wait_rendering_done();
  const uint8_t* at = (const uint8_t*)vita2d_texture_get_datap(g_linear_screen);
  const int half = at[8 * vita2d_texture_get_stride(g_linear_screen) + 8 * 4];
  sceClibPrintf("OTPV_LINEAR half=%d\n", half);
  return half < 118 || half > 138;
}

int gfx_linear_ready(void) {
  if (!g_linear_state) {
    g_linear_state = linear_create() ? 1 : -1;
    if (g_linear_state < 0 && g_linear_screen) {
      vita2d_wait_rendering_done();
      vita2d_free_texture(g_linear_screen);
      g_linear_screen = NULL;
    }
    sceClibPrintf("OTPV_LINEAR ready=%d\n", g_linear_state);
  }
  return g_linear_state > 0;
}

void gfx_linear_begin(int keep) {
  if (g_linear_state <= 0 || !g_drawing || g_linear || !g_shown[2]) return;
  vita2d_end_drawing();
  vita2d_start_drawing_advanced(g_linear_screen, 0);
  g_linear = 1;
  g_linear_kept = keep;
  if (!keep) {
    vita2d_draw_rectangle(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
    return;
  }
  // The frame so far, read out of the display buffer.
  static vita2d_texture shown;
  sceGxmTextureInitLinear(&shown.gxm_tex, g_shown[2], SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, OTPV_SCREEN_W, OTPV_SCREEN_H, 0);
  sceGxmTextureSetGammaMode(&shown.gxm_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  vita2d_draw_texture(&shown, 0, 0);
}

void gfx_linear_end(void) {
  if (!g_linear) return;
  g_linear = 0;
  vita2d_end_drawing();
  vita2d_start_drawing_advanced(NULL, 0);  // the frame goes on; vita2d's pool is not rewound
  if (g_linear_kept) {
    vita2d_draw_texture(g_linear_screen, 0, 0);
    return;
  }
  vita2d_draw_rectangle(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
  vita2d_draw_texture_part(g_linear_screen, 0, 2, 0, 2, OTPV_SCREEN_W, OTPV_SCREEN_H - 4);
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

// vita2d draws a text glyph by glyph, each with its own programs, uniforms and draw call. The
// linker sends those calls here (--wrap): they are collected and drawn at once, as often as wanted.
#define MAX_QUADS 256
typedef struct { float x, y, w, h, u0, v0, u1, v1; } GlyphQuad;
static GlyphQuad g_quads[MAX_QUADS];
static int g_nquads = -1;  // below 0: not collecting
static const vita2d_texture* g_quads_tex;

void __real_vita2d_draw_texture_tint_part_scale(const vita2d_texture* t, float x, float y, float tx, float ty,
                                                float tw, float th, float sx, float sy, unsigned int color);
void __wrap_vita2d_draw_texture_tint_part_scale(const vita2d_texture* t, float x, float y, float tx, float ty,
                                                float tw, float th, float sx, float sy, unsigned int color) {
  if (g_nquads == MAX_QUADS) return;  // no text here is a quarter that long
  if (g_nquads < 0) {
    __real_vita2d_draw_texture_tint_part_scale(t, x, y, tx, ty, tw, th, sx, sy, color);
    return;
  }
  const float iw = 1.0f / (float)vita2d_texture_get_width(t), ih = 1.0f / (float)vita2d_texture_get_height(t);
  g_quads_tex = t;
  g_quads[g_nquads++] = (GlyphQuad){x, y, tw * sx, th * sy, tx * iw, ty * ih, (tx + tw) * iw, (ty + th) * ih};
}

// Draws the text once at each of n places; the later ones lie on the earlier.
static void draw_text_at(const float (*at)[2], int n, uint32_t color, float scale, const char* utf8) {
  vita2d_font* f = g_fonts[g_cur_face];
  if (!f) {
    for (int i = 0; g_pvf && i < n; ++i)
      vita2d_pvf_draw_text(g_pvf, (int)at[i][0], (int)(at[i][1] + 15.0f * scale), color, scale, utf8);
    return;
  }
  const unsigned int px = (unsigned int)(scale * 18.0f + 0.5f);
  count_glyphs(utf8, (int)px);
  // vita2d_font_draw_text takes the baseline; our callers pass the top of the em box.
  const float base = (float)px * GFX_FONT_BASELINE(g_cur_face) + 0.5f;
  g_nquads = 0;
  vita2d_font_draw_text(f, 0, 0, color, px < 4 ? 4 : px, utf8);
  const int quads = g_nquads;
  g_nquads = -1;
  if (quads == 0) return;
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)vita2d_pool_memalign(
      (unsigned int)(n * quads * 6) * sizeof(vita2d_texture_vertex), sizeof(vita2d_texture_vertex));
  if (!v) return;
  vita2d_texture_vertex* o = v;
  for (int i = 0; i < n; ++i) {
    const float x = (float)(int)at[i][0], y = (float)(int)(at[i][1] + base);
    for (int k = 0; k < quads; ++k) {
      const GlyphQuad* q = &g_quads[k];
      const float x0 = x + q->x, y0 = y + q->y, x1 = x0 + q->w, y1 = y0 + q->h;
      *o++ = (vita2d_texture_vertex){x0, y0, 0.5f, q->u0, q->v0};
      *o++ = (vita2d_texture_vertex){x1, y0, 0.5f, q->u1, q->v0};
      *o++ = (vita2d_texture_vertex){x0, y1, 0.5f, q->u0, q->v1};
      *o++ = (vita2d_texture_vertex){x1, y0, 0.5f, q->u1, q->v0};
      *o++ = (vita2d_texture_vertex){x1, y1, 0.5f, q->u1, q->v1};
      *o++ = (vita2d_texture_vertex){x0, y1, 0.5f, q->u0, q->v1};
    }
  }
  vita2d_draw_array_textured(g_quads_tex, SCE_GXM_PRIMITIVE_TRIANGLES, v, (size_t)(o - v), color);
}

void gfx_text(float x, float y, uint32_t color, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  const float at[1][2] = {{x, y}};
  draw_text_at(at, 1, color, scale, utf8);
}

void gfx_text_ring(float x, float y, float r, uint32_t color, float scale, const char* utf8) {
  if (!utf8 || !*utf8) return;
  float at[8][2];
  for (int i = 0; i < 8; ++i) {
    const float a = i * 0.78539816f;
    at[i][0] = x + r * cosf(a);
    at[i][1] = y + r * sinf(a);
  }
  draw_text_at(at, 8, color, scale, utf8);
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
    count_glyphs(utf8, (int)px);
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

// ---------------------------------------------------------------- single characters
static FT_Library g_ft;
static FT_Face g_ft_faces[GFX_FONT_FACES];

static FT_GlyphSlot load_glyph(uint32_t c, float px) {
  if (!g_ft && FT_Init_FreeType(&g_ft)) { g_ft = NULL; return NULL; }
  FT_Face* face = &g_ft_faces[g_cur_face];
  if (!*face && FT_New_Face(g_ft, g_atlas[g_cur_face].path, 0, face)) { *face = NULL; return NULL; }
  if (FT_Set_Char_Size(*face, 0, (FT_F26Dot6)(px * 64.0f + 0.5f), 72, 72) ||
      FT_Load_Char(*face, c, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return NULL;
  return (*face)->glyph;
}

float gfx_glyph_advance(uint32_t c, float px) {
  const FT_GlyphSlot slot = load_glyph(c, px);
  return slot ? (float)slot->linearHoriAdvance / 65536.0f : 0;
}

int gfx_glyph(uint32_t c, float px, float fx, float fy, GfxGlyph* out) {
  memset(out, 0, sizeof *out);
  FT_GlyphSlot slot = load_glyph(c, px);
  if (!slot) return 0;
  out->advance = (float)slot->linearHoriAdvance / 65536.0f;
  FT_Outline_Translate(&slot->outline, (FT_Pos)(fx * 64.0f + 0.5f), -(FT_Pos)(fy * 64.0f + 0.5f));
  if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL)) return 0;
  const FT_Bitmap* b = &slot->bitmap;
  if (!b->width || !b->rows) return 1;
  out->cover = (uint8_t*)malloc((size_t)b->width * b->rows);
  if (!out->cover) return 0;
  out->w = (int)b->width;
  out->h = (int)b->rows;
  out->left = slot->bitmap_left;
  out->top = -slot->bitmap_top;
  for (int y = 0; y < out->h; ++y) memcpy(out->cover + y * out->w, b->buffer + y * b->pitch, (size_t)out->w);
  return 1;
}

void gfx_glyph_done(void) {
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    if (g_ft_faces[i]) FT_Done_Face(g_ft_faces[i]);
    g_ft_faces[i] = NULL;
  }
  if (g_ft) FT_Done_FreeType(g_ft);
  g_ft = NULL;
}

// ---------------------------------------------------------------- textures
GfxTexture* gfx_texture_load(const char* path) {
  if (!path || !*path) return NULL;
  vita2d_texture* t = vita2d_load_PNG_file(path);
  if (!t && free_now()) t = vita2d_load_PNG_file(path);  // there may be room now
  if (!t) return NULL;
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  g->tex = t;
  g->w = (int)vita2d_texture_get_width(t);
  g->h = (int)vita2d_texture_get_height(t);
  return g;
}

GfxTexture* gfx_picture_load(const char* path) {
  if (!path || !*path) return NULL;
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  unsigned char magic[2] = {0, 0};
  const size_t got = fread(magic, 1, 2, f);
  fclose(f);
  if (got != 2) return NULL;
  const int jpeg = magic[0] == 0xFF && magic[1] == 0xD8;
  free_now();  // it can be large
  vita2d_texture* t = jpeg ? vita2d_load_JPEG_file(path) : vita2d_load_PNG_file(path);
  if (!t) return NULL;
  const int tw = (int)vita2d_texture_get_width(t), th = (int)vita2d_texture_get_height(t);
  const int kx = tw / OTPV_SCREEN_W, ky = th / 540, k = kx < ky ? kx : ky;
  if (k >= 2) {
    // vita2d decodes a PNG to four bytes a pixel, a JPEG to three (red first) or, a grey one, to one.
    const int grey = jpeg && vita2d_texture_get_format(t) != SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR;
    const int bpp = !jpeg ? 4 : grey ? 1 : 3, w = tw / k, h = th / k;
    vita2d_texture* small = vita2d_create_empty_texture(w, h);
    if (small) {
      const unsigned char* src = (const unsigned char*)vita2d_texture_get_datap(t);
      unsigned char* dst = (unsigned char*)vita2d_texture_get_datap(small);
      const int ss = (int)vita2d_texture_get_stride(t), ds = (int)vita2d_texture_get_stride(small);
      const unsigned n = (unsigned)(k * k);
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          unsigned sum[4] = {0, 0, 0, jpeg ? 255u * n : 0u};
          for (int j = 0; j < k; ++j) {
            const unsigned char* p = src + (y * k + j) * ss + x * k * bpp;
            for (int i = 0; i < k; ++i, p += bpp)
              for (int c = 0; c < bpp; ++c) sum[c] += p[c];
          }
          if (grey) sum[1] = sum[2] = sum[0];
          for (int c = 0; c < 4; ++c) dst[y * ds + x * 4 + c] = (unsigned char)(sum[c] / n);
        }
      vita2d_free_texture(t);
      t = small;
    }
  }
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  g->tex = t;
  g->w = (int)vita2d_texture_get_width(t);
  g->h = (int)vita2d_texture_get_height(t);
  return g;
}

GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h) {
  vita2d_texture* t = vita2d_create_empty_texture((unsigned)w, (unsigned)h);
  if (!t && free_now()) t = vita2d_create_empty_texture((unsigned)w, (unsigned)h);
  if (!t) return NULL;
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  char* to = (char*)vita2d_texture_get_datap(t);
  for (int y = 0; y < h; ++y) memcpy(to + (size_t)y * vita2d_texture_get_stride(t), px + y * w, (size_t)w * 4);
  g->tex = t;
  g->w = w;
  g->h = h;
  return g;
}

void gfx_texture_smooth(GfxTexture* tex) {
  if (tex && tex->tex) vita2d_texture_set_filters(tex->tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  if (tex->tex) free_later(tex->tex);
  free(tex);
}

int gfx_texture_width(const GfxTexture* tex) { return tex ? tex->w : 0; }
int gfx_texture_height(const GfxTexture* tex) { return tex ? tex->h : 0; }

void gfx_texture_draw_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex || !tex->tex || sw == 0.0f || sh <= 0.0f || dw <= 0.0f || dh <= 0.0f) return;
  if (g_linear) {
    vita2d_texture_set_filters(tex->tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetGammaMode(&tex->tex->gxm_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
    vita2d_draw_texture_tint_part_scale(tex->tex, dx, dy, sx, sy, sw, sh, dw / sw, dh / sh, tint);
    sceGxmTextureSetGammaMode(&tex->tex->gxm_tex, SCE_GXM_TEXTURE_GAMMA_NONE);
    return;
  }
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
  if (!t && free_now()) t = vita2d_load_PNG_buffer(png_data);
  if (!t) return NULL;
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  g->tex = t;
  g->w = (int)vita2d_texture_get_width(t);
  g->h = (int)vita2d_texture_get_height(t);
  return g;
}

// ---------------------------------------------------------------- model target (3D Don)
// DonView.cs / DonModel.shader / DonComposite.shader on GXM. vita2d has no shader for the
// composite, but its passes are plain blends of vita2d's own programs:
//   model      depth-tested triangles into a 640x640 target, 4 samples a pixel, resolved on store
//   footprint  four taps a quarter screen pixel out, each at 0.25, added
//   rim        sixteen taps `thickness` texels out, alpha only, kept by MAX
//   show       One / OneMinusSrcAlpha
// Geometry lives in a ring of its own: vita2d_start_drawing rewinds vita2d's pool every frame.
#define MODEL_COMP (GFX_MODEL_SIZE / 2 + 8)
#define MODEL_RING 4
#define MODEL_RING_BYTES (384 * 1024)

enum { MP_CLEAR_MS, MP_SOLID_MS, MP_TEX_MS, MP_CLEAR, MP_ADD, MP_MAX, MP_SHOW, MP_COUNT };

typedef struct {
  SceUID uid;
  void* base;
} GpuMem;

static int g_model_state = 0;  // 0 not tried, 1 ready, -1 failed
static GpuMem g_m_target, g_m_depth, g_m_comp, g_m_ring;
static SceGxmTexture g_m_target_tex, g_m_comp_tex;
static SceGxmColorSurface g_m_target_sfc, g_m_comp_sfc;
static SceGxmDepthStencilSurface g_m_depth_sfc, g_m_comp_depth_sfc;
static SceGxmRenderTarget *g_m_target_rt = NULL, *g_m_comp_rt = NULL;
static SceGxmFragmentProgram* g_m_fp[MP_COUNT];
static int g_ring_at = 0;
static unsigned int g_ring_used = 0;

static int gpu_mem_alloc(GpuMem* m, SceKernelMemBlockType type, unsigned int size) {
  const unsigned int align = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256 * 1024 : 4096;
  size = (size + align - 1) & ~(align - 1);
  m->uid = sceKernelAllocMemBlock("otpv_model", type, size, NULL);
  if (m->uid < 0) { m->uid = 0; return 0; }
  if (sceKernelGetMemBlockBase(m->uid, &m->base) < 0 ||
      sceGxmMapMemory(m->base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) < 0) {
    sceKernelFreeMemBlock(m->uid);
    m->uid = 0;
    m->base = NULL;
    return 0;
  }
  return 1;
}

static void gpu_mem_free(GpuMem* m) {
  if (!m->uid) return;
  sceGxmUnmapMemory(m->base);
  sceKernelFreeMemBlock(m->uid);
  m->uid = 0;
  m->base = NULL;
}

static int model_target(int size, SceGxmMultisampleMode ms, const GpuMem* mem, SceGxmTexture* tex,
                        SceGxmColorSurface* sfc, SceGxmRenderTarget** rt) {
  if (sceGxmTextureInitLinear(tex, mem->base, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, size, size, 0) < 0)
    return 0;
  sceGxmTextureSetMinFilter(tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(tex, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
  sceGxmTextureSetVAddrMode(tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
  if (sceGxmColorSurfaceInit(sfc, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                             ms == SCE_GXM_MULTISAMPLE_NONE ? SCE_GXM_COLOR_SURFACE_SCALE_NONE
                                                            : SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE,
                             SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, size, size, size, mem->base) < 0)
    return 0;
  SceGxmRenderTargetParams params = {0};
  params.width = (uint16_t)size;
  params.height = (uint16_t)size;
  params.scenesPerFrame = 1;
  params.multisampleMode = (uint16_t)ms;
  params.driverMemBlock = -1;
  return sceGxmCreateRenderTarget(&params, rt) >= 0;
}

static int model_create(void) {
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  if (!g_blend_ready || !patcher) return 0;
  const unsigned int px = GFX_MODEL_SIZE * GFX_MODEL_SIZE;
  if (!gpu_mem_alloc(&g_m_target, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, px * 4) ||
      !gpu_mem_alloc(&g_m_depth, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, px * 4 * 2) ||
      !gpu_mem_alloc(&g_m_comp, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, MODEL_COMP * MODEL_COMP * 4) ||
      !gpu_mem_alloc(&g_m_ring, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MODEL_RING * MODEL_RING_BYTES))
    return 0;
  if (!model_target(GFX_MODEL_SIZE, SCE_GXM_MULTISAMPLE_4X, &g_m_target, &g_m_target_tex,
                    &g_m_target_sfc, &g_m_target_rt) ||
      !model_target(MODEL_COMP, SCE_GXM_MULTISAMPLE_NONE, &g_m_comp, &g_m_comp_tex, &g_m_comp_sfc,
                    &g_m_comp_rt))
    return 0;
  // Four samples a pixel are 2x2 of them: the stride counts samples (640 is a multiple of 32).
  if (sceGxmDepthStencilSurfaceInit(&g_m_depth_sfc, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                    SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, GFX_MODEL_SIZE * 2,
                                    g_m_depth.base, NULL) < 0 ||
      sceGxmDepthStencilSurfaceInitDisabled(&g_m_comp_depth_sfc) < 0)
    return 0;

  static const SceGxmBlendInfo k_model = {
      SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
      SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
  static const SceGxmBlendInfo k_sum = {
      SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE};
  static const SceGxmBlendInfo k_max = {
      SCE_GXM_COLOR_MASK_A, SCE_GXM_BLEND_FUNC_MAX, SCE_GXM_BLEND_FUNC_MAX,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE};
  static const SceGxmBlendInfo k_premul = {
      SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
      SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
  const struct {
    SceGxmShaderPatcherId id;
    SceGxmMultisampleMode ms;
    const SceGxmBlendInfo* blend;
    const SceGxmProgram* vertex;
  } k[MP_COUNT] = {
      [MP_CLEAR_MS] = {g_pid_color_f, SCE_GXM_MULTISAMPLE_4X, NULL, &color_v_gxp_start},
      [MP_SOLID_MS] = {g_pid_color_f, SCE_GXM_MULTISAMPLE_4X, &k_model, &color_v_gxp_start},
      [MP_TEX_MS] = {g_pid_tex_f, SCE_GXM_MULTISAMPLE_4X, &k_model, &texture_v_gxp_start},
      [MP_CLEAR] = {g_pid_color_f, SCE_GXM_MULTISAMPLE_NONE, NULL, &color_v_gxp_start},
      [MP_ADD] = {g_pid_textint_f, SCE_GXM_MULTISAMPLE_NONE, &k_sum, &texture_v_gxp_start},
      [MP_MAX] = {g_pid_tex_f, SCE_GXM_MULTISAMPLE_NONE, &k_max, &texture_v_gxp_start},
      [MP_SHOW] = {g_pid_textint_f, SCE_GXM_MULTISAMPLE_NONE, &k_premul, &texture_v_gxp_start},
  };
  for (int i = 0; i < MP_COUNT; ++i)
    if (sceGxmShaderPatcherCreateFragmentProgram(patcher, k[i].id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                 k[i].ms, k[i].blend, k[i].vertex, &g_m_fp[i]) < 0)
      return 0;
  return 1;
}

// Called with the GPU idle (vita2d_wait_rendering_done) or before the target was ever drawn.
static void model_release(void) {
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  for (int i = 0; i < MP_COUNT; ++i) {
    if (g_m_fp[i]) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_m_fp[i]);
    g_m_fp[i] = NULL;
  }
  if (g_m_target_rt) sceGxmDestroyRenderTarget(g_m_target_rt);
  if (g_m_comp_rt) sceGxmDestroyRenderTarget(g_m_comp_rt);
  g_m_target_rt = g_m_comp_rt = NULL;
  gpu_mem_free(&g_m_target);
  gpu_mem_free(&g_m_depth);
  gpu_mem_free(&g_m_comp);
  gpu_mem_free(&g_m_ring);
}

static void model_fini(void) {
  if (g_model_state == 1) {
    vita2d_wait_rendering_done();
    model_release();
  }
  g_model_state = 0;
}

int gfx_model_ready(void) {
  if (!g_model_state) {
    g_model_state = model_create() ? 1 : -1;
    if (g_model_state < 0) model_release();
    sceClibPrintf("OTPV_MODEL target=%d\n", g_model_state);
  }
  return g_model_state > 0;
}

static void* ring_alloc(unsigned int size) {
  const unsigned int at = (g_ring_used + 15u) & ~15u;
  if (at + size > MODEL_RING_BYTES) return NULL;
  g_ring_used = at + size;
  return (char*)g_m_ring.base + g_ring_at * MODEL_RING_BYTES + at;
}

// Sets up a draw of `program`: its vertex program, the projection of a size x size target (y down,
// z 1 near .. 0 far, as vita2d's) and, for a tinted program, the colour multiplier.
static void model_program(int program, float width, float height, float mul) {
  SceGxmContext* ctx = vita2d_get_context();
  const int textured = program != MP_CLEAR_MS && program != MP_SOLID_MS && program != MP_CLEAR;
  float wvp[16];
  void* buf = NULL;
  matrix_init_orthographic(wvp, 0.0f, width, height, 0.0f, 0.0f, 1.0f);
  sceGxmSetVertexProgram(ctx, textured ? _vita2d_textureVertexProgram : _vita2d_colorVertexProgram);
  sceGxmSetFragmentProgram(ctx, g_m_fp[program]);
  if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0)
    sceGxmSetUniformDataF(buf, textured ? _vita2d_textureWvpParam : _vita2d_colorWvpParam, 0, 16, wvp);
  if (program == MP_ADD || program == MP_SHOW) {
    const float tint[4] = {mul, mul, mul, mul};
    if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0)
      sceGxmSetUniformDataF(buf, _vita2d_textureTintColorParam, 0, 4, tint);
  }
}

static void model_clear(int program, float size) {
  vita2d_color_vertex* v = (vita2d_color_vertex*)ring_alloc(4 * sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].x = (i & 1) ? size : 0.0f;
    v[i].y = (i & 2) ? size : 0.0f;
    v[i].z = 0.0f;  // as far as the depth's background: everything drawn later is in front
    v[i].color = 0;
  }
  model_program(program, size, size, 1.0f);
  sceGxmSetVertexStream(vita2d_get_context(), 0, v);
  sceGxmDraw(vita2d_get_context(), SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}

void gfx_model_begin(void) {
  if (g_model_state != 1) return;
  SceGxmContext* ctx = vita2d_get_context();
  g_ring_at = (g_ring_at + 1) % MODEL_RING;
  g_ring_used = 0;
  sceGxmBeginScene(ctx, 0, g_m_target_rt, NULL, NULL, NULL, &g_m_target_sfc, &g_m_depth_sfc);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
  sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
  model_clear(MP_CLEAR_MS, (float)GFX_MODEL_SIZE);
}

static float model_z(float z) { return 1.0f - (0.02f + 0.96f * z); }

static uint16_t* ring_indices(const uint16_t* idx, int nidx) {
  uint16_t* out = (uint16_t*)ring_alloc((unsigned int)nidx * sizeof(uint16_t));
  if (out) memcpy(out, idx, (size_t)nidx * sizeof(uint16_t));
  return out;
}

void gfx_model_textured(const GfxTexture* tex, const GfxModelVertex* v, int nverts,
                        const uint16_t* idx, int nidx) {
  if (g_model_state != 1 || !tex || !tex->tex || nverts <= 0 || nidx < 3) return;
  SceGxmContext* ctx = vita2d_get_context();
  vita2d_texture_vertex* out = (vita2d_texture_vertex*)ring_alloc((unsigned int)nverts * sizeof *out);
  const uint16_t* ix = ring_indices(idx, nidx);
  if (!out || !ix) return;
  for (int i = 0; i < nverts; ++i) {
    out[i].x = v[i].x;
    out[i].y = v[i].y;
    out[i].z = model_z(v[i].z);
    out[i].u = v[i].u;
    out[i].v = v[i].v;
  }
  SceGxmTexture t = tex->tex->gxm_tex;
  const int pot = !(tex->w & (tex->w - 1)) && !(tex->h & (tex->h - 1));
  sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(&t, pot ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP);
  sceGxmTextureSetVAddrMode(&t, pot ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP);
  model_program(MP_TEX_MS, (float)GFX_MODEL_SIZE, (float)GFX_MODEL_SIZE, 1.0f);
  sceGxmSetFragmentTexture(ctx, 0, &t);
  sceGxmSetVertexStream(ctx, 0, out);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, ix, (unsigned int)nidx);
}

void gfx_model_solid(const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx,
                     uint32_t color) {
  if (g_model_state != 1 || nverts <= 0 || nidx < 3) return;
  SceGxmContext* ctx = vita2d_get_context();
  vita2d_color_vertex* out = (vita2d_color_vertex*)ring_alloc((unsigned int)nverts * sizeof *out);
  const uint16_t* ix = ring_indices(idx, nidx);
  if (!out || !ix) return;
  for (int i = 0; i < nverts; ++i) {
    out[i].x = v[i].x;
    out[i].y = v[i].y;
    out[i].z = model_z(v[i].z);
    out[i].color = color;
  }
  model_program(MP_SOLID_MS, (float)GFX_MODEL_SIZE, (float)GFX_MODEL_SIZE, 1.0f);
  sceGxmSetVertexStream(ctx, 0, out);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, ix, (unsigned int)nidx);
}

// The composite's whole area, reading the target (dx, dy) target pixels away.
static void model_tap(float dx, float dy, float fx, float fy) {
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)ring_alloc(4 * sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].x = (i & 1) ? (float)MODEL_COMP : 0.0f;
    v[i].y = (i & 2) ? (float)MODEL_COMP : 0.0f;
    v[i].z = 0.5f;
    v[i].u = ((v[i].x - fx) * 2.0f + dx) / (float)GFX_MODEL_SIZE;
    v[i].v = ((v[i].y - fy) * 2.0f + dy) / (float)GFX_MODEL_SIZE;
  }
  sceGxmSetVertexStream(vita2d_get_context(), 0, v);
  sceGxmDraw(vita2d_get_context(), SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}

void gfx_model_end(float thickness, float fx, float fy) {
  if (g_model_state != 1) return;
  SceGxmContext* ctx = vita2d_get_context();
  sceGxmEndScene(ctx, NULL, NULL);

  const float size = (float)MODEL_COMP;
  sceGxmBeginScene(ctx, 0, g_m_comp_rt, NULL, NULL, NULL, &g_m_comp_sfc, &g_m_comp_depth_sfc);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
  model_clear(MP_CLEAR, size);
  model_program(MP_ADD, size, size, 0.25f);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_target_tex);
  for (int k = 0; k < 4; ++k)
    model_tap((k & 1) ? 0.5f : -0.5f, (k & 2) ? 0.5f : -0.5f, fx, fy);
  model_program(MP_MAX, size, size, 1.0f);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_target_tex);
  for (int k = 0; k < 16; ++k) {
    const float a = 6.28318530718f * ((float)k + 0.5f) / 16.0f;
    model_tap(cosf(a) * thickness, sinf(a) * thickness, fx, fy);
  }
  sceGxmEndScene(ctx, NULL, NULL);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);  // vita2d leaves GXM's default
}

void gfx_model_show(int x, int y, float alpha) {
  if (g_model_state != 1 || alpha <= 0.0f) return;
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)vita2d_pool_memalign(4 * sizeof *v, sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].u = (i & 1) ? 1.0f : 0.0f;
    v[i].v = (i & 2) ? 1.0f : 0.0f;
    v[i].x = (float)x + v[i].u * (float)MODEL_COMP;
    v[i].y = (float)y + v[i].v * (float)MODEL_COMP;
    v[i].z = 0.5f;
  }
  SceGxmContext* ctx = vita2d_get_context();
  model_program(MP_SHOW, (float)OTPV_SCREEN_W, (float)OTPV_SCREEN_H, alpha > 1.0f ? 1.0f : alpha);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_comp_tex);
  sceGxmSetVertexStream(ctx, 0, v);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}
