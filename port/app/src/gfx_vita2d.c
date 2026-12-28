#include "gfx.h"
#include "gfx_blur.h"
#include "gfx_cover.h"
#include "gfx_settle.h"
#include "don_poses.h"
#include "gpu_heap.h"
#include "log_vita.h"
#include "pictures.h"
#include "threads_vita.h"
#include "work.h"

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
#include FT_TRUETYPE_TABLES_H
#include FT_TRUETYPE_TAGS_H

// Internal libvita2d GXP shaders and program slots (verified via arm-vita-eabi-nm).
extern const SceGxmProgram color_v_gxp_start;
extern const SceGxmProgram texture_v_gxp_start;
extern const SceGxmProgram color_f_gxp_start;
extern const SceGxmProgram texture_f_gxp_start;
extern const SceGxmProgram texture_tint_f_gxp_start;
extern const SceGxmProgram clear_f_gxp_start;
extern SceGxmVertexProgram* _vita2d_colorVertexProgram;
extern SceGxmVertexProgram* _vita2d_textureVertexProgram;
extern SceGxmFragmentProgram* _vita2d_textureFragmentProgram;
extern const SceGxmProgramParameter* _vita2d_colorWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureWvpParam;
extern const SceGxmProgramParameter* _vita2d_textureTintColorParam;
extern const SceGxmProgramParameter* _vita2d_clearClearColorParam;
extern void matrix_init_orthographic(float* m, float left, float right, float bottom, float top,
                                     float near, float far);

static SceGxmShaderPatcherId g_pid_color_f, g_pid_tex_f, g_pid_textint_f, g_pid_flat_f;

struct GfxTexture {
  SceGxmTexture tex;
  GpuPiece* mem;  // NULL: of one of the blur's targets
  GfxCover* cover;
  int w;
  int h;
  int opaque;  // gfx_texture_opaque
};

static void model_fini(void);
static void fonts_fini(void);
static void glass_fini(void);
static int glass_take(void);

// ---------------------------------------------------------------- the frame, in light
// gfx.h: blending is of light. The GPU does the conversions itself: a texture in gamma mode is read as
// light, a surface in gamma mode stores light as the values the display wants. The frame is drawn into
// such a surface, in half floats until a tile is stored. The display's own buffer is one, unless that cannot be
// had: then it is another one, which is copied to the display at the end, for as much as an opaque layer more.
static vita2d_texture* g_screen;  // that other one
static int g_lit;  // 0: no such surface, and all of it is of values
static SceGxmOutputRegisterFormat g_output = SCE_GXM_OUTPUT_REGISTER_FORMAT_HALF4;
// How a shape is mixed with what is there, and what it is of: a texture times a colour, a texture as it is, a colour.
// The last two are shorter programs, for the GPU has most of its work with every pixel of every layer.
enum { MIX_ALPHA = GFX_BLEND_ALPHA, MIX_ADD = GFX_BLEND_ADD, MIX_SOLID, MIXES };
enum { OF_TINTED, OF_TEXTURE, OF_COLOR, OFS };
static SceGxmFragmentProgram *g_fps[MIXES][OFS], *g_fp_show;
static int g_mix;
static int g_whole;  // gfx_whole_screen, for this frame
static GfxTexture* g_white;
static vita2d_texture* g_blur[GFX_BLUR_PASSES];  // the frosted glass's, below

