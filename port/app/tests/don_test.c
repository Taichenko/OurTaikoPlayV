// The play screen's 3D Don, drawn by the host renderer frame by frame.
//   cc -O2 -Iport/app/src port/app/tests/don_test.c port/app/src/don3d.c ... (skin, pack, pictures, ui_font) -o build/verify/don_test
//   don_test <skin root> png <anim> <frame> <out.png>
//   don_test <skin root> raw <x> <y> <w> <h> <out.raw>   every frame of every motion: int32 anim,
//                                                        frame, then w*h RGBA over (255,0,255)
//   don_test <skin root> menu <x> <y> <scale> <anim> <out.raw>   a menu's Don (don3d_place): the
//                                                        whole screen, as raw
#include "../src/gfx_soft.c"

#include "../src/don3d.h"
#include "../src/skin.h"

static void frame(int anim, int f) {
  don3d_pose(anim, f);
  don3d_prepare();
  gfx_soft_clear(OTPV_RGB(255, 0, 255));
  don3d_draw();
}

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  skin_set_root(argv[1]);
  don3d_set_root(argv[1]);
  don3d_reset();
  don3d_read();
  if (!don3d_ready()) return 3;
  if (!strcmp(argv[2], "png")) {
    frame(atoi(argv[3]), atoi(argv[4]));
    return gfx_soft_save_png(argv[5]) ? 0 : 4;
  }
  if (argc < 8) return 2;
  if (!strcmp(argv[2], "menu")) {
    const int a = atoi(argv[6]);
    FILE* o = fopen(argv[7], "wb");
    if (!o) return 4;
    don3d_place((float)atof(argv[3]), (float)atof(argv[4]), (float)atof(argv[5]), a);
    for (int f = 0; f < don3d_frames(a); ++f) {
      const int32_t head[2] = {a, f};
      frame(a, f);
      fwrite(head, sizeof head, 1, o);
      fwrite(g_fb, 4, OTPV_SCREEN_W * OTPV_SCREEN_H, o);
    }
    return fclose(o) ? 4 : 0;
  }
  const int x = atoi(argv[3]), y = atoi(argv[4]), w = atoi(argv[5]), h = atoi(argv[6]);
  FILE* out = fopen(argv[7], "wb");
  if (!out) return 4;
  for (int a = 0; a < 128; ++a) {
    for (int f = 0; f < don3d_frames(a); ++f) {
      const int32_t head[2] = {a, f};
      frame(a, f);
      fwrite(head, sizeof head, 1, out);
      for (int j = 0; j < h; ++j) fwrite(&g_fb[(y + j) * OTPV_SCREEN_W + x], 4, (size_t)w, out);
    }
  }
  return fclose(out) ? 4 : 0;
}
