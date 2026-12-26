// GXM, vita2d and the console's kernel as far as gfx_vita2d.c uses them, on the CPU: a scene is drawn from the very
// corners, indices, programs and textures that are handed over. For tests that include gfx_vita2d.c. What the
// console's GPU may do either way is a switch; its many samples a pixel, its tiles and its fonts are not here.
#ifndef FAKE_GXM_H
#define FAKE_GXM_H

#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#include <vita2d.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H

static int gxm_rounds;         // a triangle's depth comes out up to 1 / 2^24 off, by where its corners are
static int gxm_equal_fails;    // what is at the very depth that is there already does not show
static int gxm_equal;          // how many pixels of the display's scene were tested so
static float gxm_picture[960 * 544][3];  // that scene, as light

typedef struct { uint64_t at; uint16_t w, h; uint8_t opaque, gamma, linear; } FakeTexture;
typedef struct { uint64_t at; int w, h, stride, gamma, off; } FakeSurface;
_Static_assert(sizeof(FakeTexture) == sizeof(SceGxmTexture) && sizeof(FakeSurface) <= sizeof(SceGxmColorSurface), "they are put in their place");
#define FAKE_TEX(t) ((FakeTexture*)(t))
#define FAKE_SURFACE(s) ((FakeSurface*)(s))

typedef struct { const void* shader; int blends; SceGxmBlendInfo mix; } FakeProgram;
struct SceGxmProgram { char is; };
const SceGxmProgram color_v_gxp_start, texture_v_gxp_start, color_f_gxp_start, texture_f_gxp_start, texture_tint_f_gxp_start, clear_f_gxp_start;
static FakeProgram fake_vertex_color, fake_vertex_texture, fake_plain = {.shader = &texture_f_gxp_start};
SceGxmVertexProgram *_vita2d_colorVertexProgram = (void*)&fake_vertex_color, *_vita2d_textureVertexProgram = (void*)&fake_vertex_texture;
SceGxmFragmentProgram* _vita2d_textureFragmentProgram = (void*)&fake_plain;
static const int fake_param[2];
const SceGxmProgramParameter *_vita2d_colorWvpParam = (const void*)&fake_param[0], *_vita2d_textureWvpParam = (const void*)&fake_param[0];
const SceGxmProgramParameter *_vita2d_textureTintColorParam = (const void*)&fake_param[1], *_vita2d_clearClearColorParam = (const void*)&fake_param[1];

static uint32_t fake_context[64], fake_notes[512];
static struct {
  float wvp[16], color[4];
  const void* vertex;
  const FakeProgram* fragment;
  FakeTexture tex;
  const char* stream;
  int func, write, shade;
  int open, is_display;
  FakeSurface to;
  float *px, *z;
  uint32_t* buffers[3];
  int back;
} fake = {.func = (int)SCE_GXM_DEPTH_FUNC_LESS_EQUAL, .write = 1, .shade = 1};

static float fake_light(uint32_t v) {
  static float of[256];
  if (of[255] == 0)
    for (int i = 0; i < 256; ++i) of[i] = i <= 10 ? (float)i / 255.0f / 12.92f : powf(((float)i / 255.0f + 0.055f) / 1.055f, 2.4f);
  return of[v & 255];
}
static uint32_t fake_byte(float v) { return (uint32_t)(fminf(1, fmaxf(0, v)) * 255 + 0.5f); }
static uint32_t fake_value(float l) { return fake_byte(l <= 0.0031308f ? l * 12.92f : 1.055f * powf(l, 1 / 2.4f) - 0.055f); }

