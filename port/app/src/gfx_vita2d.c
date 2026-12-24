#include "gfx.h"
#include "gfx_blur.h"
#include "gfx_settle.h"
#include "gpu_heap.h"
#include "log_vita.h"
#include "pictures.h"

#include <arm_neon.h>
#include <math.h>
#include <pthread.h>
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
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
extern SceGxmFragmentProgram* _vita2d_textureFragmentProgram;
extern const SceGxmProgramParameter* _vita2d_colorWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureTintColorParam;
extern void matrix_init_orthographic(float* m, float left, float right, float bottom, float top,
                                     float near, float far);

static SceGxmShaderPatcherId g_pid_color_f, g_pid_tex_f, g_pid_textint_f;

struct GfxTexture {
  SceGxmTexture tex;
  GpuPiece* mem;  // NULL: of one of the blur's targets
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
static SceGxmFragmentProgram *g_fp_alpha, *g_fp_add, *g_fp_show;
static SceGxmFragmentProgram* g_fp;
static GfxTexture* g_white;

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

static void smooth(SceGxmTexture* t) {
  sceGxmTextureSetMinFilter(t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
  sceGxmTextureSetVAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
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

static int glass_targets(void);
static void heap_init(void);
static int ring_init(void);

static int free_cdram_kb(void) {
  SceKernelFreeMemorySizeInfo left = {0};
  left.size = (int)sizeof left;
  return sceKernelGetFreeMemorySize(&left) >= 0 ? left.size_cdram / 1024 : 0;
}

void gfx_vita_init(void) {
  const int before = free_cdram_kb();
  vita2d_init();
  const int begun = free_cdram_kb();
  vita2d_set_clear_color(OTPV_RGB(0, 0, 0));
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &g_pid_color_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &texture_f_gxp_start, &g_pid_tex_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &texture_tint_f_gxp_start, &g_pid_textint_f);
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
  if (sceGxmShaderPatcherCreateFragmentProgram(patcher, g_pid_tex_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, NULL,
                                               &texture_v_gxp_start, &g_fp_show) < 0) g_fp_show = _vita2d_textureFragmentProgram;
  // What the GPU draws into comes first, the textures get what is left.
  const int glass = g_lit && glass_targets(), model = gfx_model_ready(), ring = ring_init(), left = free_cdram_kb();
  heap_init();
  uint32_t white[64];
  memset(white, 0xFF, sizeof white);
  g_white = gfx_texture_create(white, 8, 8);
  log_line("graphics: linear light %d, blur %d, model %d, vertices %d; video memory %d KB, %d after the display, %d after the targets, for textures %u",
           g_lit, glass, model, ring, before, begun, left, (unsigned)(gpu_heap_size() / 1024));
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

// ---------------------------------------------------------------- the frame's corners, and the GPU's place
// vita2d's pool starts over at the same place every frame, while the GPU is still up to two frames behind:
// on the console the shapes of a frame it had not drawn yet were written over with the next one's, and
// jumped about. (An emulator reads them as they are drawn.) Here a frame has a part of its own, and it is
// used again only when the GPU says that it is through with it.
#define RINGS 3
#define RING_BYTES (768 * 1024)
static struct { SceUID uid; char* base; } g_ring_mem;
static SceGxmNotification g_fence[RINGS];  // written by the GPU at the end of the frame that used the part
static int g_ring;                         // the part of the frame being drawn
static unsigned g_ring_at, g_ring_most, g_frame;
static int g_lost;                         // draws that found no room
static int g_gpu_wait_us;

static int ring_init(void) {
  void* base = NULL;
  g_ring_mem.uid = sceKernelAllocMemBlock("otpv_corners", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, RINGS * RING_BYTES, NULL);
  if (g_ring_mem.uid < 0 || sceKernelGetMemBlockBase(g_ring_mem.uid, &base) < 0 ||
      sceGxmMapMemory(base, RINGS * RING_BYTES, SCE_GXM_MEMORY_ATTRIB_READ) < 0) return 0;
  g_ring_mem.base = (char*)base;
  volatile unsigned* region = sceGxmGetNotificationRegion();
  for (int i = 0; i < RINGS; ++i) {
    g_fence[i].address = region + i;
    g_fence[i].value = 0;
    *g_fence[i].address = 0;
  }
  return 1;
}

static void ring_turn(void) {
  g_ring = (g_ring + 1) % RINGS;
  if (g_ring_at > g_ring_most) g_ring_most = g_ring_at;
  g_ring_at = 0;
  const uint64_t since = sceKernelGetProcessTimeWide();
  if (g_fence[g_ring].value && *g_fence[g_ring].address != g_fence[g_ring].value) sceGxmNotificationWait(&g_fence[g_ring]);
  g_gpu_wait_us += (int)(sceKernelGetProcessTimeWide() - since);
}

// Ends the frame's last scene, which tells when all of the frame is drawn.
static void ring_end_scene(void) {
  g_fence[g_ring].value = g_frame;
  sceGxmEndScene(vita2d_get_context(), NULL, &g_fence[g_ring]);
}

static vita2d_texture_vertex* ring_take(int n) {
  const unsigned bytes = (unsigned)n * sizeof(vita2d_texture_vertex);
  if (!g_ring_mem.base || g_ring_at + bytes > RING_BYTES) {
    ++g_lost;
    return NULL;
  }
  g_ring_at += bytes;
  return (vita2d_texture_vertex*)(g_ring_mem.base + g_ring * RING_BYTES + g_ring_at - bytes);
}

// For `n` corners: in the GPU's memory, or, while shapes are cut, in the CPU's. The first is slow to read.
static int g_clipping;
#define UNCUT 4096
static vita2d_texture_vertex g_uncut[UNCUT];
static vita2d_texture_vertex* vertices(int n) {
  if (g_clipping) return n <= UNCUT ? g_uncut : NULL;
  return ring_take(n);
}

// The GPU's own clipping goes by tiles of 32 pixels, so the shapes are cut here.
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

// Triangles cut to the rows and as triangles again, where the GPU reads them. NULL when nothing is left.
static const vita2d_texture_vertex* clipped(const vita2d_texture_vertex* v, int* n) {
  int inside = 1;
  for (int i = 0; i < *n && inside; ++i) inside = v[i].y >= g_clip_top && v[i].y <= g_clip_bottom;
  if (inside) {
    vita2d_texture_vertex* same = ring_take(*n);
    if (same) memcpy(same, v, (size_t)*n * sizeof *v);
    return same;
  }
  const vita2d_texture_vertex* first = NULL;
  int count = 0;
  for (int i = 0; i + 3 <= *n; i += 3) {
    vita2d_texture_vertex below[4], left[5];
    const int k = cut(below, cut(v + i, 3, g_clip_top, 1, below), g_clip_bottom, -1, left);
    if (k < 3) continue;
    vita2d_texture_vertex* out = ring_take((k - 2) * 3);
    if (!out) break;
    if (!first) first = out;
    for (int j = 1; j + 1 < k; ++j) {
      *out++ = left[0];
      *out++ = left[j];
      *out++ = left[j + 1];
      count += 3;
    }
  }
  *n = count;
  return first;
}

// ---------------------------------------------------------------- draws
// A draw costs the CPU about as much as a hundred corners. Those that follow one another with the same
// texture, blending and colour are one; and what is set for a scene already is not set again.
static struct {
  const SceGxmTexture* tex;
  SceGxmFragmentProgram* fp;
  float color[4];
  const vita2d_texture_vertex* first;
  int n;
} g_batch;
static struct {
  int ready;  // the vertex program and its projection are
  SceGxmFragmentProgram* fp;
  SceGxmTexture tex;
  int has_tex, has_color;
  float color[4];
} g_set;
static int g_draws, g_calls, g_corners;

// Another scene, or a draw of another kind: nothing is set.
static void unset(void) { g_set.ready = g_set.has_tex = g_set.has_color = 0; g_set.fp = NULL; }

static void flush(void) {
  static float wvp[16];
  if (!g_batch.n) return;
  SceGxmContext* ctx = vita2d_get_context();
  void* buf = NULL;
  if (!g_set.ready) {
    if (wvp[15] == 0) matrix_init_orthographic(wvp, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, 0, 0, 1);
    sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
    if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureWvpParam, 0, 16, wvp);
    g_set.ready = 1;
  }
  if (g_set.fp != g_batch.fp) {
    sceGxmSetFragmentProgram(ctx, g_batch.fp);
    g_set.fp = g_batch.fp;
    g_set.has_color = 0;
  }
  if (!g_set.has_color || memcmp(g_set.color, g_batch.color, sizeof g_set.color)) {
    if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureTintColorParam, 0, 4, g_batch.color);
    memcpy(g_set.color, g_batch.color, sizeof g_set.color);
    g_set.has_color = 1;
  }
  if (!g_set.has_tex || memcmp(&g_set.tex, g_batch.tex, sizeof g_set.tex)) {
    sceGxmSetFragmentTexture(ctx, 0, g_batch.tex);
    g_set.tex = *g_batch.tex;
    g_set.has_tex = 1;
  }
  sceGxmSetVertexStream(ctx, 0, g_batch.first);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), (unsigned)g_batch.n);
  ++g_draws;
  g_corners += g_batch.n;
  g_batch.n = 0;
}

