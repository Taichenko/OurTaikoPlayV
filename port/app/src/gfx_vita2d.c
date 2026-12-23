#include "gfx.h"
#include "gfx_blur.h"
#include "gfx_settle.h"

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

// Internal libvita2d GXP shaders and program slots (verified via arm-vita-eabi-nm).
extern const SceGxmProgram color_v_gxp_start;
extern const SceGxmProgram texture_v_gxp_start;
extern const SceGxmProgram color_f_gxp_start;
extern const SceGxmProgram texture_f_gxp_start;
extern const SceGxmProgram texture_tint_f_gxp_start;
extern SceGxmVertexProgram* _vita2d_colorVertexProgram;
extern SceGxmVertexProgram* _vita2d_textureVertexProgram;
extern const SceGxmProgramParameter* _vita2d_colorWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureTintColorParam;
extern void matrix_init_orthographic(float* m, float left, float right, float bottom, float top,
                                     float near, float far);

static SceGxmShaderPatcherId g_pid_color_f, g_pid_tex_f, g_pid_textint_f;

struct GfxTexture {
  vita2d_texture* tex;
  int w;
  int h;
};

static void model_fini(void);
static void fonts_fini(void);
static void glass_fini(void);
static void glass_take(void);

// ---------------------------------------------------------------- the frame, in light
// gfx.h: blending is of light. The GPU does the conversions itself: a texture in gamma mode is read as
// light, a surface in gamma mode stores light as the values the display wants. The frame is drawn into
// such a surface, in half floats until a tile is stored, and then copied to the display.
static vita2d_texture* g_screen;
static int g_lit;  // 0: no such surface, and all of it is of values
static SceGxmOutputRegisterFormat g_output = SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4;
static SceGxmFragmentProgram *g_fp_alpha, *g_fp_add;
static SceGxmFragmentProgram* g_fp;
static vita2d_texture* g_white;