int sceGxmTextureInitLinear(SceGxmTexture* t, const void* data, SceGxmTextureFormat f, unsigned w, unsigned h, unsigned mips) {
  (void)mips;
  *FAKE_TEX(t) = (FakeTexture){(uint64_t)(uintptr_t)data, (uint16_t)w, (uint16_t)h, f == SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR, 0, 0};
  return 0;
}
int sceGxmTextureSetFormat(SceGxmTexture* t, SceGxmTextureFormat f) { FAKE_TEX(t)->opaque = f == SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1BGR; return 0; }
int sceGxmTextureSetGammaMode(SceGxmTexture* t, SceGxmTextureGammaMode g) { FAKE_TEX(t)->gamma = g != SCE_GXM_TEXTURE_GAMMA_NONE; return 0; }
int sceGxmTextureSetMinFilter(SceGxmTexture* t, SceGxmTextureFilter f) { FAKE_TEX(t)->linear = f == SCE_GXM_TEXTURE_FILTER_LINEAR; return 0; }
int sceGxmTextureSetMagFilter(SceGxmTexture* t, SceGxmTextureFilter f) { return sceGxmTextureSetMinFilter(t, f); }
int sceGxmTextureSetUAddrMode(SceGxmTexture* t, SceGxmTextureAddrMode m) { (void)t; (void)m; return 0; }
int sceGxmTextureSetVAddrMode(SceGxmTexture* t, SceGxmTextureAddrMode m) { (void)t; (void)m; return 0; }

int sceGxmColorSurfaceInit(SceGxmColorSurface* s, SceGxmColorFormat f, SceGxmColorSurfaceType type, SceGxmColorSurfaceScaleMode scale,
                           SceGxmOutputRegisterSize size, unsigned w, unsigned h, unsigned stride, void* data) {
  (void)f; (void)type; (void)scale; (void)size;
  *FAKE_SURFACE(s) = (FakeSurface){(uint64_t)(uintptr_t)data, (int)w, (int)h, (int)stride, 0, 0};
  return 0;
}
int sceGxmColorSurfaceInitDisabled(SceGxmColorSurface* s) { *FAKE_SURFACE(s) = (FakeSurface){.off = 1}; return 0; }
int sceGxmColorSurfaceSetGammaMode(SceGxmColorSurface* s, SceGxmColorSurfaceGammaMode g) { FAKE_SURFACE(s)->gamma = g != SCE_GXM_COLOR_SURFACE_GAMMA_NONE; return 0; }
void* sceGxmColorSurfaceGetData(const SceGxmColorSurface* s) { return (void*)(uintptr_t)((const FakeSurface*)s)->at; }
int sceGxmDepthStencilSurfaceInit(SceGxmDepthStencilSurface* s, SceGxmDepthStencilFormat f, SceGxmDepthStencilSurfaceType t, unsigned stride, void* d, void* e) {
  (void)s; (void)f; (void)t; (void)stride; (void)d; (void)e;
  return 0;
}
int sceGxmDepthStencilSurfaceInitDisabled(SceGxmDepthStencilSurface* s) { (void)s; return 0; }
int sceGxmCreateRenderTarget(const SceGxmRenderTargetParams* p, SceGxmRenderTarget** rt) { (void)p; *rt = (void*)fake_context; return 0; }
int sceGxmDestroyRenderTarget(SceGxmRenderTarget* rt) { (void)rt; return 0; }

int __wrap_sceGxmBeginScene(SceGxmContext* c, unsigned flags, const SceGxmRenderTarget* rt, const SceGxmValidRegion* region, SceGxmSyncObject* vs,
                            SceGxmSyncObject* fs, const SceGxmColorSurface* color, const SceGxmDepthStencilSurface* depth);
