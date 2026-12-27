// What world mode's hall costs on a PS Vita: draws upstream's hall, cabinets and N walking people with vita2d's own
// programs in many settings, one after the other, writes the CPU's and the GPU's time of each to
// ux0:data/ourtaiko-world-spike/log.txt, and ends by itself after about two or three minutes. START ends it sooner.
// Not the game: no network, no input, nothing of ux0:data/ourtaiko is touched. See ../B5-world.md.
//
// vita2d's programs are all there are without Sony's compiler: a texture; a texture times one colour; the corners'
// colours. So what is lit is drawn twice: its picture, then its light, which multiplies what is there and doubles it.
#include <arm_neon.h>
#include <math.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned _newlib_heap_size_user = 16 * 1024 * 1024;

#define FOLDER "ux0:data/ourtaiko-world-spike"
#define W 960
#define H 544
#define SMALL_W 720
#define SMALL_H 408
#define SCREEN_W 480
#define SCREEN_H 272
#define BUFFERS 3
#define PEOPLE 30
#define CABINETS 4
#define ALIGN(x, a) (((x) + (a) - 1) & ~((unsigned)(a) - 1))

extern const SceGxmProgram color_v_gxp_start, texture_v_gxp_start, color_f_gxp_start, texture_f_gxp_start, texture_tint_f_gxp_start;

// ---------------------------------------------------------------- the log

static void say(const char* format, ...) {
  char line[512];
  va_list args;
  va_start(args, format);
  int n = vsnprintf(line, sizeof line - 1, format, args);
  va_end(args);
  if (n > (int)sizeof line - 2) n = sizeof line - 2;
  line[n++] = '\n';
  line[n] = 0;
  sceClibPrintf("SPIKE %s", line);
  SceUID f = sceIoOpen(FOLDER "/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
  if (f < 0) return;
  sceIoWrite(f, line, (SceSize)n);
  sceIoClose(f);
}

static void say_memory(const char* when) {
  SceKernelFreeMemorySizeInfo left = {.size = sizeof left};
  if (sceKernelGetFreeMemorySize(&left) >= 0)
    say("free KB %s: main %d, video %d, contiguous %d", when, left.size_user / 1024, left.size_cdram / 1024, left.size_phycont / 1024);
}

static _Noreturn void quit(int code) {
  say(code ? "gave up" : "done");
  sceKernelExitProcess(code);
  for (;;) sceKernelDelayThread(1000000);
}

static int must(int result, const char* what) {
  if (result >= 0) return result;
  say("%s: 0x%08X", what, (unsigned)result);
  quit(1);
}

static uint64_t now(void) { return sceKernelGetProcessTimeWide(); }

// ---------------------------------------------------------------- memory

enum { MAIN = SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, VIDEO = SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW };

static void* take(int type, unsigned size, const char* what) {
  void* base = NULL;
  const SceUID id = must(sceKernelAllocMemBlock(what, (SceKernelMemBlockType)type, ALIGN(size, type == VIDEO ? 256 * 1024 : 4096), NULL), what);
  must(sceKernelGetMemBlockBase(id, &base), what);
  must(sceGxmMapMemory(base, ALIGN(size, 4096), SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE), what);
  return base;
}

static void* take_usse(unsigned size, unsigned* offset, int vertex) {
  void* base = NULL;
  const SceUID id = must(sceKernelAllocMemBlock("usse", MAIN, ALIGN(size, 4096), NULL), "usse");
  must(sceKernelGetMemBlockBase(id, &base), "usse");
  must(vertex ? sceGxmMapVertexUsseMemory(base, size, offset) : sceGxmMapFragmentUsseMemory(base, size, offset), "usse");
  return base;
}

// ---------------------------------------------------------------- the pack (convert.py)

typedef struct { char name[16]; unsigned at, bytes, a, b; } Part;
static char* g_pack;     // in video memory, which the CPU reads slowly
static Part g_parts[64];  // so its table is here too
static unsigned g_pack_bytes, g_part_count;

static const Part* part(const char* name) {
  for (unsigned i = 0; i < g_part_count; ++i)
    if (!strncmp(g_parts[i].name, name, 16)) return g_parts + i;
  say("no part %s", name);
  quit(1);
}
static void* data(const char* name) { return g_pack + part(name)->at; }
static void* copied(const char* name) {  // for the CPU to read
  const Part* p = part(name);
  void* to = malloc(p->bytes);
  if (!to) quit(1);
  return memcpy(to, g_pack + p->at, p->bytes);
}

static void read_pack(void) {
  const uint64_t since = now();
  const SceUID f = must(sceIoOpen("app0:world.bin", SCE_O_RDONLY, 0), "world.bin");
  g_pack_bytes = (unsigned)sceIoLseek32(f, 0, SCE_SEEK_END);
  sceIoLseek32(f, 0, SCE_SEEK_SET);
  g_pack = take(VIDEO, g_pack_bytes, "pack");
  for (unsigned at = 0; at < g_pack_bytes;) {
    const unsigned want = g_pack_bytes - at < 1 << 20 ? g_pack_bytes - at : 1 << 20;
    const int n = must(sceIoRead(f, g_pack + at, want), "read");
    if (!n) quit(1);
    at += (unsigned)n;
  }
  sceIoClose(f);
  g_part_count = ((unsigned*)g_pack)[1];
  if (g_part_count > sizeof g_parts / sizeof *g_parts) quit(1);
  memcpy(g_parts, g_pack + 16, g_part_count * sizeof *g_parts);
  say("the pack: %u KB in %u ms", g_pack_bytes / 1024, (unsigned)((now() - since) / 1000));
}

// ---------------------------------------------------------------- the GPU

static SceGxmContext* g_ctx;
static SceGxmShaderPatcher* g_patcher;
static struct { void* at; SceGxmColorSurface surface; SceGxmSyncObject* sync; } g_buffer[BUFFERS];
static SceGxmRenderTarget *g_target, *g_target_ms, *g_target_small, *g_target_screen;
static SceGxmDepthStencilSurface g_depth, g_depth_ms;
static struct { SceGxmTexture tex; SceGxmColorSurface surface; } g_small, g_screen[2];
static int g_back;

enum { V_STILL, V_PERSON, V_QUAD, V_STILL_COLOR, V_PERSON_COLOR, VS };
enum { F_SOLID, F_ALPHA, F_LIGHT, F_TINT, F_GLOW, F_COLOR_LIGHT, FS };
static SceGxmVertexProgram* g_v[VS];
static SceGxmFragmentProgram* g_f[2][FS];  // of one sample a pixel, and of four
static const SceGxmProgramParameter *g_wvp[2], *g_tint;

static void* patcher_alloc(void* user, SceSize size) { (void)user; return malloc(size); }
static void patcher_free(void* user, void* mem) { (void)user; free(mem); }

static void flip(const void* callback_data) {
  const SceDisplayFrameBuf fb = {sizeof fb, *(void* const*)callback_data, W, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, W, H};
  sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
  sceDisplayWaitVblankStart();
}

static SceGxmRenderTarget* target(int w, int h, SceGxmMultisampleMode ms) {
  SceGxmRenderTarget* to;
  const SceGxmRenderTargetParams p = {.width = (uint16_t)w, .height = (uint16_t)h, .scenesPerFrame = 1, .multisampleMode = (uint16_t)ms, .driverMemBlock = -1};
  must(sceGxmCreateRenderTarget(&p, &to), "render target");
  return to;
}

static void picture_target(SceGxmTexture* tex, SceGxmColorSurface* surface, int w, int h) {
  const int stride = ALIGN(w, 32);
  void* at = take(VIDEO, (unsigned)(stride * h * 4), "picture");
  must(sceGxmTextureInitLinearStrided(tex, at, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, (unsigned)w, (unsigned)h, (unsigned)stride * 4), "picture");
  sceGxmTextureSetMagFilter(tex, SCE_GXM_TEXTURE_FILTER_LINEAR);  // a strided picture's one filter
  must(sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                              SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, (unsigned)w, (unsigned)h, (unsigned)stride, at), "picture");
}

