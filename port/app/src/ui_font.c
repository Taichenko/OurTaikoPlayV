#include "ui_font.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"
#include "lang.h"

// One byte for each character of the BMP: its script in the low bits, then a bit for each face that has it.
enum { SCRIPT_NONE, SCRIPT_JA, SCRIPT_HANS, SCRIPT_HANT };
static uint8_t s_table[0x10000];

int ui_font_load_table(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) return 0;
  const int ok = fread(s_table, 1, sizeof s_table, f) == sizeof s_table;
  fclose(f);
  if (!ok) memset(s_table, 0, sizeof s_table);
  return ok;
}

static uint32_t next_char(const uint8_t** p) {
  const uint8_t* s = *p;
  const int more = *s < 0xC0 ? 0 : *s < 0xE0 ? 1 : *s < 0xF0 ? 2 : 3;
  uint32_t c = more ? *s & (0x3Fu >> more) : *s;
  int i = 1;
  for (; i <= more && (s[i] & 0xC0) == 0x80; ++i) c = c << 6 | (s[i] & 0x3Fu);
  *p = s + i;
  return c;
}

int ui_font_pick(const char* utf8) {
  // The faces of UiFontSet.asset in its order, bar the Latin one: English is in the Chinese face, as everything of
  // no script always was here.
  static const int ORDER[3] = {GFX_FONT_TITLE, GFX_FONT_ZH, GFX_FONT_UI};
  int scripts[4] = {0}, missing[GFX_FONT_FACES] = {0};
  if (!utf8) return GFX_FONT_ZH;
  for (const uint8_t* p = (const uint8_t*)utf8; *p;) {
    const uint32_t c = next_char(&p);
    const uint8_t what = c < 0x10000 ? s_table[c] : 0;
    ++scripts[what & 3];
    for (int i = 0; i < GFX_FONT_FACES; ++i) missing[i] += !(what >> (2 + i) & 1);
  }
  const int ja = scripts[SCRIPT_JA], hans = scripts[SCRIPT_HANS], hant = scripts[SCRIPT_HANT];
  // Of no script at all, it is the interface's language that picks.
  const int japanese = ja + hans + hant ? ja > 0 && ja >= hans && ja >= hant : lang_now() == LANG_JA;
  int best = japanese ? GFX_FONT_TITLE : GFX_FONT_ZH;
  // The other Chinese face comes before the Japanese one, which has the fewest characters.
  for (int pass = 0; pass < 2; ++pass)
    for (int i = 0; i < 3; ++i) {
      const int face = ORDER[i], same = (face == GFX_FONT_TITLE) == japanese;
      if (same == (pass == 0) && missing[face] < missing[best]) best = face;
    }
  return best;
}

int ui_font_has(int face, uint32_t c) { return c < 0x10000 && (s_table[c] >> (2 + face) & 1); }