int sceGxmBeginScene(SceGxmContext* c, unsigned flags, const SceGxmRenderTarget* rt, const SceGxmValidRegion* region, SceGxmSyncObject* vs,
                     SceGxmSyncObject* fs, const SceGxmColorSurface* color, const SceGxmDepthStencilSurface* depth) {
  return __wrap_sceGxmBeginScene(c, flags, rt, region, vs, fs, color, depth);
}
int __real_sceGxmBeginScene(SceGxmContext* c, unsigned flags, const SceGxmRenderTarget* rt, const SceGxmValidRegion* region, SceGxmSyncObject* vs,
                            SceGxmSyncObject* fs, const SceGxmColorSurface* color, const SceGxmDepthStencilSurface* depth) {
  (void)c; (void)flags; (void)rt; (void)region; (void)vs; (void)fs; (void)depth;
  if (fake.open) { printf("a scene is begun in another\n"); exit(1); }
  fake.open = 1;
  fake.to = *(const FakeSurface*)color;
  fake.is_display = fake.to.w == 960 && fake.to.h == 544;
  if (fake.to.off) return 0;
  if (fake.is_display) gxm_equal = 0;
  const int n = fake.to.w * fake.to.h;
  fake.px = realloc(fake.px, (size_t)n * 4 * sizeof *fake.px);
  fake.z = realloc(fake.z, (size_t)n * sizeof *fake.z);
  for (int i = 0; i < n; ++i) {
    const uint32_t was = ((const uint32_t*)(uintptr_t)fake.to.at)[i / fake.to.w * fake.to.stride + i % fake.to.w];
    for (int k = 0; k < 4; ++k) fake.px[4 * i + k] = k < 3 && fake.to.gamma ? fake_light(was >> 8 * k) : (float)(was >> 8 * k & 255) / 255.0f;
    fake.z[i] = 1;
  }
  return 0;
}
int sceGxmEndScene(SceGxmContext* c, const SceGxmNotification* v, const SceGxmNotification* f) {
  (void)c; (void)v;
  if (!fake.open) { printf("no scene to end\n"); exit(1); }
  fake.open = 0;
  const int n = fake.to.off ? 0 : fake.to.w * fake.to.h;
  for (int i = 0; i < n; ++i) {
    const float* p = fake.px + 4 * i;
    uint32_t out = fake_byte(p[3]) << 24;
    for (int k = 0; k < 3; ++k) out |= (fake.to.gamma ? fake_value(p[k]) : fake_byte(p[k])) << 8 * k;
    ((uint32_t*)(uintptr_t)fake.to.at)[i / fake.to.w * fake.to.stride + i % fake.to.w] = out;
    if (fake.is_display) memcpy(gxm_picture[i], p, sizeof gxm_picture[i]);
  }
  if (f && f->address) *f->address = f->value;
  return 0;
}
volatile unsigned int* sceGxmGetNotificationRegion(void) { return fake_notes; }
int sceGxmNotificationWait(const SceGxmNotification* n) { (void)n; return 0; }
int sceGxmMapMemory(void* base, unsigned size, SceGxmMemoryAttribFlags a) { (void)base; (void)size; (void)a; return 0; }
int sceGxmUnmapMemory(void* base) { (void)base; return 0; }

int sceGxmReserveVertexDefaultUniformBuffer(SceGxmContext* c, void** b) { (void)c; *b = fake_context; return 0; }
int sceGxmReserveFragmentDefaultUniformBuffer(SceGxmContext* c, void** b) { (void)c; *b = fake_context; return 0; }
int sceGxmSetUniformDataF(void* b, const SceGxmProgramParameter* p, unsigned offset, unsigned n, const float* data) {
  (void)b; (void)offset;
  memcpy((const void*)p == &fake_param[0] ? fake.wvp : fake.color, data, n * sizeof *data);
  return 0;
}
void sceGxmSetVertexProgram(SceGxmContext* c, const SceGxmVertexProgram* p) { (void)c; fake.vertex = p; }
void sceGxmSetFragmentProgram(SceGxmContext* c, const SceGxmFragmentProgram* p) { (void)c; fake.fragment = (const void*)p; }
int sceGxmSetFragmentTexture(SceGxmContext* c, unsigned i, const SceGxmTexture* t) { (void)c; (void)i; fake.tex = *(const FakeTexture*)t; return 0; }
int sceGxmSetVertexStream(SceGxmContext* c, unsigned i, const void* data) { (void)c; (void)i; fake.stream = data; return 0; }
void sceGxmSetFrontDepthFunc(SceGxmContext* c, SceGxmDepthFunc f) { (void)c; fake.func = (int)f; }
void sceGxmSetFrontDepthWriteEnable(SceGxmContext* c, SceGxmDepthWriteMode m) { (void)c; fake.write = m == SCE_GXM_DEPTH_WRITE_ENABLED; }
void sceGxmSetFrontFragmentProgramEnable(SceGxmContext* c, SceGxmFragmentProgramMode m) { (void)c; fake.shade = m == SCE_GXM_FRAGMENT_PROGRAM_ENABLED; }
int sceGxmShaderPatcherRegisterProgram(SceGxmShaderPatcher* s, const SceGxmProgram* p, SceGxmShaderPatcherId* id) { (void)s; *id = (void*)p; return 0; }
int sceGxmShaderPatcherUnregisterProgram(SceGxmShaderPatcher* s, SceGxmShaderPatcherId id) { (void)s; (void)id; return 0; }
int sceGxmShaderPatcherCreateFragmentProgram(SceGxmShaderPatcher* s, SceGxmShaderPatcherId id, SceGxmOutputRegisterFormat f, SceGxmMultisampleMode ms,
                                             const SceGxmBlendInfo* blend, const SceGxmProgram* vertex, SceGxmFragmentProgram** out) {
  (void)s; (void)f; (void)ms; (void)vertex;
  FakeProgram* p = calloc(1, sizeof *p);
  p->shader = id;
  if (blend) p->blends = 1, p->mix = *blend;
  *out = (void*)p;
  return 0;
}
int sceGxmShaderPatcherReleaseFragmentProgram(SceGxmShaderPatcher* s, SceGxmFragmentProgram* p) { (void)s; free(p); return 0; }