static const SceGxmProgramParameter* uniform_of(const SceGxmProgram* program) {
  for (unsigned i = 0; i < sceGxmProgramGetParameterCount(program); ++i) {
    const SceGxmProgramParameter* p = sceGxmProgramGetParameter(program, i);
    if (sceGxmProgramParameterGetCategory(p) == SCE_GXM_PARAMETER_CATEGORY_UNIFORM) return p;
  }
  say("a program without its uniform");
  quit(1);
}

static void gpu_programs(void) {
  static const SceGxmProgram* const V[2] = {&texture_v_gxp_start, &color_v_gxp_start};
  static const SceGxmProgram* const F[3] = {&texture_f_gxp_start, &texture_tint_f_gxp_start, &color_f_gxp_start};
  SceGxmShaderPatcherId v[2], f[3];
  for (int i = 0; i < 2; ++i) must(sceGxmShaderPatcherRegisterProgram(g_patcher, V[i], &v[i]), "program"), g_wvp[i] = uniform_of(V[i]);
  for (int i = 0; i < 3; ++i) must(sceGxmShaderPatcherRegisterProgram(g_patcher, F[i], &f[i]), "program");
  g_tint = uniform_of(F[1]);
#define REG(p, name) ((uint16_t)sceGxmProgramParameterGetResourceIndex(sceGxmProgramFindParameterByName(V[p], name)))
  const uint16_t at = REG(0, "aPosition"), uv = REG(0, "aTexcoord"), at_c = REG(1, "aPosition"), color = REG(1, "aColor");
  const SceGxmVertexStream S8 = {8, SCE_GXM_INDEX_SOURCE_INDEX_16BIT}, S4 = {4, SCE_GXM_INDEX_SOURCE_INDEX_16BIT},
                           S16 = {16, SCE_GXM_INDEX_SOURCE_INDEX_16BIT}, S20 = {20, SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
  const struct { SceGxmVertexAttribute a[2]; SceGxmVertexStream s[2]; int program, streams; } k[VS] = {
      [V_STILL] = {{{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_S16N, 3, at}, {1, 0, SCE_GXM_ATTRIBUTE_FORMAT_U16N, 2, uv}}, {S8, S4}, 0, 2},
      [V_PERSON] = {{{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, at}, {1, 0, SCE_GXM_ATTRIBUTE_FORMAT_U16N, 2, uv}}, {S16, S4}, 0, 2},
      [V_QUAD] = {{{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, at}, {0, 12, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, uv}}, {S20}, 0, 1},
      [V_STILL_COLOR] = {{{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_S16N, 3, at_c}, {1, 0, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4, color}}, {S8, S4}, 1, 2},
      [V_PERSON_COLOR] = {{{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, at_c}, {0, 12, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4, color}}, {S16}, 1, 1},
  };
  for (int i = 0; i < VS; ++i)
    must(sceGxmShaderPatcherCreateVertexProgram(g_patcher, v[k[i].program], k[i].a, 2, k[i].s, (unsigned)k[i].streams, &g_v[i]), "vertex program");
#define BLEND(src, dst) {SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_##src, SCE_GXM_BLEND_FACTOR_##dst, SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE}
  static const SceGxmBlendInfo alpha = BLEND(SRC_ALPHA, ONE_MINUS_SRC_ALPHA), add = BLEND(ONE, ONE), twice = BLEND(DST_COLOR, SRC_COLOR);
  const struct { int program; const SceGxmBlendInfo* blend; const SceGxmProgram* vertex; } p[FS] = {
      [F_SOLID] = {0, NULL, V[0]}, [F_ALPHA] = {0, &alpha, V[0]}, [F_LIGHT] = {0, &twice, V[0]},
      [F_TINT] = {1, &alpha, V[0]}, [F_GLOW] = {1, &add, V[0]}, [F_COLOR_LIGHT] = {2, &twice, V[1]}};
  for (int ms = 0; ms < 2; ++ms)
    for (int i = 0; i < FS; ++i)
      must(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, f[p[i].program], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                    ms ? SCE_GXM_MULTISAMPLE_4X : SCE_GXM_MULTISAMPLE_NONE, p[i].blend, p[i].vertex, &g_f[ms][i]), "fragment program");
}

static void gpu_init(void) {
  const SceGxmInitializeParams init = {.displayQueueMaxPendingCount = BUFFERS - 1, .displayQueueCallback = flip,
                                       .displayQueueCallbackDataSize = sizeof(void*), .parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE};
  must(sceGxmInitialize(&init), "gxm");
  unsigned usse;
  SceGxmContextParams c = {.hostMem = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE), .hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE,
                           .vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, .vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE,
                           .fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE,
                           .fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE};
  c.vdmRingBufferMem = take(MAIN, c.vdmRingBufferMemSize, "vdm");
  c.vertexRingBufferMem = take(MAIN, c.vertexRingBufferMemSize, "vertex ring");
  c.fragmentRingBufferMem = take(MAIN, c.fragmentRingBufferMemSize, "fragment ring");
  c.fragmentUsseRingBufferMem = take_usse(c.fragmentUsseRingBufferMemSize, &usse, 0);
  c.fragmentUsseRingBufferOffset = usse;
  must(sceGxmCreateContext(&c, &g_ctx), "context");
  unsigned vu, fu;
  SceGxmShaderPatcherParams p = {.hostAllocCallback = patcher_alloc, .hostFreeCallback = patcher_free,
                                 .bufferMemSize = 64 * 1024, .vertexUsseMemSize = 64 * 1024, .fragmentUsseMemSize = 64 * 1024};
  p.bufferMem = take(MAIN, p.bufferMemSize, "patcher");
  p.vertexUsseMem = take_usse(p.vertexUsseMemSize, &vu, 1);
  p.fragmentUsseMem = take_usse(p.fragmentUsseMemSize, &fu, 0);
  p.vertexUsseOffset = vu;
  p.fragmentUsseOffset = fu;
  must(sceGxmShaderPatcherCreate(&p, &g_patcher), "patcher");
  gpu_programs();
  for (int i = 0; i < BUFFERS; ++i) {
    g_buffer[i].at = take(VIDEO, W * H * 4, "display");
    must(sceGxmSyncObjectCreate(&g_buffer[i].sync), "sync");
  }
  g_target = target(W, H, SCE_GXM_MULTISAMPLE_NONE);
  g_target_ms = target(W, H, SCE_GXM_MULTISAMPLE_4X);
  g_target_small = target(SMALL_W, SMALL_H, SCE_GXM_MULTISAMPLE_NONE);
  g_target_screen = target(SCREEN_W, SCREEN_H, SCE_GXM_MULTISAMPLE_NONE);
  // One picture's depth is of use to nobody once it is drawn: it need not leave the GPU's tiles.
  must(sceGxmDepthStencilSurfaceInit(&g_depth, SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, W, take(VIDEO, W * H * 2, "depth"), NULL), "depth");
  must(sceGxmDepthStencilSurfaceInit(&g_depth_ms, SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, 2 * W, take(VIDEO, 4 * W * H * 2, "depth"), NULL), "depth");
  picture_target(&g_small.tex, &g_small.surface, SMALL_W, SMALL_H);
  for (int i = 0; i < 2; ++i) picture_target(&g_screen[i].tex, &g_screen[i].surface, SCREEN_W, SCREEN_H);
}

