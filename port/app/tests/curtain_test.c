// Draws every frame of the song curtain at 60 fps for port/tools/curtain_check.py to compare:
//   curtain_test <out dir> <skin> <fonts> <title> <subtitle>
#include <stdio.h>
#include <string.h>

#include "../src/curtain.h"
#include "../src/gfx.h"
#include "../src/skin.h"
#include "../src/text.h"
#include "../src/ui_font.h"

void gfx_soft_clear(uint32_t color);
int gfx_soft_save_png(const char* path);

// draw.h: game.c has them, which is not in this test.
uint32_t with_alpha(uint32_t c, float a) { return (c & 0xFFFFFFu) | (uint32_t)((float)(c >> 24) * a + 0.5f) << 24; }
uint32_t white_a(float a) { return with_alpha(0xFFFFFFFFu, a); }

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  static const char* const FONTS[GFX_FONT_FACES] = {"ui", "title", "zh"};
  char path[1024];
  skin_set_root(argv[2]);
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    snprintf(path, sizeof path, "%s/%s.ttf", argv[3], FONTS[i]);
    gfx_font_load(i, path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argv[3]);
  ui_font_load_table(path);
  while (curtain_load(argv[4], argv[5], 1)) {}
  printf("%d %d\n", ui_font_pick(argv[4]), ui_font_pick(argv[5]));
  int failed = curtain_covers(0, 0) || !curtain_covers(CURTAIN_SEC, 0) || !curtain_covers(-0.05f, 1) || curtain_covers(CURTAIN_SEC, 1);
  for (int opening = 0; opening < 2; ++opening)
    for (int i = 0; i <= 32; ++i) {
      gfx_soft_clear(OTPV_RGB(60, 120, 200));
      text_frame();
      curtain_draw((float)i / 60.0f, opening);
      snprintf(path, sizeof path, "%s/%s%02d.png", argv[1], opening ? "open" : "close", i);
      failed |= !gfx_soft_save_png(path);
    }
  curtain_free();
  text_free();
  skin_shutdown();
  return failed;
}