// Triangles with u, v of 0..1; no texture: the tint alone.
static void draw_light(const SceGxmTexture* tex, const vita2d_texture_vertex* v, int n, const float color[4]) {
  if (!tex && g_white) tex = &g_white->tex;
  if (!tex || !g_fp || !v || n < 3 || color[3] <= 0.0f) return;
  if (g_clipping && !(v = clipped(v, &n))) return;
  ++g_calls;
  if (g_batch.n && v == g_batch.first + g_batch.n && g_batch.n + n <= 60000 && tex == g_batch.tex && g_fp == g_batch.fp &&
      !memcmp(color, g_batch.color, sizeof g_batch.color)) {
    g_batch.n += n;
    return;
  }
  flush();
  g_batch.tex = tex;
  g_batch.fp = g_fp;
  memcpy(g_batch.color, color, sizeof g_batch.color);
  g_batch.first = v;
  g_batch.n = n;
}

static void draw(const SceGxmTexture* tex, const vita2d_texture_vertex* v, int n, uint32_t tint) {
  const float color[4] = {light_of(tint), light_of(tint >> 8), light_of(tint >> 16), (float)(tint >> 24) / 255.0f};
  draw_light(tex, v, n, color);
}

// Corners 0 1 2 3 around a shape as two triangles.
static const uint8_t k_quad[6] = {0, 1, 2, 0, 2, 3};