static SceGxmTexture packed(const char* name, SceGxmTextureFormat format, SceGxmTextureAddrMode beyond) {
  const Part* p = part(name);
  SceGxmTexture t;
  must(format == SCE_GXM_TEXTURE_FORMAT_U8_RRRR || format == SCE_GXM_TEXTURE_FORMAT_U8_R111
           ? sceGxmTextureInitLinear(&t, g_pack + p->at, format, p->a, p->a, 1)
           : sceGxmTextureInitSwizzled(&t, g_pack + p->at, format, p->a, p->a, p->b), name);
  sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
  if (p->b > 1) sceGxmTextureSetMipFilter(&t, SCE_GXM_TEXTURE_MIP_FILTER_ENABLED);
  sceGxmTextureSetUAddrMode(&t, beyond);
  sceGxmTextureSetVAddrMode(&t, beyond);
  return t;
}

// ---------------------------------------------------------------- numbers

typedef struct { float x, y, z; } V3;
typedef struct { float m[16]; } M4;  // a row of numbers times it: x' = x m0 + y m4 + z m8 + m12

static M4 times(const M4* a, const M4* b) {
  M4 r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) r.m[i * 4 + j] = a->m[i * 4] * b->m[j] + a->m[i * 4 + 1] * b->m[4 + j] + a->m[i * 4 + 2] * b->m[8 + j] + a->m[i * 4 + 3] * b->m[12 + j];
  return r;
}
static M4 placed(float x, float y, float z, float scale) { return (M4){{scale, 0, 0, 0, 0, scale, 0, 0, 0, 0, scale, 0, x, y, z, 1}}; }

typedef struct { V3 at, right, up, ahead; M4 to; } Eye;

// WorldCamera.cs: behind the player at 3.1 m or as far as there is room, ten degrees down; 56 degrees high.
static Eye eye_of(float x, float z, float yaw) {
  Eye e;
  const float pitch = 10 * (float)M_PI / 180, sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
  e.ahead = (V3){sy * cp, -sp, cy * cp};
  e.right = (V3){cy, 0, -sy};
  e.up = (V3){sy * sp, cp, cy * sp};
  float room = 3.1f;
  if (-e.ahead.x > 1e-3f) room = fminf(room, (8.7f - x) / -e.ahead.x);
  if (-e.ahead.x < -1e-3f) room = fminf(room, (-8.7f - x) / -e.ahead.x);
  if (-e.ahead.z < -1e-3f) room = fminf(room, (-5.7f - z) / -e.ahead.z);
  room = fmaxf(room, 0.25f);
  const float look = 1.42f + 0.45f * fmaxf(0, 1 - room / 3.1f);
  e.at = (V3){x - e.ahead.x * room, look - e.ahead.y * room, z - e.ahead.z * room};
  const float f = 1 / tanf(28 * (float)M_PI / 180), n = 0.1f, r = 40, zz = (r + n) / (r - n), zw = -2 * r * n / (r - n);
  const V3 a = e.right, b = e.up, c = e.ahead, p = e.at;
  const M4 view = {{a.x, b.x, c.x, 0, a.y, b.y, c.y, 0, a.z, b.z, c.z, 0, -(p.x * a.x + p.y * a.y + p.z * a.z), -(p.x * b.x + p.y * b.y + p.z * b.z), -(p.x * c.x + p.y * c.y + p.z * c.z), 1}};
  const M4 lens = {{f * H / W, 0, 0, 0, 0, f, 0, 0, 0, 0, zz, 1, 0, 0, zw, 0}};
  e.to = times(&view, &lens);
  return e;
}

static int box_seen(const Eye* e, const float lo[3], const float hi[3]) {
  int out = 63;
  const float* m = e->to.m;
  for (int i = 0; i < 8 && out; ++i) {
    const float x = i & 1 ? hi[0] : lo[0], y = i & 2 ? hi[1] : lo[1], z = i & 4 ? hi[2] : lo[2];
    const float cx = x * m[0] + y * m[4] + z * m[8] + m[12], cy = x * m[1] + y * m[5] + z * m[9] + m[13], cw = x * m[3] + y * m[7] + z * m[11] + m[15];
    out &= (cx < -cw) | (cx > cw) << 1 | (cy < -cw) << 2 | (cy > cw) << 3 | (cw < 0.1f) << 4 | 0;
  }
  return !out;
}

// ---------------------------------------------------------------- people: a skeleton of 74 bones, moved and skinned here

#define BONES 74
typedef struct { float32x4_t c[4]; } Bone;  // three columns and a place
static struct {
  int corners, body, hair;
  float *pos, *nrm, *weights;
  uint8_t *joints, *count;
  int parents[BONES];
  float local[BONES][3], rest[BONES][3];
  int legs[2], knees[2], arms[2], elbows[2], head;
  uint32_t light[32][32];
} g_man;
typedef struct { float x, z, yaw, phase; int drums; } Person;
static Person g_people[PEOPLE];
typedef struct { float x, y, z; uint32_t light; } PersonCorner;
static PersonCorner* g_skins[BUFFERS];  // PEOPLE of them each

static int bone_named(const char* names, const char* name) {
  for (int i = 0; i < BONES; ++i)
    if (!strncmp(names + i * 16, name, 16)) return i;
  say("no bone %s", name);
  quit(1);
}

static float to_light(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }

static void people_init(void) {
  g_man.corners = (int)part("man.pos")->a;
  g_man.body = (int)part("man.idx")->a;
  g_man.hair = (int)part("man.idx")->b;
  g_man.pos = copied("man.pos");
  g_man.nrm = copied("man.nrm");
  g_man.weights = copied("man.weights");
  g_man.joints = copied("man.joints");
  g_man.count = malloc((size_t)g_man.corners);
  for (int i = 0; i < g_man.corners; ++i) {  // the heaviest first, so that the rest can be left out
    float* w = g_man.weights + i * 4;
    uint8_t* j = g_man.joints + i * 4;
    for (int a = 1; a < 4; ++a)
      for (int b = a; b > 0 && w[b] > w[b - 1]; --b) {
        const float t = w[b]; w[b] = w[b - 1]; w[b - 1] = t;
        const uint8_t u = j[b]; j[b] = j[b - 1]; j[b - 1] = u;
      }
    g_man.count[i] = 1;
    while (g_man.count[i] < 4 && w[g_man.count[i]] > 0) ++g_man.count[i];
  }
  memcpy(g_man.parents, data("man.parents"), sizeof g_man.parents);
  memcpy(g_man.local, data("man.bones"), sizeof g_man.local);
  for (int i = 0; i < BONES; ++i)
    for (int k = 0; k < 3; ++k) g_man.rest[i][k] = g_man.local[i][k] + (g_man.parents[i] < 0 ? 0 : g_man.rest[g_man.parents[i]][k]);
  const char* names = copied("man.names");
  static const char* const SIDE[2] = {"_L", "_R"};
  char name[24];
  for (int s = 0; s < 2; ++s) {
    snprintf(name, sizeof name, "upperleg01%s", SIDE[s]); g_man.legs[s] = bone_named(names, name);
    snprintf(name, sizeof name, "lowerleg01%s", SIDE[s]); g_man.knees[s] = bone_named(names, name);
    snprintf(name, sizeof name, "upperarm01%s", SIDE[s]); g_man.arms[s] = bone_named(names, name);
    snprintf(name, sizeof name, "lowerarm01%s", SIDE[s]); g_man.elbows[s] = bone_named(names, name);
  }
  g_man.head = bone_named(names, "head");
  // Person.shader's light by the normal's height and its angle to the sun, as the GPU multiplies it (convert.py).
  static const float SKY[3] = {1, 0.84f, 0.76f}, AROUND[3] = {0.62f, 0.51f, 0.62f}, GROUND[3] = {0.34f, 0.22f, 0.27f}, SUN[3] = {1, 0.87f, 0.72f};
  for (int u = 0; u < 32; ++u)
    for (int s = 0; s < 32; ++s) {
      const float up = (u - 15.5f) / 15.5f, sun = fminf(fmaxf((s - 15.5f) / 15.5f * 0.7f + 0.3f, 0), 1);
      uint32_t c = 0xFF000000u;
      for (int k = 0; k < 3; ++k) {
        const float side = to_light(AROUND[k]), far = to_light(up > 0 ? SKY[k] : GROUND[k]);
        const float light = side + (far - side) * fabsf(up) + to_light(SUN[k]) * sun;
        c |= (uint32_t)(fminf(powf(light, 1 / 2.2f) / 2, 1) * 255 + 0.5f) << (8 * k);
      }
      g_man.light[u][s] = c;
    }
  for (int i = 0; i < BUFFERS; ++i) g_skins[i] = take(MAIN, (unsigned)(PEOPLE * g_man.corners) * sizeof(PersonCorner), "skins");
  // Five at the drums, as FakeHall.Fill has them, the others about the floor.
  static const int SEATS[5][2] = {{1, 1}, {2, 1}, {2, 2}, {4, 1}, {4, 2}};
  uint32_t seed = 20261225;
  for (int i = 0; i < PEOPLE; ++i) {
    Person* p = &g_people[i];
    float r[4];
    for (int k = 0; k < 4; ++k) { seed = seed * 1664525u + 1013904223u; r[k] = (float)(seed >> 8) / 16777216.0f; }
    *p = (Person){r[0] * 13 - 6.5f, r[1] * 7 - 4.6f, r[2] * 2 * (float)M_PI, r[3], 0};
    if (i % 3 == 0 && i / 3 < 5) {
      const int* seat = SEATS[i / 3];
      *p = (Person){-3.9f + 2.6f * (float)(seat[0] - 1) + (seat[1] == 1 ? -0.483f : 0.483f), 4.594f, (seat[1] == 1 ? 10 : -10) * (float)M_PI / 180, r[3], 1};
    }
  }
}

static Bone turned(const Bone* parent, const float at[3], const float r[9]) {  // r by columns
  Bone b;
  for (int k = 0; k < 3; ++k)
    b.c[k] = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(parent->c[0], r[k * 3]), parent->c[1], r[k * 3 + 1]), parent->c[2], r[k * 3 + 2]);
  b.c[3] = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(parent->c[3], parent->c[0], at[0]), parent->c[1], at[1]), parent->c[2], at[2]);
  return b;
}

// Stands in for PersonMotion and PersonBody: every bone is gone through, and the limbs swing.
static void pose(const Person* p, float seconds, Bone out[BONES]) {
  const float swing = sinf((p->phase + seconds) * 2 * (float)M_PI * (p->drums ? 2.5f : 1)), s = sinf(p->yaw), c = cosf(p->yaw);
  const Bone ground = {{{c, 0, -s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}, {p->x, 0, p->z, 0}}};
  for (int i = 0; i < BONES; ++i) {
    const Bone* on = g_man.parents[i] < 0 ? &ground : &out[g_man.parents[i]];
    float a = 0;  // about x
    for (int k = 0; k < 2; ++k) {
      const float way = k ? swing : -swing;
      if (i == g_man.legs[k]) a = p->drums ? 0 : -0.45f * way;
      else if (i == g_man.knees[k]) a = p->drums ? 0 : 0.35f + 0.35f * way;
      else if (i == g_man.arms[k]) a = p->drums ? -0.35f + 0.25f * way : 0.5f * way;
      else if (i == g_man.elbows[k]) a = p->drums ? 0.3f * way : 0.3f;
    }
    if (a == 0) {
      out[i] = *on;
      out[i].c[3] = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(on->c[3], on->c[0], g_man.local[i][0]), on->c[1], g_man.local[i][1]), on->c[2], g_man.local[i][2]);
    } else {
      const float ca = cosf(a), sa = sinf(a), r[9] = {1, 0, 0, 0, ca, sa, 0, -sa, ca};
      out[i] = turned(on, g_man.local[i], r);
    }
  }
  for (int i = 0; i < BONES; ++i) {  // from where a corner is at rest
    const float* r = g_man.rest[i];
    out[i].c[3] = vmlsq_n_f32(vmlsq_n_f32(vmlsq_n_f32(out[i].c[3], out[i].c[0], r[0]), out[i].c[1], r[1]), out[i].c[2], r[2]);
  }
}

