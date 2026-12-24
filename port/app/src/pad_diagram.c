#include "pad_diagram.h"

#include "draw.h"
#include "game.h"
#include "pad_parts.h"
#include "skin.h"

_Static_assert(PAD_DIAGRAM_W == 2 * PAD_W && PAD_DIAGRAM_H == 2 * PAD_H, "the sheet is one texel a screen pixel");
_Static_assert(1u << PAD_PART_START == OTPV_BTN_START && 1u << PAD_PART_LEFT_STICK_LEFT == OTPV_BTN_LS_LEFT &&
                   1u << PAD_PARTS == OTPV_BTN_ALL + 1u, "a part's number is its button's bit");

#define SHEET "pad/pad.png"
#define NOTHING OTPV_RGB(0xB4, 0xBC, 0xCB)

static void piece(const GfxTexture* sheet, float x, float y, float scale, int sx, int sy, int w, int h, int at_x, int at_y, uint32_t tint) {
  gfx_texture_draw_uv(sheet, (float)sx, (float)sy, (float)w, (float)h, DSX(x) + (float)at_x * scale, DSY(y) + (float)at_y * scale,
                      (float)w * scale, (float)h * scale, tint);
}

void pad_diagram_prepare(void) { skin_want(SHEET); }

void pad_diagram_draw(float x, float y, float scale, float alpha, const int keys[KEYS]) {
  static const int LEFT_STICK = 0xF << PAD_PART_LEFT_STICK_LEFT, RIGHT_STICK = 0xF << PAD_PART_RIGHT_STICK_LEFT;
  const GfxTexture* sheet = skin_get(SHEET);
  if (!sheet) return;
  const int don = keys[KEY_LEFT_DON] | keys[KEY_RIGHT_DON], ka = keys[KEY_LEFT_KA] | keys[KEY_RIGHT_KA], used = don | ka;
  piece(sheet, x, y, scale, 0, 0, PAD_W, PAD_H, 0, 0, white_a(alpha));
  for (int i = 0; i < PAD_PARTS; ++i) {
    const int bit = 1 << i;
    if (!(used & bit) && ((bit & LEFT_STICK && !(used & LEFT_STICK)) || (bit & RIGHT_STICK && !(used & RIGHT_STICK)) ||
                          bit & (OTPV_BTN_START | OTPV_BTN_SELECT))) continue;  // the sheet has those two
    const uint32_t color = don & bit ? PAD_DIAGRAM_DON : ka & bit ? PAD_DIAGRAM_KA : NOTHING;
    piece(sheet, x, y, scale, PAD_PLACES[i].sx, PAD_PLACES[i].sy, PAD_PLACES[i].w, PAD_PLACES[i].h, PAD_PLACES[i].x, PAD_PLACES[i].y,
          with_alpha(color, alpha));
  }
  const uint32_t ink = with_alpha(GLASS_INK, alpha);
  sel_text_fit(x + 74 * scale, y + 26 * scale, 42 * scale, 60, ink, 1, "L");
  sel_text_fit(x + (PAD_DIAGRAM_W - 74) * scale, y + 26 * scale, 42 * scale, 60, ink, 1, "R");
}