// ---------------------------------------------------------------- textures' memory
// The GPU may still read a texture that is given back: its memory goes FREE_AFTER frames later.
#define FREE_AFTER (RINGS + 1)
#define MORE_BYTES (8u << 20)      // a further block, of the main memory
#define KEEP_CDRAM (3u << 20)      // for the system's dialogs
typedef struct Freed {
  struct Freed* next;
  GpuPiece* mem;
  unsigned frame;
} Freed;
static Freed* g_freed;
static int g_drawing;
static SceUID g_block_uids[16];
static int g_block_count, g_refused;

static int heap_block(SceKernelMemBlockType type, uint32_t size) {
  void* base = NULL;
  if (g_block_count == (int)(sizeof g_block_uids / sizeof *g_block_uids)) return 0;
  const SceUID uid = sceKernelAllocMemBlock("otpv_textures", type, size, NULL);
  if (uid < 0) return 0;
  if (sceKernelGetMemBlockBase(uid, &base) >= 0 && sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ) >= 0) {
    if (gpu_heap_add(base, size)) {
      g_block_uids[g_block_count++] = uid;
      return 1;
    }
    sceGxmUnmapMemory(base);
  }
  sceKernelFreeMemBlock(uid);
  return 0;
}

// All of the video memory that is left, in one block.
static void heap_init(void) {
  SceKernelFreeMemorySizeInfo left = {0};
  left.size = (int)sizeof left;
  uint32_t size = 112u << 20;
  if (sceKernelGetFreeMemorySize(&left) >= 0 && left.size_cdram > 0 && (uint32_t)left.size_cdram < size) size = (uint32_t)left.size_cdram;
  size = size > KEEP_CDRAM ? (size - KEEP_CDRAM) & ~(256u * 1024 - 1) : 0;
  while (size >= 4u << 20 && !heap_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size)) size -= 1u << 20;
}

static void free_older_than(unsigned age) {
  int gave = 0;
  for (Freed** at = &g_freed; *at;) {
    Freed* f = *at;
    if (g_frame - f->frame < age) { at = &f->next; continue; }
    *at = f->next;
    gpu_heap_give(f->mem);
    free(f);
    gave = 1;
  }
  // The main memory goes back to whoever needs it, with one block kept for the next screen.
  for (void* base; gave && g_block_count > 2 && (base = gpu_heap_drop());) {
    sceGxmUnmapMemory(base);
    sceKernelFreeMemBlock(g_block_uids[--g_block_count]);
  }
}

static void free_later(GpuPiece* mem) {
  Freed* f = mem ? (Freed*)malloc(sizeof *f) : NULL;
  if (!f) return;  // lost rather than pulled away from the GPU
  f->mem = mem;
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

static GpuPiece* heap_take(uint32_t size) {
  GpuPiece* p = gpu_heap_take(size);
  if (p) return p;
  // What earlier frames gave back may be enough: a scene drops its pictures and takes the next one's at once.
  if (free_now() && (p = gpu_heap_take(size))) return p;
  // Not enough video memory: the GPU reads the main memory as well, uncached, so that it sees what was written.
  const uint32_t block = size > MORE_BYTES ? (size + 0xFFFFF) & ~0xFFFFFu : MORE_BYTES;
  if (heap_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, block) && (p = gpu_heap_take(size))) return p;
  if (!g_refused++) log_line("textures: no room for %u KB, %u of %u KB in use", (unsigned)(size / 1024), (unsigned)(gpu_heap_used() / 1024), (unsigned)(gpu_heap_size() / 1024));
  return NULL;
}

void gfx_vita_stats(GfxVitaStats* out) {
  *out = (GfxVitaStats){.draws = g_draws, .calls = g_calls, .corners = g_corners, .gpu_wait_us = g_gpu_wait_us, .lost = g_lost, .refused = g_refused,
                        .texture_kb = (int)(gpu_heap_used() / 1024), .texture_kb_of = (int)(gpu_heap_size() / 1024),
                        .texture_blocks = g_block_count, .ring_kb = (int)(g_ring_most / 1024)};
  g_draws = g_calls = g_corners = g_gpu_wait_us = 0;
}

void gfx_vita_fini(void) {
  free_now();
  vita2d_wait_rendering_done();
  model_fini();
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  if (g_fp_alpha) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_alpha);
  if (g_fp_add) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_add);
  if (g_fp_show && g_fp_show != _vita2d_textureFragmentProgram) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_show);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_color_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_tex_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_textint_f);
  if (g_screen) vita2d_free_texture(g_screen);
  gpu_heap_forget();
  while (g_block_count) {
    void* base = NULL;
    const SceUID uid = g_block_uids[--g_block_count];
    if (sceKernelGetMemBlockBase(uid, &base) >= 0) sceGxmUnmapMemory(base);
    sceKernelFreeMemBlock(uid);
  }
  if (g_ring_mem.base) {
    sceGxmUnmapMemory(g_ring_mem.base);
    sceKernelFreeMemBlock(g_ring_mem.uid);
    g_ring_mem.base = NULL;
  }
  glass_fini();
  fonts_fini();
  vita2d_fini();
}