static void skin(const Bone bones[BONES], PersonCorner* to) {
  // To the sun: WorldSceneAssets.cs has it at 50 and 18 degrees.
  const float32x4_t sun = {-0.198632f * 15.5f, 0.766044f * 15.5f, -0.611323f * 15.5f, 0};
  const float32x4_t half = vdupq_n_f32(15.5f);
  const float *pos = g_man.pos, *nrm = g_man.nrm, *w = g_man.weights;
  const uint8_t *j = g_man.joints, *count = g_man.count;
  for (int i = 0; i < g_man.corners; ++i, pos += 3, nrm += 3, w += 4, j += 4) {
    const Bone* b = &bones[j[0]];
    float32x4_t c0 = b->c[0], c1 = b->c[1], c2 = b->c[2], c3 = b->c[3];
    if (count[i] > 1) {
      c0 = vmulq_n_f32(c0, w[0]); c1 = vmulq_n_f32(c1, w[0]); c2 = vmulq_n_f32(c2, w[0]); c3 = vmulq_n_f32(c3, w[0]);
      for (int k = 1; k < count[i]; ++k) {
        b = &bones[j[k]];
        c0 = vmlaq_n_f32(c0, b->c[0], w[k]); c1 = vmlaq_n_f32(c1, b->c[1], w[k]);
        c2 = vmlaq_n_f32(c2, b->c[2], w[k]); c3 = vmlaq_n_f32(c3, b->c[3], w[k]);
      }
    }
    const float32x4_t p = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(c3, c0, pos[0]), c1, pos[1]), c2, pos[2]);
    const float32x4_t n = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(c0, nrm[0]), c1, nrm[1]), c2, nrm[2]);
    const float32x4_t s = vmulq_f32(n, sun);
    float32x2_t two = vpadd_f32(vget_low_f32(s), vget_high_f32(s));
    two = vpadd_f32(two, two);                                             // the sun's, times 15.5
    two = vset_lane_f32(vgetq_lane_f32(n, 1) * 15.5f, two, 1);             // and the height's
    const int32x2_t at = vcvt_s32_f32(vadd_f32(two, vget_low_f32(half)));
    const uint32_t light = g_man.light[vget_lane_s32(at, 1) & 31][vget_lane_s32(at, 0) & 31];
    vst1q_f32((float*)&to[i], vreinterpretq_f32_u32(vsetq_lane_u32(light, vreinterpretq_u32_f32(p), 3)));
  }
}

// ---------------------------------------------------------------- a frame

enum { CULL = 1, FLAT = 2, HALVED = 4, CABS = 8, HAZE = 16, THINGS = 32, LIT = 64, MS = 128, SMALL = 256, FAST = 512, FREE = 1024, LOW_CABS = 2048 };
#define ALL (CULL | CABS | HAZE | THINGS | LIT)
typedef struct { const char* name; int view, people, flags, screens; } Setting;
enum { DOOR, FRONT, CORNER, DRUM };
// WorldHallCostTests.cs has the first three; from none of them is a cabinet near enough for its fine shape, so: at a drum.
static const struct { float x, z, yaw; } VIEWS[] = {{0, -4.2f, 0}, {-2.4f, 0.8f, 0}, {7, -4.5f, -55}, {-2.6f, 4.594f, 0}};

static int g_ms, g_draws, g_triangles, g_seen;
static SceGxmTexture g_atlas[2], g_light[2], g_flat[2], g_cab[2], g_glow, g_blob, g_skin_tex;
typedef struct { float x, y, z, u, v; } Corner;
#define CORNERS 2048
static Corner* g_corners[BUFFERS];
static struct { const void *cells, *haze_at, *haze_uv, *haze_runs; } g_cpu;  // what the CPU goes through each frame
static uint16_t* g_quads;  // the indices of quads, one after the other
static int g_corner, g_ring;

static void with(int v, int f, const M4* to) {
  void* u;
  sceGxmSetVertexProgram(g_ctx, g_v[v]);
  sceGxmSetFragmentProgram(g_ctx, g_f[g_ms][f]);
  must(sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &u), "uniforms");
  sceGxmSetUniformDataF(u, g_wvp[v >= V_STILL_COLOR], 0, 16, to->m);
}
static void tint(float r, float g, float b, float a) {
  void* u;
  const float c[4] = {r, g, b, a};
  must(sceGxmReserveFragmentDefaultUniformBuffer(g_ctx, &u), "uniforms");
  sceGxmSetUniformDataF(u, g_tint, 0, 4, c);
}
static void draw(const uint16_t* index, int n) {
  must(sceGxmDraw(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, index, (unsigned)n), "draw");
  ++g_draws;
  g_triangles += n / 3;
}
static void depth(SceGxmDepthFunc f, int writes) {
  sceGxmSetFrontDepthFunc(g_ctx, f);
  sceGxmSetFrontDepthWriteEnable(g_ctx, writes ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
}
// Four corners from the top left, clockwise as the eye sees them; drawn by draw_quads.
static void quad(V3 at, V3 right, V3 down, float u0, float v0, float u1, float v1) {
  if (g_corner + 4 > CORNERS) return;
  Corner* c = g_corners[g_ring] + g_corner;
  c[0] = (Corner){at.x, at.y, at.z, u0, v0};
  c[1] = (Corner){at.x + right.x, at.y + right.y, at.z + right.z, u1, v0};
  c[2] = (Corner){at.x + right.x + down.x, at.y + right.y + down.y, at.z + right.z + down.z, u1, v1};
  c[3] = (Corner){at.x + down.x, at.y + down.y, at.z + down.z, u0, v1};
  g_corner += 4;
}
static void draw_quads(int from) {
  if (g_corner == from) return;
  sceGxmSetVertexStream(g_ctx, 0, g_corners[g_ring]);
  draw(g_quads + from / 4 * 6, (g_corner - from) / 4 * 6);
}

static void draw_cells(const Eye* e, int cull) {
  const struct { float lo[3], hi[3]; unsigned first, n; }* cell = g_cpu.cells;
  const uint16_t* index = data("hall.idx");
  const int n = (int)part("hall.cells")->a;
  for (int i = 0; i < n;) {  // neighbours that are both seen go together
    if (cull && !box_seen(e, cell[i].lo, cell[i].hi)) { ++i; continue; }
    int last = i;
    while (last + 1 < n && (!cull || box_seen(e, cell[last + 1].lo, cell[last + 1].hi))) ++last;
    draw(index + cell[i].first, (int)(cell[last].first + cell[last].n - cell[i].first));
    i = last + 1;
  }
}

static void draw_still(const char* name, const M4* to, const SceGxmTexture* tex) {
  char part_name[16];
#define OF(what) (snprintf(part_name, sizeof part_name, "%s." what, name), part_name)
  const uint16_t* index = data(OF("idx"));
  const int n = (int)part(OF("idx"))->a;
  sceGxmSetVertexStream(g_ctx, 0, data(OF("pos")));
  with(V_STILL, F_SOLID, to);
  sceGxmSetFragmentTexture(g_ctx, 0, tex);
  sceGxmSetVertexStream(g_ctx, 1, data(OF("uv")));
  depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 1);
  draw(index, n);
  with(V_STILL_COLOR, F_COLOR_LIGHT, to);
  sceGxmSetVertexStream(g_ctx, 1, data(OF("light")));
  depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 0);
  draw(index, n);
}