static float fake_factor(int f, float alpha, float there) {
  if (f == SCE_GXM_BLEND_FACTOR_SRC_ALPHA) return alpha;
  if (f == SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA) return 1 - alpha;
  if (f == SCE_GXM_BLEND_FACTOR_DST_ALPHA) return there;
  if (f == SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA) return 1 - there;
  if (f > SCE_GXM_BLEND_FACTOR_ONE) { printf("a blend factor that is not here: %d\n", f); exit(1); }
  return f == SCE_GXM_BLEND_FACTOR_ONE;
}
static float fake_mix(int func, float s, float sf, float d, float df) {
  if (func == SCE_GXM_BLEND_FUNC_MAX) return fmaxf(s, d);
  if (func == SCE_GXM_BLEND_FUNC_MIN) return fminf(s, d);
  return func == SCE_GXM_BLEND_FUNC_NONE ? s : s * sf + d * df;
}

static void fake_sample(float u, float v, float out[4]) {
  const FakeTexture* t = &fake.tex;
  const uint32_t* px = (const uint32_t*)(uintptr_t)t->at;
  u = u * t->w - 0.5f;
  v = v * t->h - 0.5f;
  if (!t->linear) u = floorf(u + 0.5f), v = floorf(v + 0.5f);
  const int left = (int)floorf(u), top = (int)floorf(v);
  memset(out, 0, 4 * sizeof *out);
  for (int k = 0; k < 4; ++k) {
    const float share = (k & 1 ? u - (float)left : 1 - u + (float)left) * (k >> 1 ? v - (float)top : 1 - v + (float)top);
    if (share <= 0) continue;
    int x = left + (k & 1), y = top + (k >> 1);
    x = x < 0 ? 0 : x >= t->w ? t->w - 1 : x;
    y = y < 0 ? 0 : y >= t->h ? t->h - 1 : y;
    const uint32_t c = px[y * ((t->w + 7) & ~7) + x];
    for (int i = 0; i < 3; ++i) out[i] += share * (t->gamma ? fake_light(c >> 8 * i) : (float)(c >> 8 * i & 255) / 255.0f);
    out[3] += share * (t->opaque ? 1.0f : (float)(c >> 24) / 255.0f);
  }
}