static const SceGxmBlendInfo k_alpha = {
    SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
static const SceGxmBlendInfo k_add = {
    SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
    SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE,
    SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE};

static int frame_programs(void) {
  static const SceGxmBlendInfo* const BLEND[MIXES] = {[MIX_ALPHA] = &k_alpha, [MIX_ADD] = &k_add};
  const SceGxmShaderPatcherId of[OFS] = {g_pid_textint_f, g_pid_tex_f, g_pid_flat_f};
  int all = 1;
  for (int m = 0; m < MIXES; ++m)
    for (int k = 0; k < OFS; ++k)
      if (sceGxmShaderPatcherCreateFragmentProgram(vita2d_get_shader_patcher(), of[k], g_output, SCE_GXM_MULTISAMPLE_NONE, BLEND[m],
                                                   &texture_v_gxp_start, &g_fps[m][k]) < 0) {
        g_fps[m][k] = NULL;
        all = 0;
      }
  return all;
}
static void frame_programs_free(void) {
  for (int i = 0; i < MIXES * OFS; ++i)
    if (g_fps[i / OFS][i % OFS]) sceGxmShaderPatcherReleaseFragmentProgram(vita2d_get_shader_patcher(), g_fps[i / OFS][i % OFS]);
  memset(g_fps, 0, sizeof g_fps);
}

static void smooth(SceGxmTexture* t) {
  sceGxmTextureSetMinFilter(t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetUAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
  sceGxmTextureSetVAddrMode(t, SCE_GXM_TEXTURE_ADDR_CLAMP);
}

static int lit_surface(SceGxmColorSurface* to, int w, int h, unsigned stride, void* at) {
  return sceGxmColorSurfaceInit(to, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                SCE_GXM_OUTPUT_REGISTER_SIZE_64BIT, (unsigned)w, (unsigned)h, stride, at) >= 0 &&
         sceGxmColorSurfaceSetGammaMode(to, SCE_GXM_COLOR_SURFACE_GAMMA_BGR) >= 0;
}

// A picture to draw light into; NULL if it cannot be had.
static vita2d_texture* lit_target(int w, int h) {
  vita2d_texture* t = vita2d_create_empty_texture_rendertarget((unsigned)w, (unsigned)h, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
  if (!t) return NULL;
  // Blending leaves alphas under 1 in it; it is shown as opaque all the same.
  sceGxmTextureSetFormat(&t->gxm_tex, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR);
  if (lit_surface(&t->gxm_sfc, w, h, vita2d_texture_get_stride(t) / 4, vita2d_texture_get_datap(t))) return t;
  vita2d_free_texture(t);
  return NULL;
}

// The display's buffers. vita2d has their memory, their sync objects and their scene; only the surface is another one,
// put in its place as the scene begins (CMakeLists.txt: --wrap=sceGxmBeginScene). The rows above and below the layout
// are gfx_vita_shown's.
#define EDGE_ROWS 2
static int g_direct;
static SceGxmRenderTarget* g_edge_rt;
static SceGxmDepthStencilSurface g_edge_depth;
static void* g_buffer;  // the one being drawn into, and its sync object
static SceGxmSyncObject* g_buffer_sync;

static void wait_for_buffer(void);

int __real_sceGxmBeginScene(SceGxmContext* ctx, unsigned int flags, const SceGxmRenderTarget* rt, const SceGxmValidRegion* region,
                            SceGxmSyncObject* vertex_sync, SceGxmSyncObject* fragment_sync, const SceGxmColorSurface* color,
                            const SceGxmDepthStencilSurface* depth);
int __wrap_sceGxmBeginScene(SceGxmContext* ctx, unsigned int flags, const SceGxmRenderTarget* rt, const SceGxmValidRegion* region,
                            SceGxmSyncObject* vertex_sync, SceGxmSyncObject* fragment_sync, const SceGxmColorSurface* color,
                            const SceGxmDepthStencilSurface* depth) {
  static SceGxmColorSurface lit;
  if (g_direct && fragment_sync && color) {  // only the display's have one
    g_buffer = sceGxmColorSurfaceGetData(color);
    g_buffer_sync = fragment_sync;
    wait_for_buffer();
    if (lit_surface(&lit, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_SCREEN_W, g_buffer)) color = &lit;
  }
  return __real_sceGxmBeginScene(ctx, flags, rt, region, vertex_sync, fragment_sync, color, depth);
}

static int display_init(void) {
  SceGxmColorSurface tried;
  SceGxmRenderTargetParams params = {.width = OTPV_SCREEN_W, .height = EDGE_ROWS, .scenesPerFrame = 3, .driverMemBlock = -1};
  return vita2d_get_current_fb() && lit_surface(&tried, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_SCREEN_W, vita2d_get_current_fb()) &&
         sceGxmDepthStencilSurfaceInitDisabled(&g_edge_depth) >= 0 && sceGxmCreateRenderTarget(&params, &g_edge_rt) >= 0;
}

static int glass_targets(void);
static void gpu_check(void);
static void heap_init(void);
static pthread_mutex_t g_heap_lock, g_font_lock;
static int ring_init(void);

static int free_cdram_kb(void) {
  SceKernelFreeMemorySizeInfo left = {0};
  left.size = (int)sizeof left;
  return sceKernelGetFreeMemorySize(&left) >= 0 ? left.size_cdram / 1024 : 0;
}

void gfx_vita_init(void) {
  sync_make(&g_heap_lock, NULL);
  sync_make(&g_font_lock, NULL);
  const int before = free_cdram_kb();
  vita2d_init();
  const int begun = free_cdram_kb();
  vita2d_set_clear_color(OTPV_RGB(0, 0, 0));
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  sceGxmShaderPatcherRegisterProgram(patcher, &color_f_gxp_start, &g_pid_color_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &texture_f_gxp_start, &g_pid_tex_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &texture_tint_f_gxp_start, &g_pid_textint_f);
  sceGxmShaderPatcherRegisterProgram(patcher, &clear_f_gxp_start, &g_pid_flat_f);
  const int programs = frame_programs();
  g_lit = g_fps[MIX_ALPHA][OF_TINTED] && g_fps[MIX_ADD][OF_TINTED];
  g_direct = g_lit && g_fps[MIX_SOLID][OF_TEXTURE] && display_init();
  if (g_lit && !g_direct) g_lit = (g_screen = lit_target(OTPV_SCREEN_W, OTPV_SCREEN_H)) != NULL;
  if (!g_lit) {
    frame_programs_free();
    g_output = SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4;
    frame_programs();
  }
  if (sceGxmShaderPatcherCreateFragmentProgram(patcher, g_pid_tex_f, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, NULL,
                                               &texture_v_gxp_start, &g_fp_show) < 0) g_fp_show = _vita2d_textureFragmentProgram;
  // What the GPU draws into comes first, the textures get what is left.
  const int glass = g_lit && glass_targets(), model = gfx_model_poses(), ring = ring_init(), left = free_cdram_kb();
  heap_init();
  uint32_t white[64];
  memset(white, 0xFF, sizeof white);
  g_white = gfx_texture_create(white, 8, 8);
  log_line("graphics: linear light %d, straight to the display %d, short programs %d, blur %d, model poses %d, vertices %d; video memory %d KB, %d after the display, %d after the targets, for textures %u",
           g_lit, g_direct, programs, glass, model, ring, before, begun, left, (unsigned)(gpu_heap_size() / 1024));
  gpu_check();
}

void gfx_set_blend(int mode) { g_mix = mode; }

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
static unsigned g_ring_at, g_ring_end = RING_BYTES;  // free of it: from .. to
static unsigned g_ring_most, g_frame;
static int g_lost;                         // draws that found no room
static int g_gpu_wait_us, g_fence_us, g_swap_us;
static int g_edge_us, g_edge_off;          // gfx_vita_shown's longest, and pixels that did not stay

static void gpu_look_start(void);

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
  region[RINGS] = region[RINGS + 1] = region[RINGS + 2] = 0;  // the model's, the picture's and the display's
  gpu_look_start();
  return 1;
}

static void ring_turn(void) {
  g_ring = (g_ring + 1) % RINGS;
  const unsigned used = g_ring_at + RING_BYTES - g_ring_end;
  if (used > g_ring_most) g_ring_most = used;
  g_ring_at = 0;
  g_ring_end = RING_BYTES;
  const uint64_t since = sceKernelGetProcessTimeWide();
  if (g_fence[g_ring].value && *g_fence[g_ring].address != g_fence[g_ring].value) sceGxmNotificationWait(&g_fence[g_ring]);
  g_fence_us = (int)(sceKernelGetProcessTimeWide() - since);
  g_gpu_wait_us += g_fence_us;
}

// ---------------------------------------------------------------- the GPU's time
// A thread looks when it is through with what it was given. It takes one after the other, so each began when it was
// handed over, or when the one before was done. What waits for a buffer to leave the display is not counted: the
// copy, or a scene of nothing in front of the frame's own.
#define GPU_LOOK_US 400
#define GPU_WORKS 16  // up to four a frame
typedef struct { volatile unsigned* address; unsigned value, frame; int counts; uint64_t since; } GpuWork;
static GpuWork g_gpu_work[GPU_WORKS];
static volatile unsigned g_gpu_given, g_gpu_stop;
static volatile int g_gpu_us[16];  // by the frame's number
static SceUID g_gpu_sema = -1;
static pthread_t g_gpu_thread;

static void* gpu_look(void* arg) {
  (void)arg;
  thread_be(PRIORITY_TOUCH, CORE_HELPERS);
  uint64_t done = 0;
  unsigned frame = 0;
  int sum = 0;
  for (unsigned at = 0;; ++at) {
    sceKernelWaitSema(g_gpu_sema, 1, NULL);
    if (g_gpu_stop) return NULL;
    if (g_gpu_given - at >= GPU_WORKS) continue;  // it was held up, and this one is written over
    const GpuWork w = g_gpu_work[at % GPU_WORKS];
    while ((int)(*w.address - w.value) < 0 && !g_gpu_stop) sceKernelDelayThread(GPU_LOOK_US);
    const uint64_t now = sceKernelGetProcessTimeWide(), from = w.since > done ? w.since : done;
    if (w.frame != frame) {
      g_gpu_us[frame % 16] = sum;
      sum = 0;
      frame = w.frame;
    }
    if (w.counts) sum += (int)(now - from);
    done = now;
  }
}

static void gpu_given(const SceGxmNotification* n, unsigned frame, int counts) {
  if (g_gpu_sema < 0) return;
  g_gpu_work[g_gpu_given % GPU_WORKS] = (GpuWork){n->address, n->value, frame, counts, sceKernelGetProcessTimeWide()};
  __sync_synchronize();
  ++g_gpu_given;
  sceKernelSignalSema(g_gpu_sema, 1);
}

static void gpu_look_start(void) {
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 16 * 1024);
  g_gpu_sema = sceKernelCreateSema("otpv_gpu", 0, 0, 0x7FFFFFFF, NULL);
  if (g_gpu_sema >= 0 && pthread_create(&g_gpu_thread, &attr, gpu_look, NULL)) {
    sceKernelDeleteSema(g_gpu_sema);
    g_gpu_sema = -1;
  }
  pthread_attr_destroy(&attr);
}

static void gpu_look_stop(void) {
  if (g_gpu_sema < 0) return;
  g_gpu_stop = 1;
  sceKernelSignalSema(g_gpu_sema, 1);
  pthread_join(g_gpu_thread, NULL);
  sceKernelDeleteSema(g_gpu_sema);
  g_gpu_sema = -1;
}

int gfx_vita_gpu_us(unsigned frame) { return g_gpu_us[frame % 16]; }
int gfx_vita_fence_us(void) { return g_fence_us; }
int gfx_vita_swap_us(void) { return g_swap_us; }

// A scene of nothing, which is through as soon as the buffer has left the display: the frame's own begins there.
static void wait_for_buffer(void) {
  static SceGxmColorSurface none;
  static SceGxmNotification left;
  if (sceGxmColorSurfaceInitDisabled(&none) < 0 ||
      __real_sceGxmBeginScene(vita2d_get_context(), 0, g_edge_rt, NULL, NULL, g_buffer_sync, &none, &g_edge_depth) < 0) return;
  left.address = sceGxmGetNotificationRegion() + RINGS + 2;
  ++left.value;
  sceGxmEndScene(vita2d_get_context(), NULL, &left);
  gpu_given(&left, g_frame, 0);
}

// Ends the frame's last scene, which tells when all of the frame is drawn.
static void ring_end_scene(void) {
  g_fence[g_ring].value = g_frame;
  sceGxmEndScene(vita2d_get_context(), NULL, &g_fence[g_ring]);
  gpu_given(&g_fence[g_ring], g_frame, !g_screen);
}

// Corners are taken from the front, one after the other; what else a frame has for the GPU from the back. `spare`
// bytes stay free.
static vita2d_texture_vertex* ring_take(int n, unsigned spare) {
  const unsigned bytes = (unsigned)n * sizeof(vita2d_texture_vertex);
  if (!g_ring_mem.base || g_ring_at + bytes + spare > g_ring_end) {
    ++g_lost;
    return NULL;
  }
  g_ring_at += bytes;
  return (vita2d_texture_vertex*)(g_ring_mem.base + g_ring * RING_BYTES + g_ring_at - bytes);
}
static inline int index_of(const vita2d_texture_vertex* v) { return (int)(v - (const vita2d_texture_vertex*)(g_ring_mem.base + g_ring * RING_BYTES)); }
_Static_assert(RING_BYTES / sizeof(vita2d_texture_vertex) < 65536, "corners are told by 16 bits");

static uint16_t* ring_take_indices(int n) {
  const unsigned bytes = ((unsigned)n * sizeof(uint16_t) + 15) & ~15u;
  if (!g_ring_mem.base || g_ring_at + bytes > g_ring_end) {
    ++g_lost;
    return NULL;
  }
  g_ring_end -= bytes;
  return (uint16_t*)(g_ring_mem.base + g_ring * RING_BYTES + g_ring_end);
}

// ---------------------------------------------------------------- draws
// The GPU shades every layer of what is blended, but of what is not only the one in front. So a scene is written
// down and sent at its end: first what is solid, which hides one another, then the rest in its order, less what
// is hidden. The depth tells who is in front: each solid draw is a step nearer than all before it, and what is
// blended is just in front of the last solid one. The picture is the one that drawing it all in order gives.
#define SHOW_CORNERS 18  // show_screen's
#define DEPTH_STEP (1.0f / 65536)  // of 0 (far) .. 1; the ring has no room for that many draws
static int g_depth;

// A draw costs the CPU about as much as a hundred corners. Those that follow one another with the same texture,
// blending and colour are one, and so are all solid ones that share them; and what is set for a scene already is
// not set again.
typedef struct {
  SceGxmTexture tex;
  SceGxmFragmentProgram* fp;
  float color[4];
  int of;        // OF_*, what the program is
  int first, n;  // of the list's indices
} Batch;
#define BATCHES 512
#define INDICES 24576
typedef struct {
  Batch of[BATCHES];
  uint16_t index[INDICES];
  int batches, n;
} DrawList;
static DrawList g_lists[2];  // blended, solid
static DrawList* g_list = g_lists;  // the one of the draw that is being written down
// What is blended is half a step in front of the solid it lies on. At the very same depth it is up to the GPU's
// rounding, shape by shape, which of the two is nearer, and the shapes of a backdrop are others in every frame.
static float depth(void) { return ((float)g_depth + (g_list == g_lists ? 0.5f : 0.0f)) * DEPTH_STEP; }
static struct {
  int ready;  // the vertex program, its projection and the corners are
  SceGxmFragmentProgram* fp;
  SceGxmTexture tex;
  int has_tex, has_color;
  float color[4];
} g_set;
static int g_draws, g_calls, g_corners;

// Another scene, or a draw of another kind: nothing is set.
static void unset(void) { g_set.ready = g_set.has_tex = g_set.has_color = 0; g_set.fp = NULL; }

static inline int same_words(const void* a, const void* b) {  // four of them
  const uint32x4_t d = veorq_u32(vld1q_u32((const uint32_t*)a), vld1q_u32((const uint32_t*)b));
  return !vget_lane_u64(vreinterpret_u64_u32(vorr_u32(vget_low_u32(d), vget_high_u32(d))), 0);
}
_Static_assert(sizeof(SceGxmTexture) == 16, "same_words");

static inline int alike(const Batch* b, const SceGxmTexture* tex, const float* color, const SceGxmFragmentProgram* fp) {
  return b->fp == fp && same_words(&b->tex, tex) && same_words(b->color, color);
}

static void send(const Batch* b, const uint16_t* index, int n) {
  static float wvp[16];
  SceGxmContext* ctx = vita2d_get_context();
  void* buf = NULL;
  if (!g_set.ready) {
    if (wvp[15] == 0) matrix_init_orthographic(wvp, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, 0, 0, 1);
    sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
    if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureWvpParam, 0, 16, wvp);
    sceGxmSetVertexStream(ctx, 0, g_ring_mem.base + g_ring * RING_BYTES);
    g_set.ready = 1;
  }
  if (g_set.fp != b->fp) {
    sceGxmSetFragmentProgram(ctx, b->fp);
    g_set.fp = b->fp;
    g_set.has_color = 0;
  }
  if (!g_set.has_color || memcmp(g_set.color, b->color, sizeof g_set.color)) {
    if (b->of != OF_TEXTURE && sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0)
      sceGxmSetUniformDataF(buf, b->of == OF_COLOR ? _vita2d_clearClearColorParam : _vita2d_textureTintColorParam, 0, 4, b->color);
    memcpy(g_set.color, b->color, sizeof g_set.color);
    g_set.has_color = 1;
  }
  if (b->of != OF_COLOR && (!g_set.has_tex || memcmp(&g_set.tex, &b->tex, sizeof g_set.tex))) {
    sceGxmSetFragmentTexture(ctx, 0, &b->tex);
    g_set.tex = b->tex;
    g_set.has_tex = 1;
  }
  sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, index, (unsigned)n);
  ++g_draws;
}

// Before a scene's end; or in the midst of it, as what follows is as near as all of this or nearer.
static void flush(void) {
  const int all = g_lists[0].n + g_lists[1].n;
  uint16_t* out = all ? ring_take_indices(all) : NULL;
  if (out) {
    DrawList* l = &g_lists[1];
    for (int i = 0; i < l->batches; ++i) {
      int n = 0;
      for (int k = i; k < l->batches; ++k) {
        Batch* b = &l->of[k];
        if (!b->n || (k > i && !alike(b, &l->of[i].tex, l->of[i].color, l->of[i].fp))) continue;
        memcpy(out + n, l->index + b->first, (size_t)b->n * sizeof *out);
        n += b->n;
        b->n = 0;
      }
      if (n) send(&l->of[i], out, n);
      out += n;
    }
    l = &g_lists[0];
    memcpy(out, l->index, (size_t)l->n * sizeof *out);
    // They lie on one another at one depth, and none hides another: it is only the solid ones that they are tested against.
    sceGxmSetFrontDepthWriteEnable(vita2d_get_context(), SCE_GXM_DEPTH_WRITE_DISABLED);
    for (int i = 0; i < l->batches; ++i)
      if (l->of[i].n) send(&l->of[i], out + l->of[i].first, l->of[i].n);
    sceGxmSetFrontDepthWriteEnable(vita2d_get_context(), SCE_GXM_DEPTH_WRITE_ENABLED);
  }
  for (int k = 0; k < 2; ++k) g_lists[k].batches = g_lists[k].n = 0;
}

// With it there is always room for the indices of what is written down and of n corners more (three each at most), and
// for the finished picture's way onto the display: when a frame has too much, it is only its last draws that are lost.
static unsigned spare_for(int n) {
  return (unsigned)(g_lists[0].n + g_lists[1].n + 3 * n) * sizeof(uint16_t) + 32 + SHOW_CORNERS * sizeof(vita2d_texture_vertex);
}

// Whether a shape of this colour hides what is under it, when its texture does.
static int hides(uint32_t tint) { return tint >> 24 == 255 && g_mix == MIX_ALPHA && g_fps[MIX_SOLID][OF_TINTED]; }