static const SceGxmBlendInfo k_alpha = {
    SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
static const SceGxmBlendInfo k_add = {
    SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE,
    SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE};

static SceGxmFragmentProgram* frame_program(const SceGxmBlendInfo* blend) {
  SceGxmFragmentProgram* p = NULL;
  if (sceGxmShaderPatcherCreateFragmentProgram(vita2d_get_shader_patcher(), g_pid_textint_f, g_output, SCE_GXM_MULTISAMPLE_NONE,
                                               blend, &texture_v_gxp_start, &p) < 0) return NULL;
  return p;
}

static void smooth(vita2d_texture* t) {
  vita2d_texture_set_filters(t, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(&t->gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
  sceGxmTextureSetVAddrMode(&t->gxm_tex, SCE_GXM_TEXTURE_ADDR_CLAMP);
}

// A picture to draw light into; NULL if it cannot be had.
static vita2d_texture* lit_target(int w, int h) {
  vita2d_texture* t = vita2d_create_empty_texture_rendertarget((unsigned)w, (unsigned)h, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
  if (!t) return NULL;
  // Blending leaves alphas under 1 in it; it is shown as opaque all the same.
  sceGxmTextureSetFormat(&t->gxm_tex, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR);
  if (sceGxmColorSurfaceInit(&t->gxm_sfc, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                             SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, (unsigned)w, (unsigned)h,
                             vita2d_texture_get_stride(t) / 4, vita2d_texture_get_datap(t)) >= 0 &&
      sceGxmColorSurfaceSetGammaMode(&t->gxm_sfc, SCE_GXM_COLOR_SURFACE_GAMMA_BGR) >= 0) return t;
  vita2d_free_texture(t);
  return NULL;
}

void gfx_vita_init(void) {
  vita2d_init();
  vita2d_set_clear_color(OTPV_RGB(0, 0, 0));
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &g_pid_color_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &texture_f_gxp_start, &g_pid_tex_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &texture_tint_f_gxp_start, &g_pid_textint_f);
  g_white = vita2d_create_empty_texture(8, 8);
  if (g_white) memset(vita2d_texture_get_datap(g_white), 0xFF, vita2d_texture_get_stride(g_white) * 8);
  g_screen = lit_target(OTPV_SCREEN_W, OTPV_SCREEN_H);
  g_lit = g_screen && (g_fp_alpha = frame_program(&k_alpha)) && (g_fp_add = frame_program(&k_add));
  if (!g_lit) {
    if (g_screen) vita2d_free_texture(g_screen);
    g_screen = NULL;
    g_output = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    g_fp_alpha = frame_program(&k_alpha);
    g_fp_add = frame_program(&k_add);
  }
  g_fp = g_fp_alpha;
  sceClibPrintf("OTPV_LINEAR ready=%d\n", g_lit);
}

void gfx_set_blend(int mode) { g_fp = mode == GFX_BLEND_ADD ? g_fp_add : g_fp_alpha; }

static float light_of(uint32_t value) {
  static float table[256];
  if (table[255] == 0)
    for (int i = 0; i < 256; ++i) {
      const float v = (float)i / 255.0f;
      table[i] = !g_lit ? v : v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    }
  return table[value & 0xFF];
}

static vita2d_texture_vertex* vertices(int n) {
  return (vita2d_texture_vertex*)vita2d_pool_memalign((unsigned int)n * sizeof(vita2d_texture_vertex), sizeof(vita2d_texture_vertex));
}

// The GPU's own clipping goes by tiles of 32 pixels, so the shapes are cut here.
static int g_clipping;
static float g_clip_top, g_clip_bottom;
void gfx_clip(float top, float bottom) {
  g_clipping = 1;
  g_clip_top = top;
  g_clip_bottom = bottom;
}
void gfx_clip_off(void) { g_clipping = 0; }

// The part of a convex shape below (keep 1) or above (keep -1) the row `y`. At most one corner more.
static int cut(const vita2d_texture_vertex* in, int n, float y, float keep, vita2d_texture_vertex* out) {
  int count = 0;
  for (int i = 0; i < n; ++i) {
    const vita2d_texture_vertex *a = &in[i], *b = &in[(i + 1) % n];
    const float da = (a->y - y) * keep, db = (b->y - y) * keep;
    if (da >= 0) out[count++] = *a;
    if ((da < 0) == (db < 0)) continue;
    const float t = da / (da - db);
    out[count++] = (vita2d_texture_vertex){a->x + (b->x - a->x) * t, y, a->z, a->u + (b->u - a->u) * t, a->v + (b->v - a->v) * t};
  }
  return count;
}

// Triangles, or one fan, cut to the rows and as triangles again. NULL when nothing is left.
static const vita2d_texture_vertex* clipped(SceGxmPrimitiveType* type, const vita2d_texture_vertex* v, int* n) {
  enum { CORNERS = 48 };
  int inside = 1;
  for (int i = 0; i < *n && inside; ++i) inside = v[i].y >= g_clip_top && v[i].y <= g_clip_bottom;
  if (inside) return v;
  const int fan = *type == SCE_GXM_PRIMITIVE_TRIANGLE_FAN, corners = fan ? *n : 3;
  if (corners > CORNERS || (!fan && *type != SCE_GXM_PRIMITIVE_TRIANGLES)) return v;
  vita2d_texture_vertex* out = vertices(*n / corners * corners * 3);
  if (!out) return NULL;
  int count = 0;
  for (int i = 0; i + corners <= *n; i += corners) {
    vita2d_texture_vertex below[CORNERS + 1], left[CORNERS + 2];
    const int k = cut(below, cut(v + i, corners, g_clip_top, 1, below), g_clip_bottom, -1, left);
    for (int j = 1; j + 1 < k; ++j) {
      out[count++] = left[0];
      out[count++] = left[j];
      out[count++] = left[j + 1];
    }
  }
  *type = SCE_GXM_PRIMITIVE_TRIANGLES;
  *n = count;
  return count ? out : NULL;
}

// Draws `n` vertices with u, v of 0..1; no texture: the tint alone.
static void draw_light(const vita2d_texture* tex, SceGxmPrimitiveType type, const vita2d_texture_vertex* v, int n, const float color[4]) {
  static float wvp[16];
  if (!tex) tex = g_white;
  if (!tex || !g_fp || color[3] <= 0.0f) return;
  if (g_clipping && !(v = clipped(&type, v, &n))) return;
  if (wvp[15] == 0) matrix_init_orthographic(wvp, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, 0, 0, 1);
  SceGxmContext* ctx = vita2d_get_context();
  void* buf = NULL;
  sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
  sceGxmSetFragmentProgram(ctx, g_fp);
  if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureWvpParam, 0, 16, wvp);
  if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureTintColorParam, 0, 4, color);
  sceGxmSetFragmentTexture(ctx, 0, &tex->gxm_tex);
  sceGxmSetVertexStream(ctx, 0, v);
  sceGxmDraw(ctx, type, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), (unsigned int)n);
}