static int g_whole;  // gfx_whole_screen, for this frame
void gfx_whole_screen(void) { g_whole = 1; }

void gfx_vita_begin(void) {
  ++g_frame;
  g_whole = 0;
  ring_turn();
  free_older_than(FREE_AFTER);
  g_drawing = 1;
  unset();
  gfx_set_blend(GFX_BLEND_ALPHA);
  if (!g_lit) {
    vita2d_start_drawing();
    vita2d_clear_screen();
    return;
  }
  vita2d_start_drawing_advanced(g_screen, 0);
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
}

// The finished picture onto the display, as it is: nothing is blended.
static void show_screen(void) {
  // The layout is 540 rows of the 544: the two above and below it repeat its edges.
  static const float rows[3][4] = {{0, 544, 0, 1}, {0, 2, 2.5f / 544, 2.5f / 544}, {542, 544, 541.5f / 544, 541.5f / 544}};
  static float wvp[16];
  SceGxmContext* ctx = vita2d_get_context();
  void* buf = NULL;
  vita2d_texture_vertex* v = ring_take(18);
  if (!v) return;
  for (int k = 0; k < 18; ++k) {
    const int c = k_quad[k % 6], right = c == 1 || c == 2, low = c >= 2;
    const float* row = rows[k / 6];
    v[k] = (vita2d_texture_vertex){right * (float)OTPV_SCREEN_W, row[low], 0.5f, (float)right, row[2 + low]};
  }
  if (wvp[15] == 0) matrix_init_orthographic(wvp, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, 0, 0, 1);
  sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
  sceGxmSetFragmentProgram(ctx, g_fp_show);
  if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureWvpParam, 0, 16, wvp);
  sceGxmSetFragmentTexture(ctx, 0, &g_screen->gxm_tex);
  sceGxmSetVertexStream(ctx, 0, v);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), g_whole ? 6 : 18);
}

void gfx_vita_end(void) {
  flush();
  if (g_lit) {
    vita2d_end_drawing();
    glass_take();
    vita2d_start_drawing_advanced(NULL, 0);
    show_screen();
  }
  ring_end_scene();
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
    if (!g_blur[i]) return 0;
    smooth(&g_blur[i]->gxm_tex);
    sceGxmTextureSetGammaMode(&g_blur[i]->gxm_tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  }
  return 1;
}

static void glass_take(void) {
  if (g_glass_state != GLASS_ASKED) return;
  g_glass_state = GLASS_TAKEN;
  if (!g_lit || !glass_targets()) return;
  SceGxmTexture frame = g_screen->gxm_tex;  // read as light, where it is shown as it is
  smooth(&frame);
  sceGxmTextureSetGammaMode(&frame, SCE_GXM_TEXTURE_GAMMA_BGR);
  const SceGxmTexture* from = &frame;
  float w = OTPV_SCREEN_W, h = OTPV_SCREEN_H;
  for (int i = 0; i < GFX_BLUR_PASSES; ++i) {
    const GfxBlurTap* taps = i < GFX_BLUR_DOWN ? k_blur_down : k_blur_up;
    const int n = i < GFX_BLUR_DOWN ? GFX_BLUR_DOWN_TAPS : GFX_BLUR_UP_TAPS;
    vita2d_start_drawing_advanced(g_blur[i], 0);
    unset();
    gfx_set_blend(GFX_BLEND_ALPHA);
    gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
    gfx_set_blend(GFX_BLEND_ADD);
    for (int t = 0; t < n; ++t) {
      vita2d_texture_vertex* v = ring_take(6);
      if (!v) break;
      for (int k = 0; k < 6; ++k) {
        const int c = k_quad[k];
        const float right = c == 1 || c == 2, low = c >= 2;
        v[k] = (vita2d_texture_vertex){right * OTPV_SCREEN_W, low * OTPV_SCREEN_H, 0.5f, right + taps[t].x / w, low + taps[t].y / h};
      }
      const float weight[4] = {1, 1, 1, taps[t].weight};
      draw_light(from, v, 6, weight);
    }
    flush();
    vita2d_end_drawing();
    from = &g_blur[i]->gxm_tex;
    w = (float)(OTPV_SCREEN_W >> blur_level(i));
    h = (float)(OTPV_SCREEN_H >> blur_level(i));
  }
  gfx_set_blend(GFX_BLEND_ALPHA);
  g_glass.tex = g_blur[GFX_BLUR_PASSES - 1]->gxm_tex;
  g_glass.w = (int)w;
  g_glass.h = (int)h;
}

int gfx_glass_ready(void) {
  if (g_glass_state == GLASS_NONE) g_glass_state = GLASS_ASKED;
  return g_glass_state == GLASS_TAKEN;
}