// A draw begins; its shapes follow. 0: there is nothing of it to be seen.
static int draw_with(const SceGxmTexture* tex, const float color[4], SceGxmFragmentProgram* fp, int of, int solid) {
  if (!tex || !fp || color[3] <= 0.0f) return 0;
  ++g_calls;
  g_depth += solid;
  g_list = &g_lists[solid];
  if (g_list->batches && alike(&g_list->of[g_list->batches - 1], tex, color, fp)) return 1;
  if (g_list->batches == BATCHES) flush();
  Batch* b = &g_list->of[g_list->batches++];
  b->tex = *tex;
  b->fp = fp;
  b->of = of;
  memcpy(b->color, color, sizeof b->color);
  b->first = g_list->n;
  b->n = 0;
  return 1;
}

// No texture: the colour alone.
static void light_and_alpha(uint32_t color, float out[4]) {
  for (int c = 0; c < 3; ++c) out[c] = light_of(color >> (8 * c));
  out[3] = (float)(color >> 24) / 255.0f;
}

static int draw(const SceGxmTexture* tex, uint32_t tint, int solid) {
  float color[4];
  light_and_alpha(tint, color);
  SceGxmFragmentProgram* const* fps = g_fps[solid ? MIX_SOLID : g_mix];
  int of = !tex ? OF_COLOR : tint == 0xFFFFFFFFu ? OF_TEXTURE : OF_TINTED;
  if (!fps[of]) of = OF_TINTED;
  return draw_with(tex ? tex : g_white ? &g_white->tex : NULL, color, fps[of], of, solid);
}

// Room for so many indices of the draw.
static uint16_t* indices(int n) {
  if (n > INDICES) return NULL;
  if (g_list->n + n > INDICES) {
    Batch b = g_list->of[g_list->batches - 1];
    flush();
    b.first = b.n = 0;
    g_list->of[g_list->batches++] = b;
  }
  uint16_t* out = g_list->index + g_list->n;
  g_list->n += n;
  g_list->of[g_list->batches - 1].n += n;
  return out;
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

// A convex shape by its corners in turn, as triangles from the first of them.
#define CORNERS 40
static void shape(const vita2d_texture_vertex* v, int n) {
  vita2d_texture_vertex below[CORNERS + 1], left[CORNERS + 2];
  if (g_clipping) {
    int inside = 1;
    for (int i = 0; i < n && inside; ++i) inside = v[i].y >= g_clip_top && v[i].y <= g_clip_bottom;
    if (!inside) {
      n = cut(below, cut(v, n, g_clip_top, 1, below), g_clip_bottom, -1, left);
      v = left;
    }
  }
  vita2d_texture_vertex* to = n < 3 ? NULL : ring_take(n, spare_for(n));
  uint16_t* index = to ? indices((n - 2) * 3) : NULL;
  if (!index) return;
  memcpy(to, v, (size_t)n * sizeof *v);
  const int first = index_of(to);
  for (int i = 1; i + 1 < n; ++i) {
    *index++ = (uint16_t)first;
    *index++ = (uint16_t)(first + i);
    *index++ = (uint16_t)(first + i + 1);
  }
  g_corners += n;
}

// Corners 0 1 2 3 around a shape as two triangles.
static const uint8_t k_quad[6] = {0, 1, 2, 0, 2, 3};

// ---------------------------------------------------------------- textures' memory
// The GPU may still read a texture that is given back: its memory goes FREE_AFTER frames later.
#define FREE_AFTER (RINGS + 1)
// The main memory's part is taken once, before the first frame, and kept: the play screen needs it in any case, and
// on the console the frames in which 8 MB more were taken were 130 to 195 ms long.
#define MAIN_BYTES (32u << 20)
#define MORE_BYTES (8u << 20)      // a further block, should that not do
#define KEEP_CDRAM (3u << 20)      // for the system's dialogs
typedef struct Freed {
  struct Freed* next;
  GpuPiece* mem;
  unsigned frame;
} Freed;
static Freed* g_freed;
static int g_drawing;
static pthread_mutex_t g_heap_lock = PTHREAD_MUTEX_INITIALIZER;  // over gpu_heap: the helpers take from it as well
static SceUID g_block_uids[16];
static uint32_t g_block_sizes[16];
static int g_block_count, g_refused;
static int g_blocks_kept;  // those from the start
static uint32_t g_main_bytes;  // of the main memory, at the start and since
static uint32_t g_short;  // what a helper found no room for

static int heap_block(SceKernelMemBlockType type, uint32_t size) {
  void* base = NULL;
  const uint64_t since = sceKernelGetProcessTimeWide();
  if (g_block_count == (int)(sizeof g_block_uids / sizeof *g_block_uids)) return 0;
  const int was = work_on(WORK_WAIT);
  const SceUID uid = sceKernelAllocMemBlock("otpv_textures", type, size, NULL);
  work_on(was);
  if (uid < 0) return 0;
  if (sceKernelGetMemBlockBase(uid, &base) >= 0 && sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) >= 0) {  // gfx_model_draw's pictures
    pthread_mutex_lock(&g_heap_lock);
    const int added = gpu_heap_add(base, size);
    pthread_mutex_unlock(&g_heap_lock);
    if (added) {
      g_block_sizes[g_block_count] = size;
      g_block_uids[g_block_count++] = uid;
      const int in_main = type != SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW;
      if (in_main) g_main_bytes += size;
      log_line("textures: %u KB of the %s memory took %d ms%s", (unsigned)(size / 1024), in_main ? "main" : "video",
               (int)((sceKernelGetProcessTimeWide() - since) / 1000), g_blocks_kept ? ", between frames" : "");
      return 1;
    }
    sceGxmUnmapMemory(base);
  }
  sceKernelFreeMemBlock(uid);
  return 0;
}

// All of the video memory that is left, in one block, and one of the main memory: the GPU reads that as well, uncached,
// so that it sees what was written.
static void heap_init(void) {
  SceKernelFreeMemorySizeInfo left = {0};
  left.size = (int)sizeof left;
  uint32_t size = 112u << 20;
  if (sceKernelGetFreeMemorySize(&left) >= 0 && left.size_cdram > 0 && (uint32_t)left.size_cdram < size) size = (uint32_t)left.size_cdram;
  size = size > KEEP_CDRAM ? (size - KEEP_CDRAM) & ~(256u * 1024 - 1) : 0;
  while (size >= 4u << 20 && !heap_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size)) size -= 1u << 20;
  for (size = MAIN_BYTES; size >= MORE_BYTES && !heap_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size);) size -= MORE_BYTES;
  g_blocks_kept = g_block_count;
}

static void free_older_than(unsigned age) {
  int gave = 0;
  if (!g_freed) return;
  pthread_mutex_lock(&g_heap_lock);
  for (Freed** at = &g_freed; *at;) {
    Freed* f = *at;
    if (g_frame - f->frame < age) { at = &f->next; continue; }
    *at = f->next;
    gpu_heap_give(f->mem);
    free(f);
    gave = 1;
  }
  // What was more than that goes back to whoever needs it.
  for (void* base; gave && g_block_count > g_blocks_kept && (base = gpu_heap_drop());) {
    sceGxmUnmapMemory(base);
    sceKernelFreeMemBlock(g_block_uids[--g_block_count]);
    g_main_bytes -= g_block_sizes[g_block_count];
  }
  pthread_mutex_unlock(&g_heap_lock);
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
  const int was = work_on(WORK_WAIT);
  vita2d_wait_rendering_done();
  work_on(WORK_FREE);
  free_older_than(g_drawing ? 1 : 0);
  work_on(was);
  return 1;
}

// Of what is free, `spare` bytes stay, in one piece: 5 MB in crumbs had no room for a picture of 4.
static GpuPiece* heap_piece(uint32_t size, uint32_t spare) {
  pthread_mutex_lock(&g_heap_lock);
  GpuPiece* p = gpu_heap_size() - gpu_heap_used() >= size + spare ? gpu_heap_take(size) : NULL;
  if (p && spare && gpu_heap_largest() < spare) {
    gpu_heap_give(p);
    p = NULL;
  }
  pthread_mutex_unlock(&g_heap_lock);
  return p;
}

// For a helper. Blocks are the game's thread's to add, which it does with the next frame: copying a large picture
// itself would take it longer than the whole frame.
#define AHEAD_SPARE (5u << 20)  // another sheet of characters, a song's cover
#define AHEAD_WAIT_MS 60
static GpuPiece* heap_piece_ahead(uint32_t size) {
  for (int ms = 0;; ms += 4) {
    GpuPiece* p = heap_piece(size, AHEAD_SPARE);
    if (p || ms >= AHEAD_WAIT_MS || (g_main_bytes >= MAIN_BYTES && !g_freed) || size > MORE_BYTES) return p;
    __atomic_store_n(&g_short, size, __ATOMIC_RELAXED);
    sceKernelDelayThread(4000);
  }
}

static void heap_widen(void) {  // once what was given back is not enough
  const uint32_t size = g_freed ? 0 : __atomic_exchange_n(&g_short, 0, __ATOMIC_RELAXED);
  if (!size) return;
  pthread_mutex_lock(&g_heap_lock);
  const int room = gpu_heap_largest() >= size && gpu_heap_size() - gpu_heap_used() >= size + AHEAD_SPARE;
  pthread_mutex_unlock(&g_heap_lock);
  if (!room && g_main_bytes < MAIN_BYTES) heap_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MORE_BYTES);
}

static GpuPiece* heap_take(uint32_t size) {
  GpuPiece* p = heap_piece(size, 0);
  if (p) return p;
  // What earlier frames gave back may be enough: a scene drops its pictures and takes the next one's at once.
  if (free_now() && (p = heap_piece(size, 0))) return p;
  log_line("textures: a piece of %u KB more: %u of %u KB in use, %u KB the largest that is free", (unsigned)(size / 1024),
           (unsigned)(gpu_heap_used() / 1024), (unsigned)(gpu_heap_size() / 1024), (unsigned)(gpu_heap_largest() / 1024));
  const uint32_t block = size > MORE_BYTES ? (size + 0xFFFFF) & ~0xFFFFFu : MORE_BYTES;
  if (heap_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, block) && (p = heap_piece(size, 0))) return p;
  if (!g_refused++) log_line("textures: no room for %u KB, %u of %u KB in use", (unsigned)(size / 1024), (unsigned)(gpu_heap_used() / 1024), (unsigned)(gpu_heap_size() / 1024));
  return NULL;
}

void gfx_vita_stats(GfxVitaStats* out) {
  pthread_mutex_lock(&g_heap_lock);
  *out = (GfxVitaStats){.draws = g_draws, .calls = g_calls, .corners = g_corners, .gpu_wait_us = g_gpu_wait_us, .lost = g_lost, .refused = g_refused,
                        .texture_kb = (int)(gpu_heap_used() / 1024), .texture_kb_of = (int)(gpu_heap_size() / 1024),
                        .texture_blocks = g_block_count, .ring_kb = (int)(g_ring_most / 1024)};
  pthread_mutex_unlock(&g_heap_lock);
  out->edge_us = g_edge_us;
  out->edge_off = g_edge_off;
  g_draws = g_calls = g_corners = g_gpu_wait_us = g_edge_us = 0;
}

void gfx_vita_fini(void) {
  free_now();
  vita2d_wait_rendering_done();
  gpu_look_stop();
  model_fini();
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  frame_programs_free();
  if (g_fp_show && g_fp_show != _vita2d_textureFragmentProgram) sceGxmShaderPatcherReleaseFragmentProgram(patcher, g_fp_show);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_color_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_tex_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_textint_f);
  sceGxmShaderPatcherUnregisterProgram(patcher, g_pid_flat_f);
  if (g_edge_rt) sceGxmDestroyRenderTarget(g_edge_rt);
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

static enum { GLASS_NONE, GLASS_ASKED, GLASS_TAKEN } g_glass_state;  // the frosted glass's, below
#define COVER_CELLS 768
void gfx_whole_screen(void) { g_whole = 1; }

void gfx_vita_begin(void) {
  ++g_frame;
  g_whole = 0;
  ring_turn();
  gfx_cover_frame(COVER_CELLS);
  free_older_than(FREE_AFTER);
  heap_widen();
  g_drawing = 1;
  g_depth = 0;
  unset();
  gfx_set_blend(GFX_BLEND_ALPHA);
  if (!g_lit) {
    vita2d_start_drawing();
    vita2d_clear_screen();
    return;
  }
  vita2d_start_drawing_advanced(g_screen, 0);  // the display's own where there is none
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
}