static void draw(const vita2d_texture* tex, SceGxmPrimitiveType type, const vita2d_texture_vertex* v, int n, uint32_t tint) {
  const float color[4] = {light_of(tint), light_of(tint >> 8), light_of(tint >> 16), (float)(tint >> 24) / 255.0f};
  draw_light(tex, type, v, n, color);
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
  vita2d_wait_rendering_done();
  model_fini();
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  if (g_fp_alpha) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_alpha);
  if (g_fp_add) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_add);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_color_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_tex_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_textint_f);
  if (g_screen) vita2d_free_texture(g_screen);
  if (g_white) vita2d_free_texture(g_white);
  glass_fini();
  fonts_fini();
  vita2d_fini();
}

void gfx_vita_begin(void) {
  ++g_frame;
  free_older_than(FREE_AFTER);
  g_drawing = 1;
  gfx_set_blend(GFX_BLEND_ALPHA);
  if (!g_lit) {
    vita2d_start_drawing();
    vita2d_clear_screen();
    return;
  }
  vita2d_pool_reset();
  vita2d_start_drawing_advanced(g_screen, 0);
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
}

void gfx_vita_end(void) {
  vita2d_end_drawing();
  glass_take();
  if (g_lit) {
    vita2d_start_drawing_advanced(NULL, 0);
    vita2d_draw_texture(g_screen, 0, 0);
    // The layout is 540 rows of the 544: the two above and below it repeat its edges.
    vita2d_draw_texture_part_scale(g_screen, 0, 0, 0, 2.495f, OTPV_SCREEN_W, 0.01f, 1, 200);
    vita2d_draw_texture_part_scale(g_screen, 0, 542, 0, 541.495f, OTPV_SCREEN_W, 0.01f, 1, 200);
    vita2d_end_drawing();
  }
  g_drawing = 0;
  vita2d_common_dialog_update();  // the keyboard, when it is up
  vita2d_swap_buffers();
}

// ---------------------------------------------------------------- frosted glass (GlassBlur.shader)
// Every pass is a scene of its own that adds up the reads of the one before. The pictures stay for the
// next plate once they are made.
static vita2d_texture* g_blur[GFX_BLUR_PASSES];
static GfxTexture g_glass;
static enum { GLASS_NONE, GLASS_ASKED, GLASS_TAKEN } g_glass_state;

static int blur_level(int pass) { return pass < GFX_BLUR_DOWN ? pass + 1 : 2 * GFX_BLUR_DOWN - 1 - pass; }