const GfxTexture* gfx_glass(void) { return g_glass_state == GLASS_TAKEN && g_glass.w ? &g_glass : NULL; }
void gfx_glass_release(void) { g_glass_state = GLASS_NONE; }

static void glass_fini(void) {
  for (int i = 0; i < GFX_BLUR_PASSES; ++i)
    if (g_blur[i]) vita2d_free_texture(g_blur[i]);
}

// ---------------------------------------------------------------- shapes
void gfx_rect(float x, float y, float w, float h, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  const float xy[8] = {x, y, x + w, y, x + w, y + h, x, y + h};
  vita2d_texture_vertex* v = vertices(6);
  if (!v) return;
  for (int i = 0; i < 6; ++i) v[i] = (vita2d_texture_vertex){xy[2 * k_quad[i]], xy[2 * k_quad[i] + 1], 0.5f, 0, 0};
  draw(NULL, v, 6, color);
}

// Triangles from one corner, so that a see-through fill never lies on itself.
void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  if (r <= 0.5f) { gfx_rect(x, y, w, h, color); return; }
  if (r > w * 0.5f) r = w * 0.5f;
  if (r > h * 0.5f) r = h * 0.5f;
  enum { SEG = 8, N = (SEG + 1) * 4 };
  float at[N][2];
  vita2d_texture_vertex* v = vertices((N - 2) * 3);
  if (!v) return;
  const float cx[4] = {x + w - r, x + r, x + r, x + w - r};
  const float cy[4] = {y + h - r, y + h - r, y + r, y + r};
  for (int c = 0, i = 0; c < 4; ++c)
    for (int s = 0; s <= SEG; ++s, ++i) {
      const float a = 1.5707963f * ((float)c + (float)s / SEG);
      at[i][0] = cx[c] + cosf(a) * r;
      at[i][1] = cy[c] + sinf(a) * r;
    }
  for (int i = 0; i < (N - 2) * 3; ++i) {
    const float* p = at[i % 3 ? i / 3 + i % 3 : 0];
    v[i] = (vita2d_texture_vertex){p[0], p[1], 0.5f, 0, 0};
  }
  draw(NULL, v, (N - 2) * 3, color);
}

void gfx_circle(float cx, float cy, float r, uint32_t color) { gfx_round_rect(cx - r, cy - r, 2 * r, 2 * r, r, color); }

// ---------------------------------------------------------------- single characters
// A font is 6 to 14 MB, of which a screen needs some dozen KB from all over it. They are read in blocks that
// stay, so that a character costs the memory card one read at most.
#define FONT_BLOCK (16 * 1024)
#define FONT_BLOCKS 64
static struct {
  char path[128];
  SceUID file;
  unsigned size, clock;
  pthread_mutex_t lock;
  uint8_t* data;                 // FONT_BLOCKS of them
  int of[FONT_BLOCKS];           // which block of the file each is, plus 1
  unsigned used[FONT_BLOCKS];
} g_fonts[GFX_FONT_FACES];
// FreeType's objects are one thread's alone: each reader has its own.
static struct {
  FT_Library lib;
  FT_Face faces[GFX_FONT_FACES];
  FT_StreamRec streams[GFX_FONT_FACES];
} g_readers[GFX_READERS];

void gfx_font_load(int face, const char* path) {
  snprintf(g_fonts[face].path, sizeof g_fonts[face].path, "%s", path);
  pthread_mutex_init(&g_fonts[face].lock, NULL);
  g_fonts[face].data = (uint8_t*)malloc(FONT_BLOCK * FONT_BLOCKS);
  g_fonts[face].file = sceIoOpen(path, SCE_O_RDONLY, 0);
  g_fonts[face].size = g_fonts[face].file >= 0 ? (unsigned)sceIoLseek(g_fonts[face].file, 0, SCE_SEEK_END) : 0;
}

static unsigned long font_read(FT_Stream stream, unsigned long at, unsigned char* to, unsigned long n) {
  const int face = (int)(intptr_t)stream->descriptor.pointer;
  unsigned long got = 0;
  if (!n) return at > g_fonts[face].size;  // a seek: 0 is well
  if (n > FONT_BLOCK * 4) {  // a table, read once
    const int k = sceIoPread(g_fonts[face].file, to, n, (SceOff)at);
    return k > 0 ? (unsigned long)k : 0;
  }
  pthread_mutex_lock(&g_fonts[face].lock);
  while (got < n && at < g_fonts[face].size) {
    const int block = (int)(at / FONT_BLOCK) + 1;
    int slot = 0;
    for (int i = 0; i < FONT_BLOCKS; ++i) {
      if (g_fonts[face].of[i] == block) { slot = i; break; }
      if (g_fonts[face].used[i] < g_fonts[face].used[slot]) slot = i;
    }
    uint8_t* data = g_fonts[face].data + slot * FONT_BLOCK;
    if (g_fonts[face].of[slot] != block) {
      g_fonts[face].of[slot] = 0;
      if (sceIoPread(g_fonts[face].file, data, FONT_BLOCK, (SceOff)(block - 1) * FONT_BLOCK) <= 0) break;
      g_fonts[face].of[slot] = block;
    }
    g_fonts[face].used[slot] = ++g_fonts[face].clock;
    unsigned long k = FONT_BLOCK - at % FONT_BLOCK;
    if (k > n - got) k = n - got;
    if (k > g_fonts[face].size - at) k = g_fonts[face].size - at;
    memcpy(to + got, data + at % FONT_BLOCK, k);
    got += k;
    at += k;
  }
  pthread_mutex_unlock(&g_fonts[face].lock);
  return got;
}
static void font_close(FT_Stream stream) { (void)stream; }