static void fake_triangle(const vita2d_texture_vertex* a, const vita2d_texture_vertex* b, const vita2d_texture_vertex* c) {
  const vita2d_texture_vertex* q[3] = {a, b, c};
  int64_t x[3], y[3];  // in 1/256 of a pixel
  float z[3], off = 0;
  uint32_t mark = 2166136261u;
  for (int k = 0; k < 3; ++k) {
    x[k] = (int64_t)floorf((fake.wvp[0] * q[k]->x + fake.wvp[12] + 1) * 0.5f * (float)fake.to.w * 256 + 0.5f);
    y[k] = (int64_t)floorf((1 - fake.wvp[5] * q[k]->y - fake.wvp[13]) * 0.5f * (float)fake.to.h * 256 + 0.5f);
    z[k] = (fake.wvp[10] * q[k]->z + fake.wvp[14]) * 0.5f + 0.5f;
    mark = ((mark ^ (uint32_t)x[k]) * 16777619u ^ (uint32_t)y[k]) * 16777619u;
  }
  const int64_t area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
  if (!area) return;
  const int turned = area < 0;
  if (gxm_rounds && fake.is_display) off = (float)((int)(mark >> 16) % 3 - 1) / 16777216.0f;
  int64_t from[2] = {INT64_MAX, INT64_MAX}, to[2] = {-1, -1};
  for (int k = 0; k < 3; ++k) {
    if (x[k] < from[0]) from[0] = x[k];
    if (y[k] < from[1]) from[1] = y[k];
    if (x[k] > to[0]) to[0] = x[k];
    if (y[k] > to[1]) to[1] = y[k];
  }
  for (int py = from[1] < 0 ? 0 : (int)(from[1] / 256); py < fake.to.h && py * 256 <= to[1]; ++py)
    for (int px = from[0] < 0 ? 0 : (int)(from[0] / 256); px < fake.to.w && px * 256 <= to[0]; ++px) {
      float w[3];
      int in = 1;
      for (int k = 0; k < 3 && in; ++k) {
        const int m = (k + 1 + turned) % 3, n = (k + 2 - turned) % 3;
        const int64_t ex = x[n] - x[m], ey = y[n] - y[m], e = ex * (py * 256 + 128 - y[m]) - ey * (px * 256 + 128 - x[m]);
        in = e > 0 || (!e && (ey < 0 || (!ey && ex > 0)));  // of two that share an edge, one has it
        w[k] = (float)e / (float)(turned ? -area : area);
      }
      if (!in) continue;
      float s[4] = {1, 1, 1, 1};
      const float at = (z[0] == z[1] && z[1] == z[2] ? z[0] : w[0] * z[0] + w[1] * z[1] + w[2] * z[2]) + off;
      float *d = fake.px + 4 * (py * fake.to.w + px), *was = fake.z + py * fake.to.w + px;
      if (fake.func == (int)SCE_GXM_DEPTH_FUNC_LESS_EQUAL) {
        if (at == *was && fake.is_display) ++gxm_equal;
        if (at > *was || (at == *was && gxm_equal_fails && fake.is_display)) continue;
      }
      if (fake.write) *was = at;
      if (!fake.shade) continue;
      const void* shader = fake.fragment->shader;
      if (shader != &clear_f_gxp_start)
        fake_sample(w[0] * q[0]->u + w[1] * q[1]->u + w[2] * q[2]->u, w[0] * q[0]->v + w[1] * q[1]->v + w[2] * q[2]->v, s);
      if (shader != &texture_f_gxp_start)
        for (int k = 0; k < 4; ++k) s[k] *= fake.color[k];
      const SceGxmBlendInfo* mix = &fake.fragment->mix;
      const float there = d[3];
      for (int k = 0; k < 4; ++k) {
        const int alpha = k == 3;
        if (fake.fragment->blends && !(mix->colorMask & (alpha ? SCE_GXM_COLOR_MASK_A : SCE_GXM_COLOR_MASK_R << k))) continue;
        const float out = !fake.fragment->blends ? s[k]
                          : fake_mix(alpha ? mix->alphaFunc : mix->colorFunc, s[k], fake_factor(alpha ? mix->alphaSrc : mix->colorSrc, s[3], there), d[k],
                                     fake_factor(alpha ? mix->alphaDst : mix->colorDst, s[3], there));
        d[k] = fminf(1, fmaxf(0, out));
      }
    }
}

int sceGxmDraw(SceGxmContext* c, SceGxmPrimitiveType type, SceGxmIndexFormat format, const void* indices, unsigned n) {
  (void)c; (void)format;
  const uint16_t* i = indices;
  const vita2d_texture_vertex* v = (const void*)fake.stream;
  if (fake.to.off || fake.vertex != &fake_vertex_texture) return 0;  // the Don's plain triangles are not here
  for (unsigned k = 0; k + 2 < n; k += type == SCE_GXM_PRIMITIVE_TRIANGLE_STRIP ? 1 : 3) fake_triangle(&v[i[k]], &v[i[k + 1]], &v[i[k + 2]]);
  return 0;
}