// The finished picture onto the display, as it is: nothing is blended.
static void show_screen(void) {
  // The layout is 540 rows of the 544: the two above and below it repeat its edges.
  static const float rows[3][4] = {{0, 544, 0, 1}, {0, 2, 2.5f / 544, 2.5f / 544}, {542, 544, 541.5f / 544, 541.5f / 544}};
  static float wvp[16];
  SceGxmContext* ctx = vita2d_get_context();
  void* buf = NULL;
  vita2d_texture_vertex* v = ring_take(SHOW_CORNERS, 0);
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

// The same where the picture is in the display's buffer already: by the CPU, on the display's thread, when the GPU is
// through with the picture and before it is shown. A scene of two rows for each, as it was before, left them
// unwritten on the console (gpu_check).
static struct { void* buffer; int whole; } g_edges[4];  // what was drawn into each buffer last
void gfx_vita_shown(void* buffer) {
  static uint32_t line[OTPV_SCREEN_W];  // not on the stack, which is GXM's and small
  if (!g_direct) return;
  for (int i = 0; i < 4; ++i) {
    if (g_edges[i].buffer != buffer || g_edges[i].whole) continue;
    const uint64_t since = sceKernelGetProcessTimeWide();
    int off = 0;
    for (int low = 0; low < 2; ++low) {
      uint32_t* const from = (uint32_t*)buffer + (low ? OTPV_SCREEN_H - EDGE_ROWS - 1 : EDGE_ROWS) * OTPV_SCREEN_W;
      memcpy(line, from, sizeof line);
      for (int k = 1; k <= EDGE_ROWS; ++k) {
        uint32_t* const to = low ? from + k * OTPV_SCREEN_W : from - k * OTPV_SCREEN_W;
        memcpy(to, line, sizeof line);
        for (int x = 0; x < OTPV_SCREEN_W; x += 64) off += *(volatile uint32_t*)&to[x] != line[x];
      }
    }
    const int us = (int)(sceKernelGetProcessTimeWide() - since);
    if (us > g_edge_us) g_edge_us = us;
    g_edge_off += off;
    return;
  }
}

// ---------------------------------------------------------------- what only the console can tell
// Once, before the first frame, for the log: how many pixels of a blended shape get lost on a solid one of the very
// same depth, and how many of two rows get written by the scene that was meant to repeat the layout's edges, as it
// was (0), without a depth test (1), and in a target of a tile's height (2). It should be none and all; an emulator that keeps
// what is drawn from the CPU says all and none.
static int lost_at_one_depth(void) {
  vita2d_start_drawing_advanced(g_blur[0], 0);
  g_depth = 0;
  unset();
  gfx_set_blend(GFX_BLEND_ALPHA);
  for (int k = 0; k < 96; ++k) {
    const float x = (float)(k % 12) * 80, y = (float)(k / 12) * 68, by = (float)k * 0.37f, white[4] = {1, 1, 1, 1};
    g_depth += 37;
    gfx_rect(x, y, 80, 68, OTPV_RGB(0, 0, 0));
    const float z = (float)g_depth * DEPTH_STEP;
    if (draw_with(&g_white->tex, white, g_fps[MIX_ALPHA][OF_TINTED], OF_TINTED, 0))
      shape((vita2d_texture_vertex[4]){{x - by, y - 1, z, 0, 0}, {x + 81 + by, y - by, z, 1, 0}, {x + 82, y + 69 + by, z, 1, 1}, {x - 2, y + 70, z, 0, 1}}, 4);
  }
  flush();
  vita2d_end_drawing();
  vita2d_wait_rendering_done();
  const uint32_t* px = (const uint32_t*)vita2d_texture_get_datap(g_blur[0]);
  int lost = 0;
  for (int i = 0; i < OTPV_SCREEN_W / 2 * (OTPV_SCREEN_H / 2); ++i) lost += (px[i] & 0xFFFFFF) != 0xFFFFFF;
  return lost;
}

static int written_in_two_rows(int way) {
  const int h = way == 2 ? 32 : EDGE_ROWS;
  uint32_t* const rows = (uint32_t*)vita2d_texture_get_datap(g_blur[0]);
  SceGxmRenderTargetParams params = {.width = OTPV_SCREEN_W, .height = (uint16_t)h, .scenesPerFrame = 1, .driverMemBlock = -1};
  SceGxmRenderTarget* own = NULL;
  SceGxmContext* ctx = vita2d_get_context();
  SceGxmTexture next;
  SceGxmColorSurface to;
  void* buf = NULL;
  float wvp[16];
  int written = 0;
  for (int i = 0; i < OTPV_SCREEN_W * (h + 1); ++i) rows[i] = i < OTPV_SCREEN_W * h ? 0xFF000000u : 0xFFFFFFFFu;
  if (way == 2 && sceGxmCreateRenderTarget(&params, &own) < 0) return -1;
  vita2d_texture_vertex* v = ring_take(4, 0);
  if (v && lit_surface(&to, OTPV_SCREEN_W, h, OTPV_SCREEN_W, rows) &&
      sceGxmTextureInitLinear(&next, rows + h * OTPV_SCREEN_W, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, OTPV_SCREEN_W, 1, 0) >= 0 &&
      sceGxmTextureSetGammaMode(&next, SCE_GXM_TEXTURE_GAMMA_BGR) >= 0 &&
      __real_sceGxmBeginScene(ctx, 0, own ? own : g_edge_rt, NULL, NULL, NULL, &to, &g_edge_depth) >= 0) {
    for (int c = 0; c < 4; ++c)
      v[c] = (vita2d_texture_vertex){(float)(c & 1) * OTPV_SCREEN_W, (float)(c >> 1) * EDGE_ROWS, 0.5f, (float)(c & 1), 0.5f};
    matrix_init_orthographic(wvp, 0, OTPV_SCREEN_W, (float)h, 0, 0, 1);
    if (way == 1) sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetVertexProgram(ctx, _vita2d_textureVertexProgram);
    sceGxmSetFragmentProgram(ctx, g_fps[MIX_SOLID][OF_TEXTURE]);
    if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0) sceGxmSetUniformDataF(buf, _vita2d_textureWvpParam, 0, 16, wvp);
    sceGxmSetFragmentTexture(ctx, 0, &next);
    sceGxmSetVertexStream(ctx, 0, v);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, vita2d_get_linear_indices(), 4);
    if (way == 1) sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
    sceGxmEndScene(ctx, NULL, NULL);
    vita2d_wait_rendering_done();
    for (int i = 0; i < OTPV_SCREEN_W * EDGE_ROWS; ++i) written += (rows[i] & 0xFFFFFF) == 0xFFFFFF;
  } else written = -1;
  if (own) sceGxmDestroyRenderTarget(own);
  return written;
}

static void gpu_check(void) {
  if (!g_direct || !g_blur[0] || !g_white || !g_ring_mem.base) return;
  const int lost = lost_at_one_depth(), as_was = written_in_two_rows(0), untested = written_in_two_rows(1), taller = written_in_two_rows(2);
  log_line("gpu check: %d of %d pixels lost at one depth; of 1920 in two rows written %d, without a depth test %d, in a target of 32 rows %d",
           lost, OTPV_SCREEN_W / 2 * (OTPV_SCREEN_H / 2), as_was, untested, taller);
}

static void edges_wanted(void) {
  int at = 0;
  while (at < 3 && g_edges[at].buffer && g_edges[at].buffer != g_buffer) ++at;
  g_edges[at].whole = g_whole;
  g_edges[at].buffer = g_buffer;
}

void gfx_vita_end(void) {
  int open = 1;  // whether there is a scene for ring_end_scene to end
  flush();
  if (g_direct) edges_wanted();
  if (g_screen || g_glass_state == GLASS_ASKED) {
    static SceGxmNotification done;
    done.address = sceGxmGetNotificationRegion() + RINGS + 1;
    ++done.value;
    sceGxmEndScene(vita2d_get_context(), NULL, &done);
    gpu_given(&done, g_frame, 1);
    open = glass_take();
    if (g_screen) {
      if (open) vita2d_end_drawing();
      vita2d_start_drawing_advanced(NULL, 0);
      show_screen();
      open = 1;
    }
  }
  if (open) ring_end_scene();
  else {  // nothing will tell when the frame's part is free again
    vita2d_wait_rendering_done();
    g_fence[g_ring].value = 0;
  }
  g_drawing = 0;
  vita2d_common_dialog_update();  // the keyboard, when it is up
  const uint64_t since = sceKernelGetProcessTimeWide();
  vita2d_swap_buffers();
  g_swap_us = (int)(sceKernelGetProcessTimeWide() - since);
}

// ---------------------------------------------------------------- frosted glass (GlassBlur.shader)
// Every pass is a scene of its own that adds up the reads of the one before. The pictures stay for the
// next plate once they are made.
static GfxTexture g_glass;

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

// Its last scene is left open, for the frame's end; 0: there is none.
static int glass_take(void) {
  if (g_glass_state != GLASS_ASKED) return 0;
  g_glass_state = GLASS_TAKEN;
  if (!g_lit || !glass_targets()) return 0;
  SceGxmTexture frame;  // read as light, where it is shown as it is
  if (g_screen) frame = g_screen->gxm_tex;
  else if (sceGxmTextureInitLinear(&frame, g_buffer, SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, OTPV_SCREEN_W, OTPV_SCREEN_H, 0) < 0) return 0;
  smooth(&frame);
  sceGxmTextureSetGammaMode(&frame, SCE_GXM_TEXTURE_GAMMA_BGR);
  const SceGxmTexture* from = &frame;
  float w = OTPV_SCREEN_W, h = OTPV_SCREEN_H;
  for (int i = 0; i < GFX_BLUR_PASSES; ++i) {
    const GfxBlurTap* taps = i < GFX_BLUR_DOWN ? k_blur_down : k_blur_up;
    const int n = i < GFX_BLUR_DOWN ? GFX_BLUR_DOWN_TAPS : GFX_BLUR_UP_TAPS;
    vita2d_start_drawing_advanced(g_blur[i], 0);
    g_depth = 0;
    unset();
    gfx_set_blend(GFX_BLEND_ALPHA);
    gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGB(0, 0, 0));
    gfx_set_blend(GFX_BLEND_ADD);
    for (int t = 0; t < n; ++t) {
      const float weight[4] = {1, 1, 1, taps[t].weight};
      vita2d_texture_vertex v[4];
      if (!draw_with(from, weight, g_fps[MIX_ADD][OF_TINTED], OF_TINTED, 0)) continue;
      for (int c = 0; c < 4; ++c) {
        const float right = c == 1 || c == 2, low = c >= 2;
        v[c] = (vita2d_texture_vertex){right * OTPV_SCREEN_W, low * OTPV_SCREEN_H, depth(), right + taps[t].x / w, low + taps[t].y / h};
      }
      shape(v, 4);
    }
    if (i == GFX_BLUR_PASSES - 1) {
      gfx_set_blend(GFX_BLEND_ALPHA);
      gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, GFX_GLASS_TINT);
    }
    flush();
    if (i < GFX_BLUR_PASSES - 1) vita2d_end_drawing();
    from = &g_blur[i]->gxm_tex;
    w = (float)(OTPV_SCREEN_W >> blur_level(i));
    h = (float)(OTPV_SCREEN_H >> blur_level(i));
  }
  gfx_set_blend(GFX_BLEND_ALPHA);
  g_glass.tex = g_blur[GFX_BLUR_PASSES - 1]->gxm_tex;
  g_glass.w = (int)w;
  g_glass.h = (int)h;
  g_glass.opaque = 1;
  return 1;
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
  if (w <= 0.0f || h <= 0.0f || !draw(NULL, color, hides(color))) return;
  const float z = depth();
  const vita2d_texture_vertex v[4] = {{x, y, z, 0, 0}, {x + w, y, z, 0, 0}, {x + w, y + h, z, 0, 0}, {x, y + h, z, 0, 0}};
  shape(v, 4);
}

