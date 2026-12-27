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
void gfx_vita_shown(void* buffer);  // on the display's thread, as a finished buffer is about to be shown
// What the frames since the last call asked of the GPU, and the textures' memory, for the log.
typedef struct {
  int draws, calls, corners;  // draw calls made, and those asked for, of which many are made as one
  int gpu_wait_us;            // spent waiting for the GPU to be through with an earlier frame
  int lost, refused;          // since the start: draws without room for their corners, textures without memory
  int texture_kb, texture_kb_of, texture_blocks, ring_kb;
  int edge_us, edge_off;      // the longest that the rows beside the layout took; of those looked at, not written since the start
} GfxVitaStats;
void gfx_vita_stats(GfxVitaStats* out);
int gfx_vita_gpu_us(unsigned frame);  // what it took for one of the last 16 frames, counted from 1; known once the next is drawn
int gfx_vita_fence_us(void);  // how long the last frame waited for it to be through with an earlier one
int gfx_vita_swap_us(void);   // and to be handed over, while others wait to be shown

// Colors are packed as 0xAABBGGRR (matching libvita2d / little-endian RGBA).
#define OTPV_RGBA(r, g, b, a) \
  (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

#define OTPV_RGB(r, g, b) OTPV_RGBA(r, g, b, 255)

#define OTPV_SCREEN_W 960
#define OTPV_SCREEN_H 544

// ---- colour ----
// Upstream is a project in Unity's Linear colour space: what is see-through there mixes as light, not
// as the values stored. So does everything here: colours and textures are given as values, read as
// light, blended, and stored as values again.

void gfx_rect(float x, float y, float w, float h, uint32_t color);
void gfx_round_rect(float x, float y, float w, float h, float r, uint32_t color);
// All of the screen in `shade` and that shape over it, as with the two above one after the other. But no pixel is
// blended twice: the console's GPU has no time for a layer that covers the screen.
void gfx_shaded_box(uint32_t shade, float x, float y, float w, float h, float r, uint32_t color);
void gfx_circle(float cx, float cy, float r, uint32_t color);

enum { GFX_BLEND_ALPHA = 0, GFX_BLEND_ADD = 1 };
void gfx_set_blend(int mode);
// Shapes, texts and pictures show between these two rows only, until gfx_clip_off.
void gfx_clip(float top, float bottom);
void gfx_clip_off(void);
// The layout is 540 rows of the 544, and its edges are repeated above and below it. Not in this frame, which has
// something of its own there.
void gfx_whole_screen(void);

// Font faces: the UI face (ResourceHanRoundedCN), the song-title face (大江户勘亭流) and 方正胖娃.
enum { GFX_FONT_UI = 0, GFX_FONT_TITLE = 1, GFX_FONT_ZH = 2, GFX_FONT_FACES = 3 };
void gfx_font_load(int face, const char* path);
// Reads what the game's reader needs to know of a face, on any thread; it does so itself at the first use otherwise.
void gfx_font_open(int face);
int gfx_font_ready(int face);  // it has been read
// From now on the game's reader leaves the memory card alone: gfx_glyph is -1 for what is not in the memory.
void gfx_font_no_card(void);

// One character, `px` pixels to the em, its origin (fx, fy) into a pixel. Several threads can ask, each as a
// `reader` of its own: 0 the game's.
#define GFX_READERS 3
typedef struct {
  uint8_t* cover;  // w x h, 0..255, malloc'd; NULL for a blank
  int left, top;   // of the first of them from the origin's pixel, down
  int w, h;
} GfxGlyph;
int gfx_glyph(int reader, int face, uint32_t c, float px, float fx, float fy, GfxGlyph* out);
float gfx_glyph_advance(int face, uint32_t c);  // in ems
int gfx_glyph_ink(int reader, int face, uint32_t c, float x[2]);  // from where to where it goes, in ems; 0 for a blank
void gfx_glyph_done(int reader);  // it asks nothing more for a while: what it holds of the faces goes

// ---- textures (real skin PNGs) ----
typedef struct GfxTexture GfxTexture;

GfxTexture* gfx_texture_load(const char* path);
// A chart's own picture: PNG or JPEG, averaged down by a whole factor while it still covers the screen.
GfxTexture* gfx_picture_load(const char* path);
uint32_t* gfx_picture_read(const char* path, int* w, int* h);  // its pixels, for the caller to free, on any thread
GfxTexture* gfx_texture_load_mem(const void* png_data, int png_size);
void gfx_texture_free(GfxTexture* tex);
int gfx_texture_width(const GfxTexture* tex);
int gfx_texture_height(const GfxTexture* tex);
// Draw a sub-rectangle of the texture (source in texels) into a destination rectangle. Textures are read
// bilinearly, as upstream's. A piece shown texel for pixel that stands exactly between two pixels is put
// on the one before, which keeps it as sharp as upstream has it from the picture at full size.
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
// A texture of `w` x `h` colours, row by row; with `px` NULL there is anything in it.
GfxTexture* gfx_texture_create(const uint32_t* px, int w, int h);
// The same on any thread; NULL where it would have to wait, or to take what the game's thread may need: that one
// makes it then.
GfxTexture* gfx_texture_ahead(const uint32_t* px, int w, int h);
// What of it can be seen through (gfx_cover.h), found on any thread; it is the texture's from then on. One that is
// written into later must have none.
struct GfxCover;
void gfx_texture_cover(GfxTexture* tex, struct GfxCover* cover);
void gfx_texture_opaque(GfxTexture* tex);  // nothing can be seen through it: a mesh of it need not be blended
// Writes into a part of it that nothing drawn so far has used.
void gfx_texture_write(GfxTexture* tex, int x, int y, int w, int h, const uint32_t* px);
// Upright pieces of one texture, together: a text.
typedef struct { float sx, sy, sw, sh, dx, dy, dw, dh; } GfxPiece;
void gfx_texture_draw_pieces(const GfxTexture* tex, const GfxPiece* p, int n, uint32_t tint);

// ---- frosted glass (GlassBackdrop.cs) ----
// Asks for the picture behind a plate: the frame in which this is first called, once it is drawn, and
// blurred. 0 in that frame, and the plate must stay out of it; 1 from the next one on.
int gfx_glass_ready(void);
// The picture, all of the screen at half its size, with the plate's tint over it already: the plate is one opaque
// layer. NULL where there is none (the plate is its tint).
#define GFX_GLASS_TINT OTPV_RGBA(20, 26, 43, 230)
const GfxTexture* gfx_glass(void);
void gfx_glass_release(void);  // no plate is up: the next one takes a new picture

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
// A pose is what the model consists of, where the GPU reads it: made once, on any thread, and drawn as often as is
// wanted. How many there is room for (0: no target). One that was drawn must stay as it is for POSES_KEEP frames.
int gfx_model_poses(void);
// Room for poses of at most so many bytes (gfx_model_bytes; 0: the plain Don's) from now on, while the GPU has none of
// the old ones to draw: how many there are.
int gfx_model_room(unsigned bytes);
unsigned gfx_model_bytes(int verts, int corners);  // of one part: textured, or a line's
// And one place each for what does not move, made on demand for so many bytes and given back with 0: its number, or -1.
// What was in it goes once the GPU is through with it.
enum { GFX_MODEL_BACK, GFX_MODEL_STILL, GFX_MODEL_APART };
int gfx_model_apart(int which, unsigned bytes);
void gfx_model_pose(int pose);  // starts a new one in the place of an old
// Bilinear. A sheet with power-of-two sides repeats, as the source's do; another one clamps. `opaque`: these triangles
// have nothing of it that is not.
void gfx_model_textured(int pose, const GfxTexture* tex, const GfxModelVertex* v, int nverts,
                        const uint16_t* idx, int nidx, int opaque);
// `faded`: each corner's u is how opaque it is there (0..1).
void gfx_model_solid(int pose, const GfxModelVertex* v, int nverts, const uint16_t* idx, int nidx,
                     uint32_t color, int faded);
// Draws it, outside gfx_vita_begin/end as these are GPU scenes of their own and one a frame at most, and makes the
// composite, one texel a screen pixel: the footprint average, and the black rim out of 16 taps `thickness` target
// pixels out. (fx, fy) is where in its first screen pixel the area begins (0..1). `behind`: a pose that is not drawn
// but hides what is behind it (DonModel.shader's masks), or -1. The composite is kept as one of these pictures: 0, or
// one more that is taken from the textures' memory. 0: there is no room for it.
#define GFX_MODEL_PICTURE_BYTES ((GFX_MODEL_SIZE / 2 + 8) * (GFX_MODEL_SIZE / 2 + 8) * 4)  // of each but the first
#define GFX_MODEL_PICTURES 10
int gfx_model_draw(int pose, int behind, int picture, float thickness, float fx, float fy);
void gfx_model_forget(int picture);  // not 0
// Shows the composite with its first texel at screen (x, y), `scale` screen pixels to a texel, premultiplied,
// faded by alpha.
void gfx_model_show(int picture, float x, float y, float scale, float alpha);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_GFX_H
