// The texts' pictures made on a thread (text.c): they are there after a while, a text shows meanwhile, and
// what stays in use outlives the sheets' turning over.
//   (objects of text ui_font gfx_soft) text_test <fonts dir>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "gfx.h"
#include "text.h"
#include "ui_font.h"

extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
static int s_fail;
#define CHECK(x) (void)((x) || (s_fail |= printf("FAIL line %d: %s\n", __LINE__, #x)))

static const char* const TITLE = "夏祭り Summer 祭";

extern const uint32_t* gfx_soft_pixels(void);
static int drawn(void) {
  const uint32_t* p = gfx_soft_pixels();
  for (int i = 0; i < 960 * 544; ++i)
    if (p[i] != p[960 * 544 - 1]) return 1;
  return 0;
}

static int wait_for(const char* s) {
  for (int i = 0; i < 2000; ++i) {
    text_frame();
    if (text_ahead(21, 1, s)) return i;
    usleep(1000);
  }
  return -1;
}

int main(int argc, char** argv) {
  static const char* const FACES[GFX_FONT_FACES] = {"ui.ttf", "title.ttf", "zh.ttf"};
  char path[512];
  for (int i = 0; i < GFX_FONT_FACES; ++i) {
    snprintf(path, sizeof path, "%s/%s", argc > 1 ? argv[1] : "build/assets/fonts", FACES[i]);
    gfx_font_load(i, path);
  }
  snprintf(path, sizeof path, "%s/faces.bin", argc > 1 ? argv[1] : "build/assets/fonts");
  ui_font_load_table(path);
  text_frame();
  CHECK(text_ahead(21, 1, TITLE));  // no thread: nothing to wait for
  text_start_thread();
  CHECK(wait_for(TITLE) > 0);
  for (int turn = 0; turn < 3000; ++turn) {  // many sheets' worth of others, and one text that stays
    char other[32];
    const uint32_t c = 0x4E00 + (uint32_t)turn * 3;
    snprintf(other, sizeof other, "%c%c%c", (int)(0xE0 | c >> 12), (int)(0x80 | (c >> 6 & 63)), (int)(0x80 | (c & 63)));
    text_frame();
    gfx_soft_clear(OTPV_RGB(90, 90, 90));
    text_draw(100.3f, 200, 21, 0xFFFFFFFFu, 1, TITLE);
    text_draw(100.3f, 300, 40, 0xFFFFFFFFu, 1, other);
    text_ahead(40, 1, other);
    if (turn % 8 == 0) usleep(1000);
  }
  if (argc > 2) gfx_soft_save_png(argv[2]);
  // Asked for only: nothing is drawn, and later it is all there.
  text_frame();
  gfx_soft_clear(OTPV_RGB(90, 90, 90));
  text_only_asked(1);
  text_draw(100, 200, 33, 0xFFFFFFFFu, 1, "ただ頼む");
  text_only_asked(0);
  CHECK(!drawn());
  for (int i = 0; i < 300 && !drawn(); ++i) {
    usleep(1000);
    text_frame();
    text_hurry(1);  // so that it is not made here
    text_draw(100, 900, 90 + (float)i, 0xFFFFFFFFu, 1, "急");
    text_draw(100, 200, 33, 0xFFFFFFFFu, 1, "ただ頼む");
  }
  CHECK(drawn());
  for (int i = 0; i < 300 && (!i || !drawn()); ++i) {  // a frame's time is over after the first text
    usleep(1000);
    text_frame();
    gfx_soft_clear(OTPV_RGB(90, 90, 90));
    text_draw(100, 900, 60 + (float)i, 0xFFFFFFFFu, 1, "急");
    text_draw(100, 200, 35, 0xFFFFFFFFu, 1, "別の文");
    if (!i) CHECK(!drawn());
  }
  CHECK(drawn());
  text_hurry(0);
  text_free();
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