// Triangles from one corner, so that a see-through fill never lies on itself.
void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color) {
  if (w <= 0.0f || h <= 0.0f) return;
  if (r <= 0.5f) { gfx_rect(x, y, w, h, color); return; }
  if (r > w * 0.5f) r = w * 0.5f;
  if (r > h * 0.5f) r = h * 0.5f;
  enum { SEG = 8, N = (SEG + 1) * 4 };
  vita2d_texture_vertex v[N];
  _Static_assert(N <= CORNERS, "shape");
  if (!draw(NULL, color, hides(color))) return;
  const float cx[4] = {x + w - r, x + r, x + r, x + w - r};
  const float cy[4] = {y + h - r, y + h - r, y + r, y + r};
  for (int c = 0, i = 0; c < 4; ++c)
    for (int s = 0; s <= SEG; ++s, ++i) {
      const float a = 1.5707963f * ((float)c + (float)s / SEG);
      v[i] = (vita2d_texture_vertex){cx[c] + cosf(a) * r, cy[c] + sinf(a) * r, depth(), 0, 0};
    }
  shape(v, N);
}

void gfx_shaded_box(uint32_t shade, float x, float y, float w, float h, float r, uint32_t color) {
  float under[4], over[4], both[4];
  light_and_alpha(shade, under);
  light_and_alpha(color, over);
  gfx_cover_fold(under, over, both);
  const int of = g_fps[MIX_ALPHA][OF_COLOR] ? OF_COLOR : OF_TINTED;
  if (hides(color) || r <= 0.5f || r > w * 0.5f || r > h * 0.5f || g_clipping || g_mix != MIX_ALPHA || !g_white) {
    gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, shade);  // what is under an opaque box costs nothing
    gfx_round_rect(x, y, w, h, r, color);
    return;
  }
  // The box's corners are gfx_round_rect's; the shade ends at the same points, so that they share every edge.
  enum { SEG = 8, N = (SEG + 1) * 4 };
  const float cx[4] = {x + w - r, x + r, x + r, x + w - r}, cy[4] = {y + h - r, y + h - r, y + r, y + r};
  const float tip_x[4] = {x + w, x, x, x + w}, tip_y[4] = {y + h, y + h, y, y};
  vita2d_texture_vertex v[N], corner[SEG + 2];
  for (int c = 0, i = 0; c < 4; ++c)
    for (int s = 0; s <= SEG; ++s, ++i) {
      const float a = 1.5707963f * ((float)c + (float)s / SEG);
      v[i] = (vita2d_texture_vertex){cx[c] + cosf(a) * r, cy[c] + sinf(a) * r, 0, 0, 0};
    }
  if (draw_with(&g_white->tex, under, g_fps[MIX_ALPHA][of], of, 0)) {
    const float z = depth(), W = OTPV_SCREEN_W, H = OTPV_SCREEN_H;
    const float around[4][4] = {{0, 0, W, y}, {0, y + h, W, H}, {0, y, x, y + h}, {x + w, y, W, y + h}};
    for (int k = 0; k < 4; ++k) {
      const float* at = around[k];
      if (at[2] > at[0] && at[3] > at[1])
        shape((vita2d_texture_vertex[4]){{at[0], at[1], z, 0, 0}, {at[2], at[1], z, 0, 0}, {at[2], at[3], z, 0, 0}, {at[0], at[3], z, 0, 0}}, 4);
    }
    for (int c = 0; c < 4; ++c) {
      corner[0] = (vita2d_texture_vertex){tip_x[c], tip_y[c], z, 0, 0};
      memcpy(corner + 1, v + c * (SEG + 1), (SEG + 1) * sizeof *v);
      for (int s = 1; s <= SEG + 1; ++s) corner[s].z = z;
      shape(corner, SEG + 2);
    }
  }
  if (draw_with(&g_white->tex, both, g_fps[MIX_ALPHA][of], of, 0)) {
    for (int i = 0; i < N; ++i) v[i].z = depth();
    shape(v, N);
  }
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
  uint8_t being_read[FONT_BLOCKS];
  uint16_t* advances;            // of its glyphs, of which the last is every further one's; from 'hmtx'
  unsigned advance_count, em;
  int ready;
} g_fonts[GFX_FONT_FACES];
static pthread_mutex_t g_font_lock = PTHREAD_MUTEX_INITIALIZER;  // to open one for the game's reader
static int g_no_card, g_far;  // gfx_font_no_card; something was not in the memory
// FreeType's objects are one thread's alone: each reader has its own.
static struct {
  FT_Library lib;
  FT_Face faces[GFX_FONT_FACES];
  FT_StreamRec streams[GFX_FONT_FACES];
} g_readers[GFX_READERS];

void gfx_font_load(int face, const char* path) {
  snprintf(g_fonts[face].path, sizeof g_fonts[face].path, "%s", path);
  pthread_mutex_init(&g_fonts[face].lock, NULL);
  sync_make(&g_fonts[face].lock, NULL);
  g_fonts[face].data = (uint8_t*)malloc(FONT_BLOCK * FONT_BLOCKS);
  g_fonts[face].file = sceIoOpen(path, SCE_O_RDONLY, 0);
  g_fonts[face].size = g_fonts[face].file >= 0 ? (unsigned)sceIoLseek(g_fonts[face].file, 0, SCE_SEEK_END) : 0;
}