static FT_Face font(int reader, int face) {
  FT_Library* lib = &g_readers[reader].lib;
  FT_Face* f = &g_readers[reader].faces[face];
  if (*f) return *f;
  if (!g_fonts[face].size || !g_fonts[face].data) return NULL;
  if (!*lib && FT_Init_FreeType(lib)) { *lib = NULL; return NULL; }
  FT_StreamRec* stream = &g_readers[reader].streams[face];
  memset(stream, 0, sizeof *stream);
  stream->size = g_fonts[face].size;
  stream->descriptor.pointer = (void*)(intptr_t)face;
  stream->read = font_read;
  stream->close = font_close;
  FT_Open_Args args;
  memset(&args, 0, sizeof args);
  args.flags = FT_OPEN_STREAM;
  args.stream = stream;
  if (FT_Open_Face(*lib, &args, 0, f)) *f = NULL;
  return *f;
}

static void fonts_fini(void) {
  for (int r = 0; r < GFX_READERS; ++r) {
    for (int i = 0; i < GFX_FONT_FACES; ++i)
      if (g_readers[r].faces[i]) FT_Done_Face(g_readers[r].faces[i]);
    if (g_readers[r].lib) FT_Done_FreeType(g_readers[r].lib);
  }
  memset(g_readers, 0, sizeof g_readers);
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    if (g_fonts[i].file >= 0) sceIoClose(g_fonts[i].file);
    free(g_fonts[i].data);
    g_fonts[i].data = NULL;
    g_fonts[i].size = 0;
  }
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
static int stride_of(int w) { return (w + 7) & ~7; }  // in pixels, as GXM has it for one stored in rows

GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h) {
  if (w < 1 || h < 1 || w > 4096 || h > 4096) return NULL;
  GfxTexture* g = (GfxTexture*)calloc(1, sizeof *g);
  if (!g) return NULL;
  const uint32_t size = (uint32_t)stride_of(w) * (uint32_t)h * 4;
  g->mem = heap_take(size);
  if (!g->mem || sceGxmTextureInitLinear(&g->tex, gpu_heap_at(g->mem), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, (unsigned)w, (unsigned)h, 0) < 0) {
    gpu_heap_give(g->mem);
    free(g);
    return NULL;
  }
  g->w = w;
  g->h = h;
  smooth(&g->tex);
  if (g_lit) sceGxmTextureSetGammaMode(&g->tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  if (!px) memset(gpu_heap_at(g->mem), 0, size);
  else if (stride_of(w) == w) memcpy(gpu_heap_at(g->mem), px, size);
  else gfx_texture_write(g, 0, 0, w, h, px);
  return g;
}

void gfx_texture_write(GfxTexture* tex, int x, int y, int w, int h, const uint32_t* px) {
  uint32_t* to = (uint32_t*)gpu_heap_at(tex->mem) + x;
  const int stride = stride_of(tex->w);
  for (int j = 0; j < h; ++j) memcpy(to + (y + j) * stride, px + j * w, (size_t)w * 4);
}

GfxTexture* gfx_texture_load_mem(const void* data, int size) {
  int w = 0, h = 0;
  uint32_t* px = data ? pictures_decode(data, size, &w, &h) : NULL;
  GfxTexture* g = px ? gfx_texture_create(px, w, h) : NULL;
  free(px);
  return g;
}

static void* read_file(const char* path, int* size) {
  const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
  if (f < 0) return NULL;
  const int n = (int)sceIoLseek(f, 0, SCE_SEEK_END);
  void* data = n > 0 && n < 64 << 20 ? malloc((size_t)n) : NULL;
  sceIoLseek(f, 0, SCE_SEEK_SET);
  int got = 0;
  for (int k; data && got < n && (k = sceIoRead(f, (char*)data + got, (SceSize)(n - got))) > 0;) got += k;
  sceIoClose(f);
  if (data && got == n) {
    *size = n;
    return data;
  }
  free(data);
  return NULL;
}

GfxTexture* gfx_texture_load(const char* path) {
  int size = 0;
  void* data = path && *path ? read_file(path, &size) : NULL;
  GfxTexture* g = gfx_texture_load_mem(data, size);
  free(data);
  return g;
}

// Every pixel the mean of k x k of `bpp` bytes (red first; 1: grey).
static GfxTexture* averaged(const unsigned char* src, int stride, int bpp, int w, int h, int k) {
  uint32_t* px = (uint32_t*)malloc((size_t)w * (size_t)h * 4);
  if (!px) return NULL;
  const unsigned n = (unsigned)(k * k);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      unsigned sum[4] = {0, 0, 0, bpp == 4 ? 0u : 255u * n};
      for (int j = 0; j < k; ++j) {
        const unsigned char* p = src + (y * k + j) * stride + x * k * bpp;
        for (int i = 0; i < k; ++i, p += bpp)
          for (int c = 0; c < bpp; ++c) sum[c] += p[c];
      }
      if (bpp == 1) sum[1] = sum[2] = sum[0];
      px[y * w + x] = OTPV_RGBA(sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n);
    }
  GfxTexture* g = gfx_texture_create(px, w, h);
  free(px);
  return g;
}

