// Whom the title page thanks (title_bake.py): everyone in the list, in its order, each with the round face the sheet
// has for them and a name the font can write, whole on the screen in every language. A build whose title_people.h and
// title/people.png are not of one list, or not of this one, fails here.
//   title_people_test <folder> <skin> <fonts> <port/app/assets/title/Contributors.json>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <set>
#include <string>
#include <vector>

extern "C" {
#include "../src/title.h"
}
#include "../src/game.h"
extern "C" {
#include "../src/draw.h"
#include "../src/game_parts.h"
#include "../src/text.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern const uint32_t* gfx_soft_pixels(void);  // three floats each
}
#include "../src/json.h"
#include "../src/lang.h"
#include "../src/skin.h"
#include "../src/title_people.h"
#include "../src/ui_font.h"

static int s_fail;
static void check(bool ok, const char* what, const char* who = "") {
  if (!ok) printf("FAIL %s%s%s\n", what, *who ? ": " : "", who);
  s_fail |= !ok;
}

static void the_list(const char* path) {
  std::string text;
  char part[65536];
  FILE* f = fopen(path, "rb");
  for (size_t n; f && (n = fread(part, 1, sizeof part, f)) > 0;) text.append(part, n);
  if (f) fclose(f);
  Json file;
  check(json_parse(text, &file), "the list can be read", path);
  const std::vector<Json>& people = file["contributors"].items;
  printf("%d in the list, %d on the page\n", (int)people.size(), TITLE_PEOPLE_COUNT);
  check(!people.empty() && people.size() == TITLE_PEOPLE_COUNT, "the page has as many as the list: run title_bake.py");
  std::set<std::string> logins;
  int cell = 0;
  for (size_t i = 0; i < people.size() && i < TITLE_PEOPLE_COUNT; ++i) {
    const std::string login = people[i]["login"].str(), name = people[i]["name"].str();
    printf("  %d %s \"%s\" cell %d\n", (int)i, login.c_str(), TITLE_PEOPLE[i].name, TITLE_PEOPLE[i].cell);
    check(logins.insert(login).second, "nobody is there twice", login.c_str());
    check(login.size() < 5 || login.compare(login.size() - 5, 5, "[bot]"), "no bots", login.c_str());
    check(!name.empty() && name == TITLE_PEOPLE[i].name, "the names are the list's, in its order", login.c_str());
    check(TITLE_PEOPLE[i].cell == (people[i]["avatar"].text.empty() ? -1 : cell++), "each has the next face", login.c_str());
  }
}

static void the_faces(void) {
  const int pitch = TITLE_FACE + 2;
  int faces = 0, w = 0, h = 0;
  for (const auto& p : TITLE_PEOPLE) faces += p.cell >= 0;
  uint32_t* sheet = skin_read("title/people.png", &w, &h);
  printf("title/people.png %dx%d\n", w, h);
  const bool fits = sheet && w == TITLE_FACE_COLUMNS * pitch && h == (faces + TITLE_FACE_COLUMNS - 1) / TITLE_FACE_COLUMNS * pitch;
  check(fits, "the sheet has just the page's faces: run title_bake.py");
  std::set<std::string> seen;
  for (int i = 0; fits && i < TITLE_PEOPLE_COUNT; ++i) {
    const int cell = TITLE_PEOPLE[i].cell;
    if (cell < 0) continue;
    const uint32_t* at = sheet + cell / TITLE_FACE_COLUMNS * pitch * w + cell % TITLE_FACE_COLUMNS * pitch;
    double cover = 0;
    int outside = 0;
    std::set<uint32_t> colours;
    std::string all;
    for (int y = 0; y < pitch; ++y)
      for (int x = 0; x < pitch; ++x) {
        const uint32_t c = at[y * w + x], a = c >> 24;
        cover += a / 255.0;
        if (a > 250) colours.insert(c);
        outside += a && hypot(x + 0.5 - pitch / 2.0, y + 0.5 - pitch / 2.0) > TITLE_FACE / 2.0 + 1;
        all.append((const char*)&c, 4);
      }
    // One avatar is a drum on nothing, of which little more than a third is there.
    check(cover > 0.2 * M_PI * TITLE_FACE * TITLE_FACE / 4, "there is a face in the cell", TITLE_PEOPLE[i].name);
    check(!outside, "a round one", TITLE_PEOPLE[i].name);
    check(colours.size() > 1, "of more than one colour", TITLE_PEOPLE[i].name);
    check(seen.insert(all).second, "of their own", TITLE_PEOPLE[i].name);
  }
  free(sheet);
}