static void draw_world(const Setting* s, const Eye* e, const uint8_t seen[PEOPLE]) {
  const int size = s->flags & HALVED ? 0 : 1;
  M4 to;
  sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_CCW);
  // The hall.
  to = placed(0, 0, 0, (float)part("hall.pos")->b / 10);
  to = times(&to, &e->to);
  sceGxmSetVertexStream(g_ctx, 0, data("hall.pos"));
  depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 1);
  with(V_STILL, F_SOLID, &to);
  if (s->flags & FLAT) {
    sceGxmSetFragmentTexture(g_ctx, 0, &g_flat[size]);
    sceGxmSetVertexStream(g_ctx, 1, data("hall.luv"));
    draw_cells(e, s->flags & CULL);
  } else {
    sceGxmSetFragmentTexture(g_ctx, 0, &g_atlas[size]);
    sceGxmSetVertexStream(g_ctx, 1, data("hall.uv"));
    draw_cells(e, s->flags & CULL);
    with(V_STILL, F_LIGHT, &to);
    depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 0);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_light[size]);
    sceGxmSetVertexStream(g_ctx, 1, data("hall.luv"));
    draw_cells(e, s->flags & CULL);
  }
  // The cabinets, near or far (HallCabinet.cs: from 6 m), and what is on their screens and boards.
  if (s->flags & CABS) {
    for (int i = 0; i < CABINETS; ++i) {
      const float x = -3.9f + 2.6f * (float)i, z = 5.15f;
      const float dx = e->at.x - x, dy = e->at.y - 1, dz = e->at.z - z;
      if (!box_seen(e, (float[3]){x - 0.81f, 0, z - 0.15f}, (float[3]){x + 0.81f, 2.31f, z + 0.83f})) continue;
      const char* shape = s->flags & LOW_CABS || dx * dx + dy * dy + dz * dz > 36 ? "far" : "near";
      char pos[16];
      snprintf(pos, sizeof pos, "%s.pos", shape);
      to = placed(x, 0, z, (float)part(pos)->b / 10);
      to = times(&to, &e->to);
      draw_still(shape, &to, &g_cab[size]);
    }
    with(V_QUAD, F_SOLID, &e->to);
    depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 1);
    for (int i = 0; i < CABINETS; ++i) {  // CabinetScreen.asset's four corners
      const int from = g_corner;
      quad((V3){-3.9f + 2.6f * (float)i - 0.354f, 1.539f, 5.15f + 0.54f}, (V3){0.708f, 0, 0}, (V3){0, -0.398f, 0}, 0, 0, 1, 1);
      sceGxmSetFragmentTexture(g_ctx, 0, &g_screen[i & 1].tex);
      draw_quads(from);
    }
    const int from = g_corner;
    for (int i = 0; i < CABINETS; ++i)  // the boards, with the sign out of the hall's pictures
      quad((V3){-3.9f + 2.6f * (float)i - 0.8f, 2.82f, 5.25f}, (V3){1.6f, 0, 0}, (V3){0, -0.4f, 0}, 280 / 2048.0f, 1400 / 2048.0f, 1304 / 2048.0f, 1656 / 2048.0f);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_atlas[size]);
    draw_quads(from);
  }
  // Shadows under the people.
  if (s->flags & THINGS && s->people) {
    const int from = g_corner;
    for (int i = 0; i < s->people; ++i)
      if (seen[i]) quad((V3){g_people[i].x - 0.43f, 0.012f, g_people[i].z + 0.43f}, (V3){0.86f, 0, 0}, (V3){0, 0, -0.86f}, 1.5f / 256, 1.5f / 256, 62.5f / 256, 62.5f / 256);
    with(V_QUAD, F_TINT, &e->to);
    tint(0, 0, 0, 0.5f);
    depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 0);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_blob);
    draw_quads(from);
  }
  // The people: their picture, the hair with soft edges instead of cut ones, then the light on both.
  const uint16_t* index = data("man.idx");
  for (int pass = 0; pass < (s->flags & LIT ? 3 : 2) && s->people; ++pass) {
    with(pass == 2 ? V_PERSON_COLOR : V_PERSON, pass == 2 ? F_COLOR_LIGHT : pass ? F_ALPHA : F_SOLID, &e->to);
    depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, pass != 2);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_skin_tex);
    sceGxmSetVertexStream(g_ctx, 1, data("man.uv"));
    if (pass == 1) sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_NONE);
    for (int i = 0; i < s->people; ++i) {
      if (!seen[i]) continue;
      sceGxmSetVertexStream(g_ctx, 0, g_skins[g_ring] + i * g_man.corners);
      draw(pass == 1 ? index + g_man.body : index, pass == 0 ? g_man.body : pass == 1 ? g_man.hair : g_man.body + g_man.hair);
    }
  }
  sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_NONE);
  depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL, 0);
  // The lamps' haze: plates that hang where they are, or turn to the eye.
  if (s->flags & HAZE) {
    const float(*at)[5] = g_cpu.haze_at;
    const uint16_t(*uv)[2] = g_cpu.haze_uv;
    const struct { float color[4]; unsigned first, n; }* run = g_cpu.haze_runs;
    with(V_QUAD, F_GLOW, &e->to);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_glow);
    for (unsigned r = 0; r < part("haze.runs")->a; ++r) {
      const int from = g_corner;
      for (unsigned q = run[r].first; q < run[r].first + run[r].n; ++q) {
        Corner* c = g_corners[g_ring] + g_corner;
        for (int k = 0; k < 4; ++k) {
          const float *p = at[q * 4 + k], ax = p[3], ay = p[4];
          c[k] = (Corner){p[0] + e->right.x * ax + e->up.x * ay - e->ahead.x * 0.2f, p[1] + e->right.y * ax + e->up.y * ay - e->ahead.y * 0.2f,
                          p[2] + e->right.z * ax + e->up.z * ay - e->ahead.z * 0.2f, uv[q * 4 + k][0] / 65535.0f, uv[q * 4 + k][1] / 65535.0f};
        }
        g_corner += 4;
      }
      tint(run[r].color[0], run[r].color[1], run[r].color[2], 1);
      draw_quads(from);
    }
  }
  // Ten nameplates at most (HallPeople.cs), as pictures of their own would be: one draw each.
  if (s->flags & THINGS && s->people) {
    with(V_QUAD, F_TINT, &e->to);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_atlas[size]);
    for (int i = 0, plates = 0; i < s->people && plates < 10; ++i) {
      if (!seen[i]) continue;
      const int from = g_corner;
      ++plates;
      const V3 r = {e->right.x * 0.86f, e->right.y * 0.86f, e->right.z * 0.86f}, d = {e->up.x * -0.215f, e->up.y * -0.215f, e->up.z * -0.215f};
      quad((V3){g_people[i].x - r.x / 2, 1.97f, g_people[i].z - r.z / 2}, r, d, 1064 / 2048.0f, 1672 / 2048.0f, 1576 / 2048.0f, 1800 / 2048.0f);
      tint(1, 1, 1, 0.9f);
      draw_quads(from);
    }
  }
}

// Stands in for a play: as many pixels as the game's play screen draws (3.3 screens), at the size of this one.
static void draw_play(int which) {
  const M4 flat = {{2.0f / SCREEN_W, 0, 0, 0, 0, -2.0f / SCREEN_H, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1}};
  must(sceGxmBeginScene(g_ctx, 0, g_target_screen, NULL, NULL, NULL, &g_screen[which].surface, &g_depth), "screen");
  const int ms = g_ms;
  g_ms = 0;
  sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_NONE);
  depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 0);
  with(V_QUAD, F_TINT, &flat);
  sceGxmSetFragmentTexture(g_ctx, 0, &g_atlas[0]);
  tint(1, 1, 1, 1);
  const int from = g_corner;
  for (int i = 0; i < 3; ++i)
    quad((V3){0, i * 40.0f, 0}, (V3){SCREEN_W, 0, 0}, (V3){0, SCREEN_H - i * 40.0f, 0}, 8 / 2048.0f, 536 / 2048.0f, 1032 / 2048.0f, 984 / 2048.0f);
  for (int i = 0; i < 60; ++i)
    quad((V3){(float)(i % 20) * 24, (float)(60 + i / 20 * 60), 0}, (V3){32, 0, 0}, (V3){0, 32, 0}, 8 / 2048.0f, 1000 / 2048.0f, 392 / 2048.0f, 1384 / 2048.0f);
  draw_quads(from);
  g_ms = ms;
}

