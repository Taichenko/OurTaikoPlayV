#ifndef OTPV_GFX_H
#define OTPV_GFX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Renderer init/teardown and frame calls for the Vita backend (defined in gfx_vita2d.c).
void gfx_vita_init(void);
void gfx_vita_fini(void);
void gfx_vita_begin(void);
void gfx_vita_end(void);

// Colors are packed as 0xAABBGGRR (matching libvita2d / little-endian RGBA).
#define OTPV_RGBA(r, g, b, a) \
  (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

#define OTPV_RGB(r, g, b) OTPV_RGBA(r, g, b, 255)

#define OTPV_SCREEN_W 960
#define OTPV_SCREEN_H 544

void gfx_rect(float x, float y, float w, float h, uint32_t color);
void gfx_rect_outline(float x, float y, float w, float h, float thick, uint32_t color);
void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color);
void gfx_circle(float cx, float cy, float r, uint32_t color);
void gfx_circle_outline(float cx, float cy, float r, float thick, uint32_t color);
void gfx_grad_v(float x, float y, float w, float h, uint32_t top, uint32_t bot, int bands);
void gfx_clip(int on, float x, float y, float w, float h);

// Blend modes (matching Otanim.Blend and Unity UI Additive).
enum {
  GFX_BLEND_ALPHA = 0,
  GFX_BLEND_ADD = 1,
  GFX_BLEND_MULTIPLY = 2,
  GFX_BLEND_SCREEN = 3,
};
void gfx_set_blend(int mode);

// Font faces: the UI face (ResourceHanRoundedCN) and the song-title face (大江户勘亭流).
enum { GFX_FONT_UI = 0, GFX_FONT_TITLE = 1, GFX_FONT_ZH = 2, GFX_FONT_FACES = 3 };
// The baseline below gfx_text's y, in ems: y is half an em above the line's middle, which lies halfway
// between the face's ascent and descent as TextMesh Pro centres it (UiFonts/*SDF.asset).
#define GFX_FONT_BASELINE(face) (0.5f + ((face) == GFX_FONT_UI ? 0.436f : (face) == GFX_FONT_TITLE ? 0.38f : 0.385f))
void gfx_font_load(int face, const char* path);
void gfx_set_font(int face);
int gfx_font_loaded(int face);

// Text drawing: UTF-8 string. `scale` 1.0 ~= 18px em tall.
void gfx_text(float x, float y, uint32_t color, float scale, const char* utf8);
// The text eight times over, on a circle of radius r about (x, y): an outline for gfx_text to go on.
void gfx_text_ring(float x, float y, float r, uint32_t color, float scale, const char* utf8);
void gfx_text_shadow(float x, float y, uint32_t color, uint32_t shadow, float scale, const char* utf8);
float gfx_text_width(float scale, const char* utf8);
void gfx_text_center(float cx, float y, uint32_t color, float scale, const char* utf8);
void gfx_text_center_shadow(float cx, float y, uint32_t color, uint32_t shadow, float scale, const char* utf8);

// ---- textures (real skin PNGs) ----
typedef struct GfxTexture GfxTexture;

GfxTexture* gfx_texture_load(const char* path);
// A chart's own picture: PNG or JPEG, averaged down by a whole factor while it still covers the screen.
GfxTexture* gfx_picture_load(const char* path);
GfxTexture* gfx_texture_load_mem(const void* png_data, int png_size);
void gfx_texture_free(GfxTexture* tex);
int gfx_texture_width(const GfxTexture* tex);
int gfx_texture_height(const GfxTexture* tex);
// Draw a sub-rectangle of the texture (source in texels) into a destination rectangle.
// `tint` multiplies the texture colour (OTPV_RGB(255,255,255) = untouched; alpha in the top byte).
void gfx_texture_draw_uv(const GfxTexture* tex, float sx, float sy, float sw, float sh,
                         float dx, float dy, float dw, float dh, uint32_t tint);
void gfx_texture_draw(const GfxTexture* tex, float dx, float dy, float dw, float dh, uint32_t tint);
// Arbitrary quad (4 corners: x0,y0,x1,y1,x2,y2,x3,y3 in screen px; uv in texels).
void gfx_texture_draw_quad(const GfxTexture* tex, const float xy[8], const float uv[8],
                           uint32_t tint);
// Batched arbitrary triangles (one GXM draw call on the Vita). xy = screen x,y per vertex;
// uv = texture coordinates in texels (0..width, 0..height, v down); nverts is a multiple of 3.
void gfx_texture_draw_tris(const GfxTexture* tex, const float* xy, const float* uv, int nverts,
                           uint32_t tint);
// Solid-colour triangles (the 3D Don's outline pass), one colour for the whole batch.
void gfx_solid_tris(const float* xy, int nverts, uint32_t color);

// ---- model target (the 3D Don) ----
// DonView.cs: the model is drawn under a depth test into a target of its own, two target pixels a
// screen pixel (Supersample 2) with 4 samples each (Msaa 4), and shown through DonComposite.shader.
// A 640-unit area at 0.5 screen px a unit is a 640 px target.
#define GFX_MODEL_SIZE 640
typedef struct {
  float x, y;  // target pixels
  float z;     // 0 (near) .. 1 (far)
  float u, v;  // 0..1 is the whole sheet
} GfxModelVertex;
// 1 when the target exists (it is made at the first call); 0: draw the model some other way.
int gfx_model_ready(void);
// begin .. end draw outside gfx_vita_begin/end: they are GPU scenes of their own.
void gfx_model_begin(void);
// Bilinear. A sheet with power-of-two sides repeats, as the source's do; another one clamps.
void gfx_model_textured(const GfxTexture* tex, const GfxModelVertex* v, int nverts,
                        const uint16_t* idx, int nidx);
void gfx_model_solid(const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx,
                     uint32_t color);
// Ends the model and makes the composite, one texel a screen pixel: the footprint average, and the
// black rim out of 16 taps `thickness` target pixels out. (fx, fy) is where in its first screen
// pixel the area begins (0..1).
void gfx_model_end(float thickness, float fx, float fy);
// Shows the composite with its first texel at screen (x, y), premultiplied, faded by alpha.
void gfx_model_show(int x, int y, float alpha);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_GFX_H