static int glass_targets(void) {
  for (int i = 0; i < GFX_BLUR_PASSES; ++i) {
    if (g_blur[i]) continue;
    const int w = OTPV_SCREEN_W >> blur_level(i), h = OTPV_SCREEN_H >> blur_level(i);
    g_blur[i] = lit_target(w, h);
    if (!g_blur[i] && free_now()) g_blur[i] = lit_target(w, h);
    if (!g_blur[i]) return 0;
    smooth(g_blur[i]);
    sceGxmTextureSetGammaMode(&g_blur[i]->gxm_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  }
  return 1;
}

static void glass_take(void) {
  if (g_glass_state != GLASS_ASKED) return;
  g_glass_state = GLASS_TAKEN;
  if (!g_lit || !glass_targets()) return;
  vita2d_texture frame = *g_screen;  // read as light, where it is shown as it is
  smooth(&frame);
  sceGxmTextureSetGammaMode(&frame.gxm_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  const vita2d_texture* from = &frame;
  for (int i = 0; i < GFX_BLUR_PASSES; ++i) {
    const GfxBlurTap* taps = i < GFX_BLUR_DOWN ? k_blur_down : k_blur_up;
    const int n = i < GFX_BLUR_DOWN ? GFX_BLUR_DOWN_TAPS : GFX_BLUR_UP_TAPS;
    const float w = (float)vita2d_texture_get_width(from), h = (float)vita2d_texture_get_height(from);
    vita2d_start_drawing_advanced(g_blur[i], 0);
    gfx_set_blend(GFX_BLEND_ALPHA);
    gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
    gfx_set_blend(GFX_BLEND_ADD);
    for (int t = 0; t < n; ++t) {
      vita2d_texture_vertex* v = vertices(4);
      if (!v) break;
      for (int k = 0; k < 4; ++k) {
        const float right = k == 1 || k == 2, low = k >= 2;
        v[k] = (vita2d_texture_vertex){right * OTPV_SCREEN_W, low * OTPV_SCREEN_H, 0.5f, right + taps[t].x / w, low + taps[t].y / h};
      }
      const float weight[4] = {1, 1, 1, taps[t].weight};
      draw_light(from, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, 4, weight);
    }
    vita2d_end_drawing();
    from = g_blur[i];
  }
  gfx_set_blend(GFX_BLEND_ALPHA);
  g_glass.tex = g_blur[GFX_BLUR_PASSES - 1];
  g_glass.w = (int)vita2d_texture_get_width(g_glass.tex);
  g_glass.h = (int)vita2d_texture_get_height(g_glass.tex);
}

int gfx_glass_ready(void) {
  if (g_glass_state == GLASS_NONE) g_glass_state = GLASS_ASKED;
  return g_glass_state == GLASS_TAKEN;
}

const GfxTexture* gfx_glass(void) { return g_glass_state == GLASS_TAKEN && g_glass.tex ? &g_glass : NULL; }
void gfx_glass_release(void) { g_glass_state = GLASS_NONE; }

static void glass_fini(void) {
  for (int i = 0; i < GFX_BLUR_PASSES; ++i)
    if (g_blur[i]) vita2d_free_texture(g_blur[i]);
}

// ---------------------------------------------------------------- shapes
void gfx_rect(float x, float y, float w, float h, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  const float xy[8] = {x, y, x + w, y, x + w, y + h, x, y + h}, uv[8] = {0};
  vita2d_texture_vertex* v = vertices(4);
  if (!v) return;
  for (int i = 0; i < 4; ++i) v[i] = (vita2d_texture_vertex){xy[2 * i], xy[2 * i + 1], 0.5f, uv[2 * i], uv[2 * i + 1]};
  draw(NULL, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, 4, color);
}

// One triangle fan, so that a see-through fill never lies on itself.
void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  if (r <= 0.5f) { gfx_rect(x, y, w, h, color); return; }
  if (r > w * 0.5f) r = w * 0.5f;
  if (r > h * 0.5f) r = h * 0.5f;
  enum { SEG = 8 };
  vita2d_texture_vertex* v = vertices((SEG + 1) * 4);
  if (!v) return;
  const float cx[4] = {x + w - r, x + r, x + r, x + w - r};
  const float cy[4] = {y + h - r, y + h - r, y + r, y + r};
  for (int c = 0, i = 0; c < 4; ++c)
    for (int s = 0; s <= SEG; ++s, ++i) {
      const float a = 1.5707963f * ((float)c + (float)s / SEG);
      v[i] = (vita2d_texture_vertex){cx[c] + cosf(a) * r, cy[c] + sinf(a) * r, 0.5f, 0, 0};
    }
  draw(NULL, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, v, (SEG + 1) * 4, color);
}

void gfx_circle(float cx, float cy, float r, uint32_t color) { gfx_round_rect(cx - r, cy - r, 2 * r, 2 * r, r, color); }

// ---------------------------------------------------------------- single characters
static char g_font_paths[GFX_FONT_FACES][128];
// FreeType's objects are one thread's alone: each reader has its own.
static struct {
  FT_Library lib;
  FT_Face faces[GFX_FONT_FACES];
} g_readers[2];

void gfx_font_load(int face, const char* path) { snprintf(g_font_paths[face], sizeof g_font_paths[face], "%s", path); }

static FT_Face font(int reader, int face) {
  FT_Library* lib = &g_readers[reader].lib;
  FT_Face* f = &g_readers[reader].faces[face];
  if (!*lib && FT_Init_FreeType(lib)) { *lib = NULL; return NULL; }
  if (!*f && FT_New_Face(*lib, g_font_paths[face], 0, f)) *f = NULL;
  return *f;
}

static void fonts_fini(void) {
  for (int r = 0; r < 2; ++r) {
    for (int i = 0; i < GFX_FONT_FACES; ++i)
      if (g_readers[r].faces[i]) FT_Done_Face(g_readers[r].faces[i]);
    if (g_readers[r].lib) FT_Done_FreeType(g_readers[r].lib);
  }
  memset(g_readers, 0, sizeof g_readers);
}

float gfx_glyph_advance(int face, uint32_t c) {
  const FT_Face f = font(0, face);
  if (!f || FT_Load_Char(f, c, FT_LOAD_NO_SCALE)) return 0;
  return (float)f->glyph->metrics.horiAdvance / (float)f->units_per_EM;
}

int gfx_glyph_ink(int face, uint32_t c, float x[2]) {
  const FT_Face f = font(0, face);
  if (!f || FT_Load_Char(f, c, FT_LOAD_NO_SCALE) || f->glyph->metrics.width <= 0) return 0;
  x[0] = (float)f->glyph->metrics.horiBearingX / (float)f->units_per_EM;
  x[1] = x[0] + (float)f->glyph->metrics.width / (float)f->units_per_EM;
  return 1;
}

int gfx_glyph(int reader, int face, uint32_t c, float px, float fx, float fy, GfxGlyph* out) {
  memset(out, 0, sizeof *out);
  const FT_Face f = font(reader, face);
  if (!f || FT_Set_Char_Size(f, 0, (FT_F26Dot6)(px * 64.0f + 0.5f), 72, 72) ||
      FT_Load_Char(f, c, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return 0;
  const FT_GlyphSlot slot = f->glyph;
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

// ---------------------------------------------------------------- textures
static GfxTexture* wrap(vita2d_texture* t) {
  if (!t) return NULL;
  GfxTexture* g = (GfxTexture*)malloc(sizeof(GfxTexture));
  if (!g) { vita2d_free_texture(t); return NULL; }
  smooth(t);
  if (g_lit) sceGxmTextureSetGammaMode(&t->gxm_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  g->tex = t;
  g->w = (int)vita2d_texture_get_width(t);
  g->h = (int)vita2d_texture_get_height(t);
  return g;
}

GfxTexture* gfx_texture_load(const char* path) {
  if (!path || !*path) return NULL;
  vita2d_texture* t = vita2d_load_PNG_file(path);
  if (!t && free_now()) t = vita2d_load_PNG_file(path);  // there may be room now
  return wrap(t);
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
  return wrap(t);
}

GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h) {
  vita2d_texture* t = vita2d_create_empty_texture((unsigned)w, (unsigned)h);
  if (!t && free_now()) t = vita2d_create_empty_texture((unsigned)w, (unsigned)h);
  GfxTexture* g = wrap(t);
  if (!g) return NULL;
  if (px) gfx_texture_write(g, 0, 0, w, h, px);
  else memset(vita2d_texture_get_datap(t), 0, vita2d_texture_get_stride(t) * (unsigned)h);
  return g;
}

void gfx_texture_write(GfxTexture* tex, int x, int y, int w, int h, const uint32_t* px) {
  char* to = (char*)vita2d_texture_get_datap(tex->tex) + x * 4;
  const size_t stride = vita2d_texture_get_stride(tex->tex);
  for (int j = 0; j < h; ++j) memcpy(to + (size_t)(y + j) * stride, px + j * w, (size_t)w * 4);
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  if (tex->tex) free_later(tex->tex);
  free(tex);
}

int gfx_texture_width(const GfxTexture* tex) { return tex ? tex->w : 0; }
int gfx_texture_height(const GfxTexture* tex) { return tex ? tex->h : 0; }

static vita2d_texture_vertex* put_piece(vita2d_texture_vertex* o, const GfxTexture* tex, const GfxPiece* p) {
  const float iw = 1.0f / (float)tex->w, ih = 1.0f / (float)tex->h;
  const vita2d_texture_vertex a = {p->dx, p->dy, 0.5f, p->sx * iw, p->sy * ih};
  const vita2d_texture_vertex b = {p->dx + p->dw, p->dy + p->dh, 0.5f, (p->sx + p->sw) * iw, (p->sy + p->sh) * ih};
  const vita2d_texture_vertex c = {b.x, a.y, 0.5f, b.u, a.v}, d = {a.x, b.y, 0.5f, a.u, b.v};
  *o++ = a;
  *o++ = c;
  *o++ = d;
  *o++ = c;
  *o++ = b;
  *o++ = d;
  return o;
}

void gfx_texture_draw_pieces(const GfxTexture* tex, const GfxPiece* p, int n, uint32_t tint) {
  if (!tex || n <= 0) return;
  vita2d_texture_vertex *v = vertices(n * 6), *o = v;
  if (!v) return;
  for (int i = 0; i < n; ++i) o = put_piece(o, tex, &p[i]);
  draw(tex->tex, SCE_GXM_PRIMITIVE_TRIANGLES, v, n * 6, tint);
}

void gfx_texture_draw_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh, uint32_t tint) {
  if (sw == 0.0f || sh == 0.0f || dw <= 0.0f || dh <= 0.0f) return;
  gfx_settle(&dx, &dw, sw);
  gfx_settle(&dy, &dh, sh);
  const GfxPiece p = {sx, sy, sw, sh, dx, dy, dw, dh};
  gfx_texture_draw_pieces(tex, &p, 1, tint);
}

void gfx_texture_draw(const GfxTexture* tex, float dx, float dy, float dw, float dh, uint32_t tint) {
  if (!tex) return;
  gfx_texture_draw_uv(tex, 0.0f, 0.0f, (float)tex->w, (float)tex->h, dx, dy, dw, dh, tint);
}

static void draw_mesh(const GfxTexture* tex, SceGxmPrimitiveType type, const float* xy, const float* uv, int n, uint32_t tint) {
  vita2d_texture_vertex* v = vertices(n);
  if (!v) return;
  for (int i = 0; i < n; ++i)
    v[i] = (vita2d_texture_vertex){xy[2 * i], xy[2 * i + 1], 0.5f, tex ? uv[2 * i] / (float)tex->w : 0, tex ? uv[2 * i + 1] / (float)tex->h : 0};
  draw(tex ? tex->tex : NULL, type, v, n, tint);
}

void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8], uint32_t tint) {
  if (tex) draw_mesh(tex, SCE_GXM_PRIMITIVE_TRIANGLE_FAN, xy, uv, 4, tint);
}

void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts, uint32_t tint) {
  if (tex && nverts >= 3) draw_mesh(tex, SCE_GXM_PRIMITIVE_TRIANGLES, xy, uv, nverts, tint);
}

