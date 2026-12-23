#include <stdio.h>
#include "gfx.h"
#include "skin.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);

int main(int argc, char** argv) {
  skin_set_root(argc > 1 ? argv[1] : "ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics");
  gfx_soft_clear(0xFFFFFFFF);
  GfxTexture* st = skin_get("result/score/score_num.png");
  printf("tex=%p w=%d h=%d\n", (void*)st, st ? gfx_texture_width(st) : 0, st ? gfx_texture_height(st) : 0);
  const char* buf = "1004210";
  for (int i = 0; buf[i]; ++i) {
    int d = buf[i] - '0';
    gfx_texture_draw_uv(st, (float)d * 128.0f, 0.0f, 128.0f, 82.0f, 20.0f + (float)i * 64.0f, 100.0f, 64.0f, 41.0f, 0xFFFFFFFFu);
  }
  gfx_soft_save_png(argc > 2 ? argv[2] : "digits_test.png");
  return 0;
}