// ---- vita2d
void matrix_init_orthographic(float* m, float l, float r, float b, float t, float n, float f) {
  memset(m, 0, 16 * sizeof *m);
  m[0] = 2 / (r - l), m[5] = 2 / (t - b), m[10] = -2 / (f - n), m[15] = 1;
  m[12] = -(r + l) / (r - l), m[13] = -(t + b) / (t - b), m[14] = (f + n) / (f - n);
}
static uint16_t fake_linear[65536];
int vita2d_init(void) {
  for (int i = 0; i < 3; ++i) fake.buffers[i] = calloc(960 * 544, 4);
  for (int i = 0; i < 65536; ++i) fake_linear[i] = (uint16_t)i;
  return 1;
}
int vita2d_fini(void) { return 1; }
void vita2d_clear_screen(void) {}
void vita2d_set_clear_color(unsigned color) { (void)color; }
void vita2d_wait_rendering_done(void) {}
int vita2d_common_dialog_update(void) { return 0; }
SceGxmContext* vita2d_get_context(void) { return (void*)fake_context; }
SceGxmShaderPatcher* vita2d_get_shader_patcher(void) { return (void*)fake_context; }
const uint16_t* vita2d_get_linear_indices(void) { return fake_linear; }
void* vita2d_get_current_fb(void) { return fake.buffers[(fake.back + 2) % 3]; }
void vita2d_end_drawing(void) { sceGxmEndScene(NULL, NULL, NULL); }
void vita2d_start_drawing_advanced(vita2d_texture* t, unsigned flags) {
  (void)flags;
  SceGxmColorSurface s;
  if (!t) sceGxmColorSurfaceInit(&s, SCE_GXM_COLOR_FORMAT_A8B8G8R8, 0, 0, 0, 960, 544, 960, fake.buffers[fake.back]);
  sceGxmBeginScene(NULL, 0, NULL, NULL, NULL, t ? NULL : (void*)fake_context, t ? &t->gxm_sfc : &s, NULL);
}
void vita2d_start_drawing(void) { vita2d_start_drawing_advanced(NULL, 0); }
void vita2d_swap_buffers(void) { fake.back = (fake.back + 1) % 3; }
vita2d_texture* vita2d_create_empty_texture_rendertarget(unsigned w, unsigned h, SceGxmTextureFormat f) {
  vita2d_texture* t = calloc(1, sizeof *t);
  void* at = calloc(((w + 7) & ~7u) * h, 4);
  sceGxmTextureInitLinear(&t->gxm_tex, at, f, w, h, 0);
  sceGxmColorSurfaceInit(&t->gxm_sfc, SCE_GXM_COLOR_FORMAT_A8B8G8R8, 0, 0, 0, w, h, (w + 7) & ~7u, at);
  return t;
}
void* vita2d_texture_get_datap(const vita2d_texture* t) { return (void*)(uintptr_t)((const FakeTexture*)&t->gxm_tex)->at; }
void vita2d_free_texture(vita2d_texture* t) { free(vita2d_texture_get_datap(t)); free(t); }
unsigned vita2d_texture_get_width(const vita2d_texture* t) { return ((const FakeTexture*)&t->gxm_tex)->w; }
unsigned vita2d_texture_get_height(const vita2d_texture* t) { return ((const FakeTexture*)&t->gxm_tex)->h; }
unsigned vita2d_texture_get_stride(const vita2d_texture* t) { return ((vita2d_texture_get_width(t) + 7) & ~7u) * 4; }
SceGxmTextureFormat vita2d_texture_get_format(const vita2d_texture* t) { (void)t; return SCE_GXM_TEXTURE_FORMAT_A8B8G8R8; }
void vita2d_texture_set_alloc_memblock_type(SceKernelMemBlockType type) { (void)type; }
vita2d_texture* vita2d_load_JPEG_buffer(const void* data, unsigned long n) { (void)data; (void)n; return NULL; }