static SceGxmNotification notify(int which) {
  static unsigned value[8];
  return (SceGxmNotification){sceGxmGetNotificationRegion() + which, ++value[which]};
}

typedef struct { unsigned pose, submit, corners, gpu; } Cost;

static Cost frame(const Setting* s, float seconds, SceGxmNotification left[BUFFERS]) {
  Cost cost = {0};
  const int serial = !(s->flags & FREE), after = 2 + g_ring;
  if (serial) sceGxmDisplayQueueFinish();
  else if (left[g_ring].address) sceGxmNotificationWait(&left[g_ring]);
  uint64_t t = now();
  const Eye e = eye_of(VIEWS[s->view].x, VIEWS[s->view].z, VIEWS[s->view].yaw * (float)M_PI / 180);
  uint8_t seen[PEOPLE];
  g_draws = g_triangles = g_corner = g_seen = 0;
  for (int i = 0; i < s->people; ++i) {
    const Person* p = &g_people[i];
    seen[i] = (uint8_t)box_seen(&e, (float[3]){p->x - 0.5f, 0, p->z - 0.5f}, (float[3]){p->x + 0.5f, 1.8f, p->z + 0.5f});
    if (!seen[i]) continue;
    Bone bones[BONES];
    pose(p, seconds, bones);
    skin(bones, g_skins[g_ring] + i * g_man.corners);
    ++g_seen;
  }
  uint64_t u = now(), given = 0;
  cost.pose = (unsigned)(u - t);
  t = u;
  g_ms = s->flags & MS ? 1 : 0;
  for (int i = 0; i < s->screens; ++i) {
    draw_play(i);
    if (!given) given = now();
    must(sceGxmEndScene(g_ctx, NULL, NULL), "end");
  }
  SceGxmSyncObject* sync = g_buffer[g_back].sync;
  if (s->flags & SMALL) {
    must(sceGxmBeginScene(g_ctx, 0, g_target_small, NULL, NULL, NULL, &g_small.surface, &g_depth), "small");
    draw_world(s, &e, seen);
    if (!given) given = now();
    must(sceGxmEndScene(g_ctx, NULL, NULL), "end");
  }
  must(sceGxmColorSurfaceInit(&g_buffer[g_back].surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                              g_ms ? SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE : SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, W, H, W,
                              g_buffer[g_back].at), "surface");
  must(sceGxmBeginScene(g_ctx, 0, g_ms ? g_target_ms : g_target, NULL, NULL, sync, &g_buffer[g_back].surface, g_ms ? &g_depth_ms : &g_depth), "scene");
  if (s->flags & SMALL) {
    const M4 same = placed(0, 0, 0, 1);
    const int from = g_corner;
    sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_NONE);
    depth(SCE_GXM_DEPTH_FUNC_ALWAYS, 0);
    with(V_QUAD, F_SOLID, &same);
    sceGxmSetFragmentTexture(g_ctx, 0, &g_small.tex);
    quad((V3){-1, 1, 0}, (V3){2, 0, 0}, (V3){0, -2, 0}, 0, 0, 1, 1);
    draw_quads(from);
  } else draw_world(s, &e, seen);
  const SceGxmNotification corners = notify(1), done = notify(after);
  u = now();
  cost.submit = (unsigned)(u - t);
  if (!given) given = u;
  must(sceGxmEndScene(g_ctx, &corners, &done), "end");
  if (serial) {
    sceGxmNotificationWait(&corners);
    cost.corners = (unsigned)(now() - given);
    sceGxmNotificationWait(&done);
    cost.gpu = (unsigned)(now() - given);
  }
  left[g_ring] = done;
  sceGxmPadHeartbeat(&g_buffer[g_back].surface, sync);
  void* shown = g_buffer[g_back].at;
  const int front = (g_back + BUFFERS - 1) % BUFFERS;
  must(sceGxmDisplayQueueAddEntry(g_buffer[front].sync, sync, &shown), "queue");
  g_back = (g_back + 1) % BUFFERS;
  g_ring = (g_ring + 1) % BUFFERS;
  return cost;
}

// ---------------------------------------------------------------- the settings, one after the other

static const Setting SETTINGS[] = {
    {"hall, door", DOOR, 0, CULL, 0},
    {"hall, front", FRONT, 0, CULL, 0},
    {"hall, corner", CORNER, 0, CULL, 0},
    {"hall uncut, front", FRONT, 0, 0, 0},
    {"hall in one layer, door", DOOR, 0, CULL | FLAT, 0},
    {"+ cabinets, door", DOOR, 0, CULL | CABS, 0},
    {"+ cabinets, front", FRONT, 0, CULL | CABS, 0},
    {"+ cabinets fine, at a drum", DRUM, 0, CULL | CABS, 0},
    {"+ cabinets far shape, at a drum", DRUM, 0, CULL | CABS | LOW_CABS, 0},
    {"+ haze, door", DOOR, 0, CULL | CABS | HAZE, 0},
    {"+ 4 people, corner", CORNER, 4, ALL, 0},
    {"+ 8 people, corner", CORNER, 8, ALL, 0},
    {"+ 16 people, corner", CORNER, 16, ALL, 0},
    {"+ 30 people, corner", CORNER, 30, ALL, 0},
    {"+ 30 people, door", DOOR, 30, ALL, 0},
    {"+ 30 people unlit, corner", CORNER, 30, ALL & ~LIT, 0},
    {"8 people, 1 screen, front", FRONT, 8, ALL, 1},
    {"8 people, 2 screens, front", FRONT, 8, ALL, 2},
    {"16 people, halved pictures, corner", CORNER, 16, ALL | HALVED, 0},
    {"16 people, four samples, corner", CORNER, 16, ALL | MS, 0},
    {"16 people, 720x408, corner", CORNER, 16, ALL | SMALL, 0},
    {"lean: 8 people, 1 screen, front", FRONT, 8, ALL | FLAT | HALVED | LOW_CABS, 1},
    {"lean: 16 people, 1 screen, corner", CORNER, 16, ALL | FLAT | HALVED | LOW_CABS, 1},
    {"lean, at the refresh: 8 people, front", FRONT, 8, ALL | FLAT | HALVED | LOW_CABS | FREE, 1},
    {"at the refresh: 8 people, front", FRONT, 8, ALL | FREE, 1},
    {"at the refresh: 16 people, corner", CORNER, 16, ALL | FREE, 1},
    {"at the refresh: 30 people, door", DOOR, 30, ALL | FREE, 2},
    {"444/222/222/166: 30 people, 2 screens, corner", CORNER, 30, ALL | FAST, 2},
};

static int by_size(const void* a, const void* b) { return (*(const unsigned*)a > *(const unsigned*)b) - (*(const unsigned*)a < *(const unsigned*)b); }

static void clocks(int fast) {
  scePowerSetArmClockFrequency(fast ? 444 : 333);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(fast ? 222 : 111);
  scePowerSetGpuXbarClockFrequency(fast ? 166 : 111);
}

