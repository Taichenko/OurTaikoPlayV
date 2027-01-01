// What the screens and panels draw with, in 1920x1080 design pixels (game.c, panel.c).
#ifndef OTPV_DRAW_H
#define OTPV_DRAW_H

#include <stdint.h>

#include "gfx.h"
#include "qr.h"

#define DSX(x) ((x) * 0.5f)
#define DSY(y) ((y) * 0.5f + 2.0f)
#define DSW(w) ((w) * 0.5f)
#define DSH(h) ((h) * 0.5f)
#define WHITE 0xFFFFFFFFu

uint32_t white_a(float a);
uint32_t with_alpha(uint32_t c, float a);

// Pictures of the skin.
void sel_uv(const char* rel, float u0, float v0, float u1, float v1, float x, float y, float w, float h,
            uint32_t tint);
void sel_tex(const char* rel, float x, float y, float w, float h, uint32_t tint);
void sel_vslice(const char* rel, float x, float y, float w, float h, float border, float design_h, uint32_t tint);
// `border` design px of a picture `tw` x `th` stay as they are, the rest stretches.
void sel_nineslice(const char* rel, float x, float y, float w, float h, float border, float tw, float th,
                   uint32_t tint);
typedef struct { float left, top, right, bottom; } SliceBorder;  // a sprite's spriteBorder is left, bottom, right, top
void sel_sliced(const char* rel, float x, float y, float w, float h, SliceBorder border, float tw, float th, uint32_t tint);

// One line about (cx, cy). A text wider than `max_w` is drawn smaller, in proportion.
void sel_text_c(float cx, float cy, float size, uint32_t col, int outline, const char* s);
void sel_text_fit(float cx, float cy, float size, float max_w, uint32_t col, int outline, const char* s);
float sel_text_width(float size, const char* s);

// ---- panel.c ----
// GlassPalette
#define GLASS_INK OTPV_RGB(0xF4, 0xF7, 0xFB)
#define GLASS_MUTED OTPV_RGB(0xB4, 0xC0, 0xD6)
#define GLASS_ACCENT OTPV_RGB(0x5B, 0x9D, 0xFF)
#define GLASS_WARN OTPV_RGB(0xFF, 0x9A, 0x8C)
#define GLASS_FAINT OTPV_RGBA(255, 255, 255, 15)
#define GLASS_LIT OTPV_RGBA(255, 255, 255, 36)
#define GLASS_LINE OTPV_RGBA(255, 255, 255, 41)
#define GLASS_RIM OTPV_RGBA(255, 255, 255, 56)
#define GLASS_CORNER 44.0f
#define PANEL_FADE_SEC 0.16f

// SettingsShapes: a box from its top left, and its outline (14/64 of the radius thick).
void panel_box(float x, float y, float w, float h, float radius, uint32_t color);
void panel_shaded_box(uint32_t shade, float x, float y, float w, float h, float radius, uint32_t color);  // gfx_shaded_box
void panel_rim(float x, float y, float w, float h, float radius, uint32_t color);
// An ellipse about (cx, cy), and its outline.
void panel_dot(float cx, float cy, float w, float h, uint32_t color);
void panel_ring(float cx, float cy, float w, float h, uint32_t color);
// A straight stroke from (x, y), `length` long at `degrees` clockwise.
void panel_stroke(float x, float y, float length, float thick, float degrees, uint32_t color);
// GlassPalette.Shade over the screen, then the plate: GlassBackdrop without its blur.
void panel_glass(float x, float y, float w, float h, float alpha);
void panel_text_left(float x, float cy, float size, float max_w, uint32_t col, const char* s);
// Lines about cx from `top` on, broken where they reach `max_w`. Returns how many.
int panel_text_wrap(float cx, float top, float size, float max_w, uint32_t col, int outline, const char* s);
float panel_text_height(float size, float max_w, const char* s);  // of those lines
// The code on a white square of `size`, its quiet zone included: as many whole pixels a module as there is room for,
// which takes 2 * (pixels * (modules + 8) + 6) of `size`. 37 modules: 372 for 4 pixels, 462 for 5.
void panel_qr(float left, float top, float size, const QrCode* qr, float alpha);
int panel_hit(int x, int y, float left, float top, float w, float h);

#endif  // OTPV_DRAW_H