// Person is 340 x 260 about its place (Presented.unity). 15 are what upstream's rows have room for.
static void the_places(void) {
  for (int count = 1; count <= (TITLE_PEOPLE_COUNT > 15 ? TITLE_PEOPLE_COUNT : 15); ++count)
    for (int i = 0; i < count; ++i) {
      float at[2], other[2];
      title_person_at(i, count, at);
      const bool on = 960 + at[0] - 170 >= 0 && 960 + at[0] + 170 <= 1920 && 590 + at[1] - 130 >= 0 && 590 + at[1] + 130 <= 1080;
      if (!on) printf("person %d of %d: %g %g\n", i, count, at[0], at[1]);
      check(on, "everyone is whole on the screen");
      for (int j = 0; j < i; ++j) {
        title_person_at(j, count, other);
        check(fabsf(at[0] - other[0]) >= 340 || fabsf(at[1] - other[1]) >= 260, "nobody is over another");
      }
    }
}

static bool lit(int x, int y) {
  const float* c = (const float*)gfx_soft_pixels() + 3 * (y * OTPV_SCREEN_W + x);
  return c[0] + c[1] + c[2] > 0.02f;
}

static void the_page(OtpvGame* g, const char* dir) {
  std::vector<float> chinese;
  static const Lang ALL[] = {LANG_ZH, LANG_EN, LANG_JA};
  for (const Lang lang : ALL) {
    lang_set(lang);
    g->title.ms = 5500;  // the second page whole, neither before nor after it
    gfx_soft_clear(OTPV_RGB(90, 0, 90));
    text_frame();
    title_draw(g);
    const std::string path = std::string(dir) + "/people_" + lang_code() + ".png";
    check(gfx_soft_save_png(path.c_str()), "the picture is written", path.c_str());
    std::vector<char> theirs(OTPV_SCREEN_W * OTPV_SCREEN_H);
    for (int i = 0; i < TITLE_PEOPLE_COUNT; ++i) {
      float at[2];
      title_person_at(i, TITLE_PEOPLE_COUNT, at);
      const int left = (int)DSX(960 + at[0] - 170), top = (int)DSY(590 + at[1] - 130), name_top = (int)DSY(590 + at[1] + 66);
      int face = 0, from = 170, to = -1;
      for (int y = 0; y < 131; ++y)
        for (int x = 0; x < 170; ++x) {
          if (top + y < 0 || top + y >= OTPV_SCREEN_H) continue;
          theirs[(top + y) * OTPV_SCREEN_W + left + x] = 1;
          if (!lit(left + x, top + y)) continue;
          if (top + y < name_top) ++face;
          else from = x < from ? x : from, to = x > to ? x : to;
        }
      const float width = text_width_in(GFX_FONT_UI, 32, TITLE_PEOPLE[i].name);
      const float shown = 0.5f * (width > 340 ? 340 : width);
      check(TITLE_PEOPLE[i].cell < 0 || face > 500, "the face is seen", TITLE_PEOPLE[i].name);
      check(to >= 0 && fabsf((float)(to - from + 1) - shown) < 6, "and all of the name", TITLE_PEOPLE[i].name);
    }
    int stray = 0;  // below the caption
    for (int y = (int)DSY(330); y < OTPV_SCREEN_H; ++y)
      for (int x = 0; x < OTPV_SCREEN_W; ++x) stray += lit(x, y) && !theirs[y * OTPV_SCREEN_W + x];
    check(!stray, "nothing is anywhere else", lang_code());
    const float* all = (const float*)gfx_soft_pixels();
    const std::vector<float> people(all + 3 * OTPV_SCREEN_W * (int)DSY(330), all + 3 * OTPV_SCREEN_W * OTPV_SCREEN_H);
    if (chinese.empty()) chinese = people;
    check(people == chinese, "they look the same in every language", lang_code());
  }
}

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  static OtpvGame g;
  skin_set_root(argv[2]);
  const std::string fonts = argv[3];
  gfx_font_load(GFX_FONT_UI, (fonts + "/ui.ttf").c_str());
  gfx_font_load(GFX_FONT_TITLE, (fonts + "/title.ttf").c_str());
  gfx_font_load(GFX_FONT_ZH, (fonts + "/zh.ttf").c_str());
  ui_font_load_table((fonts + "/faces.bin").c_str());
  the_list(argv[4]);
  the_faces();
  the_places();
  for (const auto& p : TITLE_PEOPLE)
    for (const unsigned char* s = (const unsigned char*)p.name; *s;) {
      const int more = *s < 0x80 ? 0 : *s < 0xE0 ? 1 : *s < 0xF0 ? 2 : 3;
      uint32_t c = more ? *s & (0x3F >> more) : *s;
      ++s;
      for (int i = 0; i < more; ++i) c = c << 6 | (*s++ & 0x3F);
      check(ui_font_has(GFX_FONT_UI, c), "the font has every character", p.name);
    }
  g.screen = OTPV_SCREEN_TITLE;
  g.title.step = 1 << 20;  // it is ready
  the_page(&g, argv[1]);
  text_free();
  skin_shutdown();
  printf(s_fail ? "title people: FAILED\n" : "title people: ok\n");
  return s_fail;
}