static void stop_if_asked(void) {
  SceCtrlData pad;
  if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && pad.buttons & SCE_CTRL_START) quit(0);
}

static void run(const Setting* s, int number) {
#ifdef SPIKE_PICTURES
  enum { SKIP = 2, FRAMES = 20, FREE_FRAMES = 60 };  // the emulator's times mean nothing
#else
  enum { SKIP = 6, FRAMES = 60, FREE_FRAMES = 240 };
#endif
  static unsigned of[4][FRAMES];
  SceGxmNotification left[BUFFERS] = {0};
  float seconds = 0;
  clocks(s->flags & FAST);
  sceGxmFinish(g_ctx);
  sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
  if (s->flags & FAST) say("clocks %d/%d/%d/%d", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
  if (s->flags & FREE) {
    unsigned n = 0, late = 0, longest = 0;
    uint64_t busy = 0, begun = 0, last = 0;
    while (n < FREE_FRAMES + SKIP) {
      const Cost c = frame(s, seconds, left);
      const uint64_t t = now();
      if (n == SKIP) begun = t, busy = 0;
      else if (n > SKIP) {
        const unsigned took = (unsigned)(t - last);
        late += took > 25000;
        if (took > longest) longest = took;
      }
      busy += c.pose + c.submit;
      last = t;
      seconds += 1 / 60.0f;
      ++n;
    }
    sceGxmFinish(g_ctx);
    const unsigned frames = n - SKIP - 1;
    say("%2d %-44s | %.1f fps, %u of %u frames late, longest %u us | CPU %u us | %d people seen, %d draws, %d triangles", number, s->name,
        1e6 * frames / (double)(last - begun), late, frames, longest, (unsigned)(busy / frames), g_seen, g_draws, g_triangles);
  } else {
    for (int i = -SKIP; i < FRAMES; ++i) {
      const Cost c = frame(s, seconds, left);
      seconds += 1 / 30.0f;
      if (i < 0) continue;
      of[0][i] = c.pose; of[1][i] = c.submit; of[2][i] = c.corners; of[3][i] = c.gpu;
    }
    for (int k = 0; k < 4; ++k) qsort(of[k], FRAMES, sizeof(unsigned), by_size);
#define MOST(k) of[k][FRAMES / 2], of[k][FRAMES * 19 / 20]
    say("%2d %-44s | us, half of the frames under and one of twenty over: people %u %u, submit %u %u, GPU's corners %u %u, GPU %u %u | %d people seen, %d draws, %d triangles",
        number, s->name, MOST(0), MOST(1), MOST(2), MOST(3), g_seen, g_draws, g_triangles);
  }
  // Read by the script that takes pictures of the emulator's window; it means nothing on the console.
  sceClibPrintf("SPIKE_SHOT %02d\n", number);
#ifdef SPIKE_PICTURES
  sceKernelDelayThread(1800000);
#endif
  stop_if_asked();
}

static void say_resident(void) {
  static const char* const K[] = {"hall.pos", "hall.uv", "hall.luv", "hall.idx", "near.pos", "near.uv", "near.light", "near.idx", "far.pos", "far.uv", "far.light", "far.idx",
                                  "haze.at", "haze.uv", "haze.tex", "man.uv", "man.idx", "man.tex"};
  unsigned still = 0;
  for (unsigned i = 0; i < sizeof K / sizeof *K; ++i) still += part(K[i])->bytes;
  const unsigned full = part("hall.atlas2")->bytes + part("hall.light2")->bytes + part("cab.tex2")->bytes;
  const unsigned halved = part("hall.atlas1")->bytes + part("hall.light1")->bytes + part("cab.tex1")->bytes;
  say("what stays, KB: shapes and small pictures %u; the hall's and cabinets' pictures %u whole, %u halved; skins of %d people, %d times: %u; a screen %u; depth %u, of four samples %u",
      still / 1024, full / 1024, halved / 1024, PEOPLE, BUFFERS, (unsigned)(BUFFERS * PEOPLE * g_man.corners) * 16 / 1024, SCREEN_W * SCREEN_H * 4 / 1024, W * H * 2 / 1024, W * H * 8 / 1024);
}

static void time_one_person(void) {
  enum { TIMES = 200 };
  Bone bones[BONES];
  uint64_t t = now();
  for (int i = 0; i < TIMES; ++i) pose(&g_people[0], (float)i / 30, bones);
  const unsigned posed = (unsigned)(now() - t);
  t = now();
  for (int i = 0; i < TIMES; ++i) skin(bones, g_skins[0]);
  say("one person of %d corners: %u us for the bones, %u us for the corners with their light", g_man.corners, posed / TIMES, (unsigned)(now() - t) / TIMES);
}

int main(void) {
  sceIoMkdir("ux0:data", 0777);
  sceIoMkdir(FOLDER, 0777);
  sceIoRemove(FOLDER "/log.txt");
  clocks(0);
  say("world spike 1, clocks %d/%d/%d/%d", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
  say_memory("at the start");
  gpu_init();
  say_memory("with the display and all targets");
  read_pack();
  people_init();
  for (int i = 0; i < 2; ++i) {
    char name[16];
#define PICTURE(to, what, beyond) snprintf(name, sizeof name, what "%d", i + 1), to[i] = packed(name, SCE_GXM_TEXTURE_FORMAT_UBC1_1BGR, SCE_GXM_TEXTURE_ADDR_CLAMP)
    PICTURE(g_atlas, "hall.atlas", CLAMP);
    PICTURE(g_light, "hall.light", CLAMP);
    PICTURE(g_flat, "hall.flat", CLAMP);
    PICTURE(g_cab, "cab.tex", CLAMP);
  }
  g_glow = packed("haze.tex", SCE_GXM_TEXTURE_FORMAT_U8_RRRR, SCE_GXM_TEXTURE_ADDR_CLAMP);
  g_blob = packed("haze.tex", SCE_GXM_TEXTURE_FORMAT_U8_R111, SCE_GXM_TEXTURE_ADDR_CLAMP);
  g_skin_tex = packed("man.tex", SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_ADDR_REPEAT);
  for (int i = 0; i < BUFFERS; ++i) g_corners[i] = take(MAIN, CORNERS * sizeof(Corner), "corners");
  g_cpu.cells = copied("hall.cells");
  g_cpu.haze_at = copied("haze.at");
  g_cpu.haze_uv = copied("haze.uv");
  g_cpu.haze_runs = copied("haze.runs");
  g_quads = take(MAIN, CORNERS / 4 * 6 * 2, "quads");
  for (int i = 0; i < CORNERS / 4; ++i) {
    static const uint8_t k[6] = {0, 1, 2, 0, 2, 3};
    for (int c = 0; c < 6; ++c) g_quads[i * 6 + c] = (uint16_t)(i * 4 + k[c]);
  }
  say_memory("with all of the hall");
  say_resident();
  time_one_person();
  for (unsigned i = 0; i < sizeof SETTINGS / sizeof *SETTINGS; ++i) run(&SETTINGS[i], (int)i + 1);
  clocks(0);
  sceGxmFinish(g_ctx);
  sceGxmDisplayQueueFinish();
  quit(0);
}