GfxTexture* gfx_picture_load(const char* path) {
  int size = 0, w = 0, h = 0;
  unsigned char* data = path && *path ? (unsigned char*)read_file(path, &size) : NULL;
  if (!data) return NULL;
  GfxTexture* g = NULL;
  if (size > 2 && data[0] == 0xFF && data[1] == 0xD8) {
    // vita2d's libjpeg is several times as fast as the other; into memory the CPU reads quickly.
    vita2d_texture_set_alloc_memblock_type(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW);
    vita2d_texture* t = vita2d_load_JPEG_buffer(data, (unsigned long)size);
    if (t) {
      w = (int)vita2d_texture_get_width(t);
      h = (int)vita2d_texture_get_height(t);
      const int kx = w / OTPV_SCREEN_W, ky = h / 540, k = kx < ky ? kx : ky, by = k < 1 ? 1 : k;
      // it decodes to three bytes a pixel, red first, or, a grey one, to one
      const int bpp = vita2d_texture_get_format(t) == SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR ? 3 : 1;
      g = averaged((const unsigned char*)vita2d_texture_get_datap(t), (int)vita2d_texture_get_stride(t), bpp, w / by, h / by, by);
      vita2d_free_texture(t);
    }
  } else {
    uint32_t* px = pictures_is_webp(data, size) ? NULL : pictures_decode(data, size, &w, &h);
    const int kx = w / OTPV_SCREEN_W, ky = h / 540, k = kx < ky ? kx : ky;
    if (px) g = k < 2 ? gfx_texture_create(px, w, h) : averaged((const unsigned char*)px, w * 4, 4, w / k, h / k, k);
    free(px);
  }
  free(data);
  return g;
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  flush();  // what waits to be drawn may be of it
  g_set.has_tex = 0;
  free_later(tex->mem);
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
  if (!(tint >> 24)) return;
  vita2d_texture_vertex *v = vertices(n * 6), *o = v;
  if (!v) return;
  for (int i = 0; i < n; ++i) o = put_piece(o, tex, &p[i]);
  draw(&tex->tex, v, n * 6, tint);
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

static void draw_mesh(const GfxTexture* tex, const float* xy, const float* uv, int n, uint32_t tint) {
  if (!(tint >> 24)) return;
  vita2d_texture_vertex* v = vertices(n);
  if (!v) return;
  const float iw = tex ? 1.0f / (float)tex->w : 0, ih = tex ? 1.0f / (float)tex->h : 0;
  for (int i = 0; i < n; ++i)
    v[i] = (vita2d_texture_vertex){xy[2 * i], xy[2 * i + 1], 0.5f, tex ? uv[2 * i] * iw : 0, tex ? uv[2 * i + 1] * ih : 0};
  draw(tex ? &tex->tex : NULL, v, n, tint);
}

void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8], uint32_t tint) {
  float p[12], t[12];
  for (int i = 0; i < 6; ++i) {
    p[2 * i] = xy[2 * k_quad[i]];
    p[2 * i + 1] = xy[2 * k_quad[i] + 1];
    t[2 * i] = uv[2 * k_quad[i]];
    t[2 * i + 1] = uv[2 * k_quad[i] + 1];
  }
  if (tex) draw_mesh(tex, p, t, 6, tint);
}

void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts, uint32_t tint) {
  if (tex && nverts >= 3) draw_mesh(tex, xy, uv, nverts, tint);
}

void gfx_solid_tris(const float* xy, int nverts, uint32_t color) {
  if (nverts >= 3) draw_mesh(NULL, xy, NULL, nverts, color);
}