void gfx_solid_tris(const float* xy, int nverts, uint32_t color) {
  if (nverts >= 3) draw_mesh(NULL, SCE_GXM_PRIMITIVE_TRIANGLES, xy, NULL, nverts, color);
}

GfxTexture* gfx_texture_load_mem(const void* png_data, int png_size) {
  if (!png_data || png_size <= 0) return NULL;
  vita2d_texture* t = vita2d_load_PNG_buffer(png_data);
  if (!t && free_now()) t = vita2d_load_PNG_buffer(png_data);
  return wrap(t);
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
  // The two targets are of values; what is shown of them is read as light like any texture.
  if (g_lit) sceGxmTextureSetGammaMode(&g_m_comp_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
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
    if (sceGxmShaderPatcherCreateFragmentProgram(patcher, k[i].id, i == MP_SHOW ? g_output : SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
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
  sceGxmTextureSetGammaMode(&t, SCE_GXM_TEXTURE_GAMMA_NONE);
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

void gfx_model_show(float x, float y, float scale, float alpha) {
  if (g_model_state != 1 || alpha <= 0.0f) return;
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)vita2d_pool_memalign(4 * sizeof *v, sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].u = (i & 1) ? 1.0f : 0.0f;
    v[i].v = (i & 2) ? 1.0f : 0.0f;
    v[i].x = x + v[i].u * (float)MODEL_COMP * scale;
    v[i].y = y + v[i].v * (float)MODEL_COMP * scale;
    v[i].z = 0.5f;
  }
  SceGxmContext* ctx = vita2d_get_context();
  model_program(MP_SHOW, (float)OTPV_SCREEN_W, (float)OTPV_SCREEN_H, alpha > 1.0f ? 1.0f : alpha);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_comp_tex);
  sceGxmSetVertexStream(ctx, 0, v);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}