// ---- the kernel; no files and no fonts
static void* fake_blocks[64];
SceUID sceKernelAllocMemBlock(const char* name, SceKernelMemBlockType type, SceSize size, SceKernelAllocMemBlockOpt* opt) {
  (void)name; (void)type; (void)opt;
  for (int i = 1; i < 64; ++i)
    if (!fake_blocks[i]) return posix_memalign(&fake_blocks[i], 4096, size) ? -1 : i;
  return -1;
}
int sceKernelGetMemBlockBase(SceUID id, void** base) { *base = fake_blocks[id]; return 0; }
int sceKernelFreeMemBlock(SceUID id) { free(fake_blocks[id]); fake_blocks[id] = NULL; return 0; }
int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo* i) { i->size_user = i->size_cdram = i->size_phycont = 32 << 20; return 0; }
SceUInt64 sceKernelGetProcessTimeWide(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (SceUInt64)t.tv_sec * 1000000 + (SceUInt64)t.tv_nsec / 1000;
}
SceUID sceKernelCreateSema(const char* name, SceUInt attr, int from, int most, SceKernelSemaOptParam* opt) {
  (void)name; (void)attr; (void)from; (void)most; (void)opt;
  return -1;  // and so there is no thread that looks at the GPU's time
}
int sceKernelDeleteSema(SceUID id) { (void)id; return 0; }
int sceKernelSignalSema(SceUID id, int n) { (void)id; (void)n; return 0; }
int sceKernelWaitSema(SceUID id, int n, SceUInt* us) { (void)id; (void)n; (void)us; return 0; }
int sceClibPrintf(const char* format, ...) { (void)format; return 0; }
int sceKernelDelayThread(SceUInt us) { (void)us; return 0; }
SceUID sceIoOpen(const char* path, int flags, SceMode mode) { (void)path; (void)flags; (void)mode; return -1; }
SceOff sceIoLseek(SceUID f, SceOff to, int from) { (void)f; (void)to; (void)from; return -1; }
int sceIoRead(SceUID f, void* to, SceSize n) { (void)f; (void)to; (void)n; return -1; }
int sceIoPread(SceUID f, void* to, SceSize n, SceOff from) { (void)f; (void)to; (void)n; (void)from; return -1; }
int sceIoClose(SceUID f) { (void)f; return 0; }
FT_Error FT_Init_FreeType(FT_Library* l) { (void)l; return 1; }
FT_Error FT_Done_FreeType(FT_Library l) { (void)l; return 1; }
FT_Error FT_Open_Face(FT_Library l, const FT_Open_Args* a, FT_Long i, FT_Face* f) { (void)l; (void)a; (void)i; (void)f; return 1; }
FT_Error FT_Done_Face(FT_Face f) { (void)f; return 1; }
FT_UInt FT_Get_Char_Index(FT_Face f, FT_ULong c) { (void)f; (void)c; return 0; }
void* FT_Get_Sfnt_Table(FT_Face f, FT_Sfnt_Tag t) { (void)f; (void)t; return NULL; }
FT_Error FT_Load_Sfnt_Table(FT_Face f, FT_ULong t, FT_Long o, FT_Byte* b, FT_ULong* n) { (void)f; (void)t; (void)o; (void)b; (void)n; return 1; }
FT_Error FT_Load_Char(FT_Face f, FT_ULong c, FT_Int32 how) { (void)f; (void)c; (void)how; return 1; }
FT_Error FT_Render_Glyph(FT_GlyphSlot s, FT_Render_Mode m) { (void)s; (void)m; return 1; }
FT_Error FT_Set_Char_Size(FT_Face f, FT_F26Dot6 w, FT_F26Dot6 h, FT_UInt x, FT_UInt y) { (void)f; (void)w; (void)h; (void)x; (void)y; return 1; }
void FT_Outline_Translate(const FT_Outline* o, FT_Pos x, FT_Pos y) { (void)o; (void)x; (void)y; }

#endif  // FAKE_GXM_H