static unsigned long font_read(FT_Stream stream, unsigned long at, unsigned char* to, unsigned long n) {
  const int face = (int)(intptr_t)stream->descriptor.pointer, near = stream->pathname.pointer && g_no_card;
  unsigned long got = 0;
  if (!n) return at > g_fonts[face].size;  // a seek: 0 is well
  if (near && n > FONT_BLOCK * 4) return g_far = 1, 0;
  if (n > FONT_BLOCK * 4) {  // a table, read once
    const int was = work_on(WORK_FILES), k = sceIoPread(g_fonts[face].file, to, n, (SceOff)at);
    work_did(WORK_FILES, n);
    work_on(was);
    return k > 0 ? (unsigned long)k : 0;
  }
  pthread_mutex_lock(&g_fonts[face].lock);
  while (got < n && at < g_fonts[face].size) {
    const int block = (int)(at / FONT_BLOCK) + 1;
    int slot = -1;
    for (int i = 0; i < FONT_BLOCKS; ++i) {
      if (g_fonts[face].being_read[i]) continue;
      if (g_fonts[face].of[i] == block) { slot = i; break; }
      if (slot < 0 || g_fonts[face].used[i] < g_fonts[face].used[slot]) slot = i;
    }
    uint8_t* data = g_fonts[face].data + slot * FONT_BLOCK;
    if (g_fonts[face].of[slot] != block) {
      if (near) {
        g_far = 1;
        break;
      }
      g_fonts[face].of[slot] = 0;
      g_fonts[face].being_read[slot] = 1;
      pthread_mutex_unlock(&g_fonts[face].lock);  // the game's thread is not to wait for the card either
      const int was = work_on(WORK_FILES), k = sceIoPread(g_fonts[face].file, data, FONT_BLOCK, (SceOff)(block - 1) * FONT_BLOCK);
      work_did(WORK_FILES, FONT_BLOCK);
      work_on(was);
      pthread_mutex_lock(&g_fonts[face].lock);
      g_fonts[face].being_read[slot] = 0;
      if (k <= 0) break;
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
static FT_Face font_open(int reader, int face);

static FT_Face font(int reader, int face) {
  if (!reader && !gfx_font_ready(face)) gfx_font_open(face);
  return g_readers[reader].faces[face] || !reader ? g_readers[reader].faces[face] : font_open(reader, face);
}

static FT_Face font_open(int reader, int face) {
  FT_Library* lib = &g_readers[reader].lib;
  FT_Face* f = &g_readers[reader].faces[face];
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

// How wide the characters are is asked for every text of every frame, and so kept: the file has it glyph by glyph
// with its outlines all over the 6 to 14 MB.
static void advances_read(int face, FT_Face f) {
  const TT_HoriHeader* head = (const TT_HoriHeader*)FT_Get_Sfnt_Table(f, FT_SFNT_HHEA);
  FT_ULong size = head ? head->number_Of_HMetrics * 4ul : 0;
  uint8_t* table = size ? (uint8_t*)malloc(size) : NULL;
  uint16_t* advances = table ? (uint16_t*)malloc(size / 2) : NULL;
  if (advances && !FT_Load_Sfnt_Table(f, TTAG_hmtx, 0, table, &size)) {
    for (unsigned i = 0; i < head->number_Of_HMetrics; ++i) advances[i] = (uint16_t)(table[4 * i] << 8 | table[4 * i + 1]);
    g_fonts[face].advances = advances;
    g_fonts[face].advance_count = head->number_Of_HMetrics;
    g_fonts[face].em = f->units_per_EM;
  } else {
    free(advances);
  }
  free(table);
}

int gfx_font_ready(int face) { return __atomic_load_n(&g_fonts[face].ready, __ATOMIC_ACQUIRE); }

void gfx_font_open(int face) {
  pthread_mutex_lock(&g_font_lock);
  if (!g_fonts[face].ready) {
    const FT_Face f = font_open(0, face);
    if (f) advances_read(face, f);
    g_readers[0].streams[face].pathname.pointer = &g_readers[0];  // from now on the game's thread is the one that reads it
    __atomic_store_n(&g_fonts[face].ready, 1, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&g_font_lock);
}

void gfx_font_no_card(void) { g_no_card = 1; }

void gfx_glyph_done(int reader) {
  for (int i = 0; i < GFX_FONT_FACES; ++i)
    if (g_readers[reader].faces[i]) FT_Done_Face(g_readers[reader].faces[i]);
  if (g_readers[reader].lib) FT_Done_FreeType(g_readers[reader].lib);
  memset(&g_readers[reader], 0, sizeof g_readers[reader]);
}

static void fonts_fini(void) {
  for (int r = 0; r < GFX_READERS; ++r) gfx_glyph_done(r);
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    if (g_fonts[i].file >= 0) sceIoClose(g_fonts[i].file);
    free(g_fonts[i].data);
    free(g_fonts[i].advances);
    g_fonts[i].data = NULL;
    g_fonts[i].advances = NULL;
    g_fonts[i].ready = 0;
    g_fonts[i].size = 0;
  }
}

float gfx_glyph_advance(int face, uint32_t c) {
  const FT_Face f = font(0, face);
  if (!f || !g_fonts[face].advances) return 0;
  const unsigned glyph = FT_Get_Char_Index(f, c), last = g_fonts[face].advance_count - 1;
  return (float)g_fonts[face].advances[glyph < last ? glyph : last] / (float)g_fonts[face].em;
}

int gfx_glyph_ink(int reader, int face, uint32_t c, float x[2]) {
  const FT_Face f = font(reader, face);
  if (!f || FT_Load_Char(f, c, FT_LOAD_NO_SCALE) || f->glyph->metrics.width <= 0) return 0;
  x[0] = (float)f->glyph->metrics.horiBearingX / (float)f->units_per_EM;
  x[1] = x[0] + (float)f->glyph->metrics.width / (float)f->units_per_EM;
  return 1;
}

int gfx_glyph(int reader, int face, uint32_t c, float px, float fx, float fy, GfxGlyph* out) {
  memset(out, 0, sizeof *out);
  const FT_Face f = font(reader, face);
  if (!reader) g_far = 0;
  if (!f || FT_Set_Char_Size(f, 0, (FT_F26Dot6)(px * 64.0f + 0.5f), 72, 72) ||
      FT_Load_Char(f, c, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) return !reader && g_far ? -1 : 0;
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

static GfxTexture* texture_make(const uint32_t* px, int w, int h, int ahead) {
  if (w < 1 || h < 1 || w > 4096 || h > 4096) return NULL;
  GfxTexture* g = (GfxTexture*)calloc(1, sizeof *g);
  if (!g) return NULL;
  const uint32_t size = (uint32_t)stride_of(w) * (uint32_t)h * 4;
  g->mem = ahead ? heap_piece_ahead(size) : heap_take(size);
  if (!g->mem || sceGxmTextureInitLinear(&g->tex, gpu_heap_at(g->mem), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, (unsigned)w, (unsigned)h, 0) < 0) {
    pthread_mutex_lock(&g_heap_lock);
    gpu_heap_give(g->mem);
    pthread_mutex_unlock(&g_heap_lock);
    free(g);
    return NULL;
  }
  g->w = w;
  g->h = h;
  smooth(&g->tex);
  if (g_lit) sceGxmTextureSetGammaMode(&g->tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  const int was = work_on(WORK_TEXTURES);
  if (px && stride_of(w) == w) {
    memcpy(gpu_heap_at(g->mem), px, size);
    work_did(WORK_TEXTURES, size);
  } else if (px) {
    gfx_texture_write(g, 0, 0, w, h, px);
  }
  work_on(was);
  return g;
}

GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h) { return texture_make(px, w, h, 0); }
GfxTexture* gfx_texture_ahead(const uint32_t* px, int w, int h) { return texture_make(px, w, h, 1); }
void gfx_texture_opaque(GfxTexture* tex) { tex->opaque = 1; }

void gfx_texture_cover(GfxTexture* tex, GfxCover* cover) {
  gfx_cover_free(tex->cover);
  tex->cover = cover;
}

void gfx_texture_write(GfxTexture* tex, int x, int y, int w, int h, const uint32_t* px) {
  uint32_t* to = (uint32_t*)gpu_heap_at(tex->mem) + x;
  const int stride = stride_of(tex->w), was = work_on(WORK_TEXTURES);
  for (int j = 0; j < h; ++j) memcpy(to + (y + j) * stride, px + j * w, (size_t)w * 4);
  work_did(WORK_TEXTURES, (size_t)w * (size_t)h * 4);
  work_on(was);
}

GfxTexture* gfx_texture_load_mem(const void* data, int size) {
  int w = 0, h = 0;
  uint32_t* px = data ? pictures_decode(data, size, &w, &h) : NULL;
  GfxTexture* g = px ? gfx_texture_create(px, w, h) : NULL;
  if (g) gfx_texture_cover(g, gfx_cover_of(px, w, h, 0));
  free(px);
  return g;
}

static void* read_file(const char* path, int* size) {
  const int was = work_on(WORK_FILES);
  const SceUID f = sceIoOpen(path, SCE_O_RDONLY, 0);
  if (f < 0) {
    work_on(was);
    return NULL;
  }
  const int n = (int)sceIoLseek(f, 0, SCE_SEEK_END);
  void* data = n > 0 && n < 64 << 20 ? malloc((size_t)n) : NULL;
  sceIoLseek(f, 0, SCE_SEEK_SET);
  int got = 0;
  for (int k; data && got < n && (k = sceIoRead(f, (char*)data + got, (SceSize)(n - got))) > 0;) got += k;
  sceIoClose(f);
  work_did(WORK_FILES, (size_t)got);
  work_on(was);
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
static uint32_t* averaged(const unsigned char* src, int stride, int bpp, int w, int h, int k) {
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
  return px;
}

uint32_t* gfx_picture_read(const char* path, int* out_w, int* out_h) {
  int size = 0, w = 0, h = 0, by = 1;
  unsigned char* data = path && *path ? (unsigned char*)read_file(path, &size) : NULL;
  if (!data) return NULL;
  uint32_t* px = NULL;
  if (size > 2 && data[0] == 0xFF && data[1] == 0xD8) {
    // vita2d's libjpeg is several times as fast as the other; into memory the CPU reads quickly.
    vita2d_texture_set_alloc_memblock_type(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW);
    vita2d_texture* t = vita2d_load_JPEG_buffer(data, (unsigned long)size);
    if (t) {
      w = (int)vita2d_texture_get_width(t);
      h = (int)vita2d_texture_get_height(t);
      const int kx = w / OTPV_SCREEN_W, ky = h / 540, k = kx < ky ? kx : ky;
      by = k < 1 ? 1 : k;
      // it decodes to three bytes a pixel, red first, or, a grey one, to one
      const int bpp = vita2d_texture_get_format(t) == SCE_GXM_TEXTURE_FORMAT_U8U8U8_BGR ? 3 : 1;
      px = averaged((const unsigned char*)vita2d_texture_get_datap(t), (int)vita2d_texture_get_stride(t), bpp, w / by, h / by, by);
      vita2d_free_texture(t);
    }
  } else if (!pictures_is_webp(data, size) && (px = pictures_decode(data, size, &w, &h))) {
    const int kx = w / OTPV_SCREEN_W, ky = h / 540, k = kx < ky ? kx : ky;
    if (k > 1) {
      uint32_t* small = averaged((const unsigned char*)px, w * 4, 4, w / k, h / k, k);
      free(px);
      px = small;
      by = k;
    }
  }
  free(data);
  *out_w = w / by;
  *out_h = h / by;
  return px;
}

GfxTexture* gfx_picture_load(const char* path) {
  int w = 0, h = 0;
  uint32_t* px = gfx_picture_read(path, &w, &h);
  GfxTexture* g = px ? gfx_texture_create(px, w, h) : NULL;
  if (g) gfx_texture_cover(g, gfx_cover_of(px, w, h, 0));
  free(px);
  return g;
}

void gfx_texture_free(GfxTexture* tex) {
  if (!tex) return;
  free_later(tex->mem);  // what waits to be drawn may be of it
  gfx_cover_free(tex->cover);
  free(tex);
}

int gfx_texture_width(const GfxTexture* tex) { return tex ? tex->w : 0; }
int gfx_texture_height(const GfxTexture* tex) { return tex ? tex->h : 0; }

static void draw_pieces(const GfxTexture* tex, const GfxPiece* p, int n, uint32_t tint, int solid) {
  if (n <= 0 || !draw(&tex->tex, tint, solid)) return;
  const float iw = 1.0f / (float)tex->w, ih = 1.0f / (float)tex->h, z = depth();
  while (!g_clipping && n > 0) {  // a text's worth at a time
    const int some = n < 1024 ? n : 1024;
    vita2d_texture_vertex* to = ring_take(4 * some, spare_for(4 * some));
    uint16_t* index = to ? indices(6 * some) : NULL;
    if (!index) return;
    int first = index_of(to);
    for (const GfxPiece* end = p + some; p < end; ++p, first += 4) {
      const float x = p->dx + p->dw, y = p->dy + p->dh, u0 = p->sx * iw, v0 = p->sy * ih, u1 = (p->sx + p->sw) * iw, v1 = (p->sy + p->sh) * ih;
      *to++ = (vita2d_texture_vertex){p->dx, p->dy, z, u0, v0};
      *to++ = (vita2d_texture_vertex){x, p->dy, z, u1, v0};
      *to++ = (vita2d_texture_vertex){x, y, z, u1, v1};
      *to++ = (vita2d_texture_vertex){p->dx, y, z, u0, v1};
      const uint32_t at = (uint32_t)first * 0x10001u;
      const uint32_t three[3] = {at + 0x10000u, at + 2, at + 0x30002u};  // 0 1, 2 0, 2 3
      memcpy(index, three, sizeof three);
      index += 6;
    }
    g_corners += 4 * some;
    n -= some;
  }
  for (; n > 0; --n, ++p) {
    const float x = p->dx + p->dw, y = p->dy + p->dh, u0 = p->sx * iw, v0 = p->sy * ih, u1 = (p->sx + p->sw) * iw, v1 = (p->sy + p->sh) * ih;
    const vita2d_texture_vertex v[4] = {{p->dx, p->dy, z, u0, v0}, {x, p->dy, z, u1, v0}, {x, y, z, u1, v1}, {p->dx, y, z, u0, v1}};
    shape(v, 4);
  }
}

void gfx_texture_draw_pieces(const GfxTexture* tex, const GfxPiece* p, int n, uint32_t tint) {
  if (!tex || !(tint >> 24)) return;
  int whole = 0;  // those before p[i] that are drawn as they are
  for (int i = 0; tex->cover && i < n; ++i) {
    GfxCoverPlan plan;
    if (!gfx_cover_plan(tex->cover, &p[i], hides(tint), &plan)) {
      ++whole;
      continue;
    }
    draw_pieces(tex, p + i - whole, whole, tint, 0);
    whole = 0;
    draw_pieces(tex, plan.soft, plan.softs, tint, 0);
    draw_pieces(tex, plan.solid, plan.solids, tint, 1);
  }
  if (!tex->cover) whole = n;
  draw_pieces(tex, p + n - whole, whole, tint, 0);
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

static void draw_mesh(const GfxTexture* tex, const float* xy, const float* uv, int n, int corners, uint32_t tint) {
  if (!(tint >> 24) || !draw(tex ? &tex->tex : NULL, tint, (!tex || tex->opaque) && hides(tint))) return;
  const float iw = tex ? 1.0f / (float)tex->w : 0, ih = tex ? 1.0f / (float)tex->h : 0, z = depth();
  for (int i = 0; i + corners <= n; i += corners) {
    vita2d_texture_vertex v[4];
    for (int k = 0; k < corners; ++k, xy += 2, uv += tex ? 2 : 0) v[k] = (vita2d_texture_vertex){xy[0], xy[1], z, tex ? uv[0] * iw : 0, tex ? uv[1] * ih : 0};
    shape(v, corners);
  }
}

void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8], uint32_t tint) {
  if (tex) draw_mesh(tex, xy, uv, 4, 4, tint);
}

void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts, uint32_t tint) {
  if (tex && nverts >= 3) draw_mesh(tex, xy, uv, nverts, 3, tint);
}

void gfx_solid_tris(const float* xy, int nverts, uint32_t color) {
  if (nverts >= 3) draw_mesh(NULL, xy, NULL, nverts, 3, color);
}

// ---------------------------------------------------------------- model target (3D Don)
// DonView.cs / DonModel.shader / DonComposite.shader on GXM. vita2d has no shader for the
// composite, but its passes are plain blends of vita2d's own programs:
//   model      depth-tested triangles into a 640x640 target, 4 samples a pixel, resolved on store
//   footprint  four taps a quarter screen pixel out, each at 0.25, added
//   rim        sixteen taps `thickness` texels out, alpha only, kept by MAX
//   show       One / OneMinusSrcAlpha
// The model's own geometry is in the poses; the passes' in a ring, as the model is drawn before the frame's part is
// begun. A frame has one model at most, and the GPU is RINGS - 1 frames behind at most.
// Both targets are entered at the model's own corner, and as the smallest of three that it fits into: the GPU goes
// through every tile of a target, four samples a pixel, and the Don is on a seventh of the largest.
#define MODEL_COMP (GFX_MODEL_SIZE / 2 + 8)
#define MODEL_RING (RINGS + 1)
#define MODEL_RING_BYTES (4 * 1024)
#define POSE_BYTES (64 * 1024)  // the most that one of the plain Don's 1146 takes is 57 KB (gfx_model_room: another's)
#define POSES 160               // as many as there is memory for, of these at most
#define POSE_PARTS 50           // DON_MOST_PRIMS twice, and the line
_Static_assert(POSES_KEEP > RINGS && POSES <= POSES_MOST, "a pose stays until the GPU has drawn it");

enum { MP_CLEAR_MS, MP_SOLID_MS, MP_FADED_MS, MP_TEX_MS, MP_OPAQUE_MS, MP_CLEAR, MP_ADD, MP_MAX, MP_SHOW, MP_COUNT };

typedef struct {
  SceUID uid;
  void* base;
} GpuMem;

static int g_model_state = 0;  // 0 not tried, 1 ready, -1 failed
static GpuMem g_m_target, g_m_depth, g_m_comp, g_m_ring, g_m_poses;
static SceGxmTexture g_m_target_tex;
#define MODEL_SIZES 3
static const struct { int w, h, comp_w, comp_h; } k_model_size[MODEL_SIZES] = {  // the last holds any
    {320, 256, 176, 144}, {416, 352, 224, 192}, {GFX_MODEL_SIZE, GFX_MODEL_SIZE, MODEL_COMP, MODEL_COMP}};
static struct { SceGxmColorSurface target; SceGxmRenderTarget *target_rt, *comp_rt; } g_m_sizes[MODEL_SIZES];
static SceGxmDepthStencilSurface g_m_depth_sfc, g_m_comp_depth_sfc;
static SceGxmFragmentProgram* g_m_fp[MP_COUNT];
static int g_model_ring = 0;
static unsigned int g_model_used = 0;
static struct {
  struct { const GfxTexture* tex; const void* v; const uint16_t* index; int n; uint8_t program, opaque; } part[POSE_PARTS];  // no texture: coloured
  int parts;
  unsigned used;
  float from[2], to[2];  // where it is, in target pixels
} g_poses[POSES + GFX_MODEL_APART];
static int g_pose_count, g_pose_room;       // how many the memory was taken for, and how many there are of another's
static unsigned g_pose_bytes = POSE_BYTES;  // for one of them
static struct { GpuPiece* mem; unsigned bytes; } g_apart[GFX_MODEL_APART];
static float g_m_from[2];  // which of the target's pixels is the first
static struct {
  void* at;       // the composite's pixels
  GpuPiece* mem;  // but for the first
  SceGxmTexture tex;
  float area[4];  // where the model is in it: x0, y0, x1, y1
  float from[2];  // which of its pixels is the first
} g_m_pictures[GFX_MODEL_PICTURES];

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

static int model_texture(int size, void* at, SceGxmTexture* tex) {
  if (sceGxmTextureInitLinear(tex, at, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, size, size, 0) < 0) return 0;
  smooth(tex);
  return 1;
}

// w x h of memory that has room for `side` in a row.
static int model_surface(int w, int h, int side, SceGxmMultisampleMode ms, void* at, SceGxmColorSurface* sfc) {
  return sceGxmColorSurfaceInit(sfc, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                ms == SCE_GXM_MULTISAMPLE_NONE ? SCE_GXM_COLOR_SURFACE_SCALE_NONE
                                                               : SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE,
                                SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w, h, side, at) >= 0;
}

static int model_target(int w, int h, SceGxmMultisampleMode ms, SceGxmRenderTarget** rt) {
  SceGxmRenderTargetParams params = {0};
  params.width = (uint16_t)w;
  params.height = (uint16_t)h;
  params.scenesPerFrame = 1;
  params.multisampleMode = (uint16_t)ms;
  params.driverMemBlock = -1;
  if (sceGxmCreateRenderTarget(&params, rt) >= 0) return 1;
  *rt = NULL;
  return 0;
}

static int model_create(void) {
  SceGxmShaderPatcher* patcher = vita2d_get_shader_patcher();
  const unsigned int px = GFX_MODEL_SIZE * GFX_MODEL_SIZE;
  if (!gpu_mem_alloc(&g_m_target, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, px * 4) ||
      !gpu_mem_alloc(&g_m_depth, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, px * 4 * 2) ||
      !gpu_mem_alloc(&g_m_comp, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, MODEL_COMP * MODEL_COMP * 4) ||
      !gpu_mem_alloc(&g_m_ring, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MODEL_RING * MODEL_RING_BYTES))
    return 0;
  for (g_pose_count = POSES; !gpu_mem_alloc(&g_m_poses, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, (unsigned)g_pose_count * POSE_BYTES);)
    if ((g_pose_count /= 2) < 2 * POSES_KEEP) return 0;
  gfx_model_room(0);
  g_m_pictures[0].at = g_m_comp.base;
  if (!model_texture(GFX_MODEL_SIZE, g_m_target.base, &g_m_target_tex) || !model_texture(MODEL_COMP, g_m_comp.base, &g_m_pictures[0].tex)) return 0;
  for (int i = MODEL_SIZES - 1; i >= 0; --i) {
    const int whole = model_surface(k_model_size[i].w, k_model_size[i].h, GFX_MODEL_SIZE, SCE_GXM_MULTISAMPLE_4X, g_m_target.base,
                                    &g_m_sizes[i].target) &&
                      model_target(k_model_size[i].w, k_model_size[i].h, SCE_GXM_MULTISAMPLE_4X, &g_m_sizes[i].target_rt) &&
                      model_target(k_model_size[i].comp_w, k_model_size[i].comp_h, SCE_GXM_MULTISAMPLE_NONE, &g_m_sizes[i].comp_rt);
    if (!whole && i == MODEL_SIZES - 1) return 0;  // without a smaller one it is only slower
  }
  // The two targets are of values; what is shown of them is read as light like any texture.
  if (g_lit) sceGxmTextureSetGammaMode(&g_m_pictures[0].tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  // Four samples a pixel are 2x2 of them: the stride counts samples (640 is a multiple of 32).
  if (sceGxmDepthStencilSurfaceInit(&g_m_depth_sfc, SCE_GXM_DEPTH_STENCIL_FORMAT_D16,
                                    SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, GFX_MODEL_SIZE * 2,
                                    g_m_depth.base, NULL) < 0 ||
      sceGxmDepthStencilSurfaceInit(&g_m_comp_depth_sfc, SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED,
                                    (MODEL_COMP + 31) & ~31, g_m_depth.base, NULL) < 0)  // neither is kept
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
      [MP_SOLID_MS] = {g_pid_color_f, SCE_GXM_MULTISAMPLE_4X, NULL, &color_v_gxp_start},  // an opaque colour
      [MP_FADED_MS] = {g_pid_color_f, SCE_GXM_MULTISAMPLE_4X, &k_model, &color_v_gxp_start},
      [MP_TEX_MS] = {g_pid_tex_f, SCE_GXM_MULTISAMPLE_4X, &k_model, &texture_v_gxp_start},
      [MP_OPAQUE_MS] = {g_pid_tex_f, SCE_GXM_MULTISAMPLE_4X, NULL, &texture_v_gxp_start},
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
  for (int i = 0; i < MODEL_SIZES; ++i) {
    if (g_m_sizes[i].target_rt) sceGxmDestroyRenderTarget(g_m_sizes[i].target_rt);
    if (g_m_sizes[i].comp_rt) sceGxmDestroyRenderTarget(g_m_sizes[i].comp_rt);
  }
  memset(g_m_sizes, 0, sizeof g_m_sizes);
  gpu_mem_free(&g_m_target);
  gpu_mem_free(&g_m_depth);
  gpu_mem_free(&g_m_comp);
  gpu_mem_free(&g_m_ring);
  gpu_mem_free(&g_m_poses);
  g_pose_count = g_pose_room = 0;
  memset(g_m_pictures, 0, sizeof g_m_pictures);  // their pieces go with the textures' memory
  memset(g_apart, 0, sizeof g_apart);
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
    if (g_model_state < 0) {
      log_line("no Don: the GPU's targets, memory or programs for it cannot be had");
      model_release();
    }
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

// Sets up a draw of `program`: its vertex program, the projection of a target of w x h whose first pixel is `from`
// (y down, z 1 near .. 0 far, as vita2d's) and, for a tinted program, the colour multiplier.
static void model_program(int program, const float from[2], int w, int h, float mul) {
  SceGxmContext* ctx = vita2d_get_context();
  const int textured = program != MP_CLEAR_MS && program != MP_SOLID_MS && program != MP_FADED_MS && program != MP_CLEAR;
  float wvp[16];
  void* buf = NULL;
  matrix_init_orthographic(wvp, from[0], from[0] + (float)w, from[1] + (float)h, from[1], 0.0f, 1.0f);
  sceGxmSetVertexProgram(ctx, textured ? _vita2d_textureVertexProgram : _vita2d_colorVertexProgram);
  sceGxmSetFragmentProgram(ctx, g_m_fp[program]);
  if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0)
    sceGxmSetUniformDataF(buf, textured ? _vita2d_textureWvpParam : _vita2d_colorWvpParam, 0, 16, wvp);
  if (program == MP_ADD) {
    const float tint[4] = {mul, mul, mul, mul};
    if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0)
      sceGxmSetUniformDataF(buf, _vita2d_textureTintColorParam, 0, 4, tint);
  }
}

static void model_clear(int program, const float from[2], int w, int h, const float area[4]) {
  vita2d_color_vertex* v = (vita2d_color_vertex*)ring_alloc(4 * sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].x = area[(i & 1) ? 2 : 0];
    v[i].y = area[(i & 2) ? 3 : 1];
    v[i].z = 0.0f;  // as far as the depth's background: everything drawn later is in front
    v[i].color = 0;
  }
  model_program(program, from, w, h, 1.0f);
  sceGxmSetVertexStream(vita2d_get_context(), 0, v);
  sceGxmDraw(vita2d_get_context(), SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}

int gfx_model_poses(void) { return gfx_model_ready() ? g_pose_room : 0; }

int gfx_model_room(unsigned bytes) {
  const unsigned all = (unsigned)g_pose_count * POSE_BYTES;
  if (!all) return 0;
  g_pose_bytes = bytes ? (bytes + 255u) & ~255u : POSE_BYTES;
  if (g_pose_bytes > all / (2 * POSES_KEEP)) g_pose_bytes = (all / (2 * POSES_KEEP)) & ~255u;
  g_pose_room = (int)(all / g_pose_bytes);
  if (g_pose_room > POSES) g_pose_room = POSES;
  return g_pose_room;
}

unsigned gfx_model_bytes(int verts, int corners) {
  return (unsigned)verts * (unsigned)sizeof(GfxModelVertex) + (unsigned)corners * (unsigned)sizeof(uint16_t) + 32u;
}

int gfx_model_apart(int which, unsigned bytes) {
  if (g_model_state != 1) return -1;
  free_later(g_apart[which].mem);
  g_apart[which].mem = bytes ? heap_take(bytes) : NULL;
  g_apart[which].bytes = g_apart[which].mem ? bytes : 0;
  return g_apart[which].mem ? POSES + which : -1;
}

// Where a pose's memory begins, and how much it is.
static char* pose_at(int pose, unsigned* bytes) {
  *bytes = pose < POSES ? g_pose_bytes : g_apart[pose - POSES].bytes;
  return pose < POSES ? (char*)g_m_poses.base + (unsigned)pose * g_pose_bytes : (char*)gpu_heap_at(g_apart[pose - POSES].mem);
}

void gfx_model_pose(int pose) {
  g_poses[pose].parts = 0;
  g_poses[pose].used = 0;
  g_poses[pose].from[0] = g_poses[pose].from[1] = GFX_MODEL_SIZE;
  g_poses[pose].to[0] = g_poses[pose].to[1] = 0;
}

static void* pose_alloc(int pose, unsigned size) {
  const unsigned at = (g_poses[pose].used + 15u) & ~15u;
  unsigned bytes;
  char* const base = pose_at(pose, &bytes);
  if (at + size > bytes) return NULL;
  g_poses[pose].used = at + size;
  return base + at;
}

// Copies what the triangles use for the GPU, `size` floats a corner: x, y, a z of 0.98 (near) to 0.02, and then u, v
// or, with four floats, a colour, whose alpha is the corner's u if it is `faded`. Notes how far they reach.
static void add_part(int pose, const GfxTexture* tex, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx, uint32_t color, int program,
                     int opaque) {
  static const float SCALE[4] = {1, 1, -0.96f, 1}, SHIFT[4] = {0, 0, 0.98f, 0};
  const float32x4_t scale = vld1q_f32(SCALE), shift = vld1q_f32(SHIFT);
  const int size = tex ? 5 : 4;
  enum { MOST = 24 * 1024 };  // DON_MOST_VERTS and what the line's cuts make of them; the threads' stacks are 128 KB
  if (nidx < 3 || nverts > MOST || g_poses[pose].parts == POSE_PARTS) return;
  uint16_t place[nverts];
  uint16_t* index = (uint16_t*)pose_alloc(pose, (unsigned)nidx * sizeof *index);
  float* out = index ? (float*)pose_alloc(pose, 0) : NULL;
  if (!out) return;
  memset(place, 0xFF, (size_t)nverts * sizeof *place);
  unsigned bytes;
  const char* const base = pose_at(pose, &bytes);
  const int most = (int)((bytes - (unsigned)((char*)out - base)) / ((unsigned)size * sizeof(float)));
  float32x2_t from = vld1_f32(g_poses[pose].from), to = vld1_f32(g_poses[pose].to);
  const float* first = out;
  int used = 0;
  for (int i = 0; i < nidx; ++i) {
    const int k = idx[i];
    if (place[k] == 0xFFFF) {
      if (used == most) return;
      place[k] = (uint16_t)used++;
      float32x4_t at = vld1q_f32(&v[k].x);
      from = vmin_f32(from, vget_low_f32(at));
      to = vmax_f32(to, vget_low_f32(at));
      at = vmlaq_f32(shift, at, scale);
      if (program == MP_FADED_MS) color = (color & 0xFFFFFFu) | (uint32_t)(v[k].u * 255.0f + 0.5f) << 24;
      if (size == 4) at = vreinterpretq_f32_u32(vsetq_lane_u32(color, vreinterpretq_u32_f32(at), 3));
      else memcpy(out + 4, &v[k].v, sizeof(float));
      vst1q_f32(out, at);
      out += size;
    }
    index[i] = place[k];
  }
  pose_alloc(pose, (unsigned)(used * size) * sizeof(float));
  vst1_f32(g_poses[pose].from, from);
  vst1_f32(g_poses[pose].to, to);
  const int part = g_poses[pose].parts++;
  g_poses[pose].part[part].tex = tex;
  g_poses[pose].part[part].v = first;
  g_poses[pose].part[part].index = index;
  g_poses[pose].part[part].n = nidx;
  g_poses[pose].part[part].program = (uint8_t)program;
  g_poses[pose].part[part].opaque = (uint8_t)opaque;
}
_Static_assert(sizeof(GfxModelVertex) == 20 && sizeof(vita2d_texture_vertex) == 20 && sizeof(vita2d_color_vertex) == 16, "add_part");

void gfx_model_textured(int pose, const GfxTexture* tex, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx, int opaque) {
  if (tex) add_part(pose, tex, v, nverts, idx, nidx, 0, opaque ? MP_OPAQUE_MS : MP_TEX_MS, opaque);
}

void gfx_model_solid(int pose, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx, uint32_t color, int faded) {
  add_part(pose, NULL, v, nverts, idx, nidx, color, faded ? MP_FADED_MS : MP_SOLID_MS, 0);
}

static void draw_triangles(int pose, int part) {
  sceGxmSetVertexStream(vita2d_get_context(), 0, g_poses[pose].part[part].v);
  sceGxmDraw(vita2d_get_context(), SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g_poses[pose].part[part].index,
             (unsigned)g_poses[pose].part[part].n);
}

static void draw_part(int pose, int part, int w, int h) {
  SceGxmContext* ctx = vita2d_get_context();
  const GfxTexture* tex = g_poses[pose].part[part].tex;
  model_program(g_poses[pose].part[part].program, g_m_from, w, h, 1.0f);
  if (tex) {
    SceGxmTexture t = tex->tex;
    sceGxmTextureSetGammaMode(&t, SCE_GXM_TEXTURE_GAMMA_NONE);
    const int pot = !(tex->w & (tex->w - 1)) && !(tex->h & (tex->h - 1));
    sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetUAddrMode(&t, pot ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&t, pot ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmSetFragmentTexture(ctx, 0, &t);
  }
  draw_triangles(pose, part);
}

// The composite's area, reading the target (dx, dy) target pixels away.
static void model_tap(const float area[4], float dx, float dy, float fx, float fy) {
  vita2d_texture_vertex* v = (vita2d_texture_vertex*)ring_alloc(4 * sizeof *v);
  if (!v) return;
  for (int i = 0; i < 4; ++i) {
    v[i].x = area[(i & 1) ? 2 : 0];
    v[i].y = area[(i & 2) ? 3 : 1];
    v[i].z = 0.01f;  // behind all of the model
    v[i].u = ((v[i].x - fx) * 2.0f + dx - g_m_from[0]) / (float)GFX_MODEL_SIZE;
    v[i].v = ((v[i].y - fy) * 2.0f + dy - g_m_from[1]) / (float)GFX_MODEL_SIZE;
  }
  sceGxmSetVertexStream(vita2d_get_context(), 0, v);
  sceGxmDraw(vita2d_get_context(), SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16,
             vita2d_get_linear_indices(), 4);
}

// The memory of a composite beside the first.
static int picture_make(int picture) {
  if (g_m_pictures[picture].at) return 1;
  GpuPiece* mem = heap_take(MODEL_COMP * MODEL_COMP * 4);
  if (!mem) return 0;
  g_m_pictures[picture].mem = mem;
  g_m_pictures[picture].at = gpu_heap_at(mem);
  model_texture(MODEL_COMP, g_m_pictures[picture].at, &g_m_pictures[picture].tex);
  if (g_lit) sceGxmTextureSetGammaMode(&g_m_pictures[picture].tex, SCE_GXM_TEXTURE_GAMMA_BGR);
  return 1;
}

void gfx_model_forget(int picture) {
  free_later(g_m_pictures[picture].mem);
  memset(&g_m_pictures[picture], 0, sizeof g_m_pictures[picture]);
}

int gfx_model_draw(int pose, int behind, int picture, float thickness, float fx, float fy) {
  if (g_model_state != 1 || !picture_make(picture)) return 0;
  SceGxmContext* ctx = vita2d_get_context();
  float* const area = g_m_pictures[picture].area;
  float* const comp_from = g_m_pictures[picture].from;
  g_model_ring = (g_model_ring + 1) % MODEL_RING;
  g_model_used = 0;
  const float size = (float)MODEL_COMP;
  float read[4];  // of the target, by the composite: the rest of it keeps what it had
  for (int k = 0; k < 2; ++k) {  // what the taps reach of it
    const float f = k ? fy : fx;
    area[k] = fmaxf(0, floorf((g_poses[pose].from[k] - thickness - 1) * 0.5f + f - 1));
    area[2 + k] = fmaxf(area[k], fminf(size, ceilf((g_poses[pose].to[k] + thickness + 1) * 0.5f + f + 1)));
    read[k] = fmaxf(0, floorf((area[k] - f) * 2 - thickness - 2));
    read[2 + k] = fminf(GFX_MODEL_SIZE, ceilf((area[2 + k] - f) * 2 + thickness + 2));
  }
  // One more all round: shown between two pixels, the edge is read together with what is next to it.
  const float about[4] = {fmaxf(0, area[0] - 1), fmaxf(0, area[1] - 1), fminf(size, area[2] + 1), fminf(size, area[3] + 1)};
  int as = 0;
  while (as < MODEL_SIZES - 1 && (!g_m_sizes[as].comp_rt || read[2] - read[0] > (float)k_model_size[as].w || read[3] - read[1] > (float)k_model_size[as].h ||
                                  about[2] - about[0] > (float)k_model_size[as].comp_w || about[3] - about[1] > (float)k_model_size[as].comp_h)) ++as;
  const int w = k_model_size[as].w, h = k_model_size[as].h, comp_w = k_model_size[as].comp_w, comp_h = k_model_size[as].comp_h;
  for (int k = 0; k < 2; ++k) {
    g_m_from[k] = as < MODEL_SIZES - 1 ? read[k] : 0;
    comp_from[k] = as < MODEL_SIZES - 1 ? about[k] : 0;
  }
  SceGxmColorSurface comp;
  if (!model_surface(comp_w, comp_h, MODEL_COMP, SCE_GXM_MULTISAMPLE_NONE, g_m_pictures[picture].at, &comp)) return 0;
  sceGxmBeginScene(ctx, 0, g_m_sizes[as].target_rt, NULL, NULL, NULL, &g_m_sizes[as].target, &g_m_depth_sfc);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
  sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
  model_clear(MP_CLEAR_MS, g_m_from, w, h, read);
  if (behind >= 0) {
    model_program(MP_SOLID_MS, g_m_from, w, h, 1.0f);
    sceGxmSetFrontFragmentProgramEnable(ctx, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
    for (int textured = 0; textured < 2; ++textured) {
      if (textured) model_program(MP_OPAQUE_MS, g_m_from, w, h, 1.0f);
      for (int i = 0; i < g_poses[behind].parts; ++i)
        if (!g_poses[behind].part[i].tex == !textured) draw_triangles(behind, i);
    }
    sceGxmSetFrontFragmentProgramEnable(ctx, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
  }
  for (int i = 0; i < g_poses[pose].parts; ++i) draw_part(pose, i, w, h);
  sceGxmEndScene(ctx, NULL, NULL);

  sceGxmBeginScene(ctx, 0, g_m_sizes[as].comp_rt, NULL, NULL, NULL, &comp, &g_m_comp_depth_sfc);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
  sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
  model_clear(MP_CLEAR, comp_from, comp_w, comp_h, about);
  model_program(MP_ADD, comp_from, comp_w, comp_h, 0.25f);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_target_tex);
  for (int k = 0; k < 4; ++k)
    model_tap(area, (k & 1) ? 0.5f : -0.5f, (k & 2) ? 0.5f : -0.5f, fx, fy);
  // The rim adds nothing where the model itself is opaque, its line aside: that is most of the area, and sixteen
  // taps. There its triangles, as a depth alone, keep them away.
  const float from[2] = {2 * (comp_from[0] - fx), 2 * (comp_from[1] - fy)};
  model_program(MP_MAX, from, 2 * comp_w, 2 * comp_h, 1.0f);
  sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
  sceGxmSetFrontFragmentProgramEnable(ctx, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
  for (int i = 0; i < g_poses[pose].parts; ++i)
    if (g_poses[pose].part[i].opaque && behind < 0) draw_triangles(pose, i);
  sceGxmSetFrontFragmentProgramEnable(ctx, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
  sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_LESS_EQUAL);
  model_program(MP_MAX, comp_from, comp_w, comp_h, 1.0f);
  sceGxmSetFragmentTexture(ctx, 0, &g_m_target_tex);
  for (int k = 0; k < 16; ++k) {
    const float a = 6.28318530718f * ((float)k + 0.5f) / 16.0f;
    model_tap(area, cosf(a) * thickness, sinf(a) * thickness, fx, fy);
  }
  static SceGxmNotification done;
  done.address = sceGxmGetNotificationRegion() + RINGS;
  ++done.value;
  sceGxmEndScene(ctx, NULL, &done);
  gpu_given(&done, g_frame + 1, 1);  // it is the coming frame's
  return 1;
}

void gfx_model_show(int picture, float x, float y, float scale, float alpha) {
  if (g_model_state != 1 || alpha <= 0.0f || !g_m_pictures[picture].at) return;
  const float* const area = g_m_pictures[picture].area;
  const float* const comp_from = g_m_pictures[picture].from;
  if (alpha > 1.0f) alpha = 1.0f;
  const float fade[4] = {alpha, alpha, alpha, alpha};
  if (!draw_with(&g_m_pictures[picture].tex, fade, g_m_fp[MP_SHOW], OF_TINTED, 0)) return;
  vita2d_texture_vertex v[4];
  for (int c = 0; c < 4; ++c) {
    const float at[2] = {area[c == 1 || c == 2 ? 2 : 0], area[c >= 2 ? 3 : 1]};
    v[c] = (vita2d_texture_vertex){x + at[0] * scale, y + at[1] * scale, depth(), (at[0] - comp_from[0]) / (float)MODEL_COMP,
                                  (at[1] - comp_from[1]) / (float)MODEL_COMP};
  }
  shape(v, 4);
}