// ---------------------------------------------------------------- model target (3D Don)
// DonView.cs / DonModel.shader / DonComposite.shader on GXM. vita2d has no shader for the
// composite, but its passes are plain blends of vita2d's own programs:
//   model      depth-tested triangles into a 640x640 target, 4 samples a pixel, resolved on store
//   footprint  four taps a quarter screen pixel out, each at 0.25, added
//   rim        sixteen taps `thickness` texels out, alpha only, kept by MAX
//   show       One / OneMinusSrcAlpha
// Geometry lives in a ring of its own: the model is drawn before the frame's part is begun. A frame has one
// model at most, and the GPU is RINGS - 1 frames behind at most.
// The composite is made only where the model is; it is most of what the GPU has to do for the Don.
#define MODEL_COMP (GFX_MODEL_SIZE / 2 + 8)
#define MODEL_RING (RINGS + 1)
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
static int g_model_ring = 0;
static unsigned int g_model_used = 0;
static float g_m_from[2], g_m_to[2];  // where the model is, in target pixels
static float g_m_area[4];             // and the composite, in its own: x0, y0, x1, y1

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
  const unsigned int at = (g_model_used + 15u) & ~15u;
  if (at + size > MODEL_RING_BYTES) {
    ++g_lost;
    return NULL;
  }
  g_model_used = at + size;
  return (char*)g_m_ring.base + g_model_ring * MODEL_RING_BYTES + at;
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
  g_model_ring = (g_model_ring + 1) % MODEL_RING;
  g_model_used = 0;
  g_m_from[0] = g_m_from[1] = GFX_MODEL_SIZE;
  g_m_to[0] = g_m_to[1] = 0;
  sceGxmBeginScene(ctx, 0, g_m_target_rt, NULL, NULL, NULL, &g_m_target_sfc, &g_m_depth_sfc);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
  sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
  model_clear(MP_CLEAR_MS, (float)GFX_MODEL_SIZE);
}

// Copies them for the GPU, `size` floats each: x, y, a z of 0.98 (near) to 0.02, and then u, v or, with four
// floats, a colour. Notes how far they reach.
static void model_vertices(float* out, int size, const GfxModelVertex* v, int n, uint32_t color) {
  static const float SCALE[4] = {1, 1, -0.96f, 1}, SHIFT[4] = {0, 0, 0.98f, 0};
  const float32x4_t scale = vld1q_f32(SCALE), shift = vld1q_f32(SHIFT);
  float32x2_t from = vld1_f32(g_m_from), to = vld1_f32(g_m_to);
  for (int i = 0; i < n; ++i, out += size) {
    float32x4_t at = vld1q_f32(&v[i].x);
    from = vmin_f32(from, vget_low_f32(at));
    to = vmax_f32(to, vget_low_f32(at));
    at = vmlaq_f32(shift, at, scale);
    if (size == 4) at = vreinterpretq_f32_u32(vsetq_lane_u32(color, vreinterpretq_u32_f32(at), 3));
    else memcpy(out + 4, &v[i].v, sizeof(float));
    vst1q_f32(out, at);
  }
  vst1_f32(g_m_from, from);
  vst1_f32(g_m_to, to);
}
_Static_assert(sizeof(GfxModelVertex) == 20 && sizeof(vita2d_texture_vertex) == 20 && sizeof(vita2d_color_vertex) == 16, "model_vertices");

static uint16_t* ring_indices(const uint16_t* idx, int nidx) {
  uint16_t* out = (uint16_t*)ring_alloc((unsigned int)nidx * sizeof(uint16_t));
  if (out) memcpy(out, idx, (size_t)nidx * sizeof(uint16_t));
  return out;
}

void gfx_model_textured(const GfxTexture* tex, const GfxModelVertex* v, int nverts,
                        const uint16_t* idx, int nidx) {
  if (g_model_state != 1 || !tex || nverts <= 0 || nidx < 3) return;
  SceGxmContext* ctx = vita2d_get_context();
  vita2d_texture_vertex* out = (vita2d_texture_vertex*)ring_alloc((unsigned int)nverts * sizeof *out);
  const uint16_t* ix = ring_indices(idx, nidx);
  if (!out || !ix) return;
  model_vertices(&out->x, 5, v, nverts, 0);
  SceGxmTexture t = tex->tex;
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
  model_vertices(&out->x, 4, v, nverts, color);
  model_program(MP_SOLID_MS, (float)GFX_MODEL_SIZE, (float)GFX_MODEL_SIZE, 1.0f);
  sceGxmSetVertexStream(ctx, 0, out);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, ix, (unsigned int)nidx);
}

// The composite's area, reading the target (dx, dy) target pixels away.
static void model_tap(float dx, float dy, float fx, float fy) {
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)ring_alloc(4 * sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].x = g_m_area[(i & 1) ? 2 : 0];
    v[i].y = g_m_area[(i & 2) ? 3 : 1];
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
  for (int k = 0; k < 2; ++k) {  // what the taps reach of it
    const float f = k ? fy : fx;
    g_m_area[k] = fmaxf(0, floorf((g_m_from[k] - thickness - 1) * 0.5f + f - 1));
    g_m_area[2 + k] = fmaxf(g_m_area[k], fminf(size, ceilf((g_m_to[k] + thickness + 1) * 0.5f + f + 1)));
  }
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
  flush();
  vita2d_texture_vertex* v = ring_take(4);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    const float at[2] = {g_m_area[(i & 1) ? 2 : 0], g_m_area[(i & 2) ? 3 : 1]};
    v[i] = (vita2d_texture_vertex){x + at[0] * scale, y + at[1] * scale, 0.5f, at[0] / (float)MODEL_COMP, at[1] / (float)MODEL_COMP};
  }
  unset();
  SceGxmContext* ctx = vita2d_get_context();
  model_program(MP_SHOW, (float)OTPV_SCREEN_W, (float)OTPV_SCREEN_H, alpha > 1.0f ? 1.0f : alpha);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_comp_tex);
  sceGxmSetVertexStream(ctx, 0, v);
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}
