// The face picked for each kind of text.   (objects of ui_font, lang) ui_font_test <fonts dir>
#include <stdio.h>

#include "gfx.h"
#include "lang.h"
#include "ui_font.h"

static int s_failed;
static void want(const char* text, int face) {
  const int got = ui_font_pick(text);
  if (got == face) return;
  ++s_failed;
  printf("FAIL %s: face %d, want %d\n", text, got, face);
}

int main(int argc, char** argv) {
  char path[600];
  snprintf(path, sizeof path, "%s/faces.bin", argc > 1 ? argv[1] : "build/assets/fonts");
  if (!ui_font_load_table(path)) return printf("no %s\n", path), 2;
  want("判定详情", GFX_FONT_ZH);
  want("+50", GFX_FONT_ZH);                 // neutral: the interface's language
  want("TEST PULSE", GFX_FONT_ZH);
  want("さいたま2000", GFX_FONT_TITLE);      // kana
  want("千本桜", GFX_FONT_TITLE);            // a Japanese form
  want("東方紅", GFX_FONT_ZH);               // traditional
  want("‹", GFX_FONT_UI);                    // only there
  want("", GFX_FONT_ZH);
  lang_set(LANG_EN);
  want("+50", GFX_FONT_ZH);                 // the English one is not aboard
  want("さいたま2000", GFX_FONT_TITLE);
  lang_set(LANG_JA);
  want("+50", GFX_FONT_TITLE);
  want("判定详情", GFX_FONT_ZH);             // still Chinese
  want("音色", GFX_FONT_TITLE);
  want("‹", GFX_FONT_TITLE);
  printf("ui_font_test: %d failed\n", s_failed);
  return s_failed != 0;
}
