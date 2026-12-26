// Two ghost battles on end as the console plays them: the pictures out of a pictures.pak, read by the threads, and none
// waited for (skin_patient). What a frame that people see asks for has to be read already, or it is not drawn.
//
//   ghost_pictures_test <folder> <skin> <stage> <fonts> <screens.txt>
//
// Environment, to look closer: PACE=<us a frame takes at least, of which there are 60 a second then>, SLOW=<us a thread takes for a KB of pixels at least>,
// SHOTS=<frames between two pictures of the screen>.
#include <ftw.h>
#include <unistd.h>
#include <zlib.h>

#include "play_test.h"
#include "../src/second_demo.h"
extern void gfx_soft_clear(uint32_t color);
extern int gfx_soft_save_png(const char* path);
extern void gfx_soft_idle(int on);
void stage_set_root(const char* root);

// ---------------------------------------------------------------- the pack, as pack_pictures.py makes it
typedef struct { char* name; void* data; uLong size; int w, h; } Packed;
static Packed s_items[4096];
static int s_item_count;
static size_t s_root;  // the length of the skin's path

static void* read_file(const char* path, long* size) {
  FILE* f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  *size = ftell(f);
  fseek(f, 0, SEEK_SET);
  void* data = malloc((size_t)*size + 1);
  if (fread(data, 1, (size_t)*size, f) != (size_t)*size) *size = 0;
  ((char*)data)[*size] = 0;
  fclose(f);
  return data;
}
static void item(const char* name, void* data, uLong size, int w, int h) { s_items[s_item_count++] = (Packed){strdup(name), data, size, w, h}; }
static int found(const char* path, const struct stat* st, int type, struct FTW* at) {
  (void)st; (void)at;
  const char* const rel = path + s_root + 1;
  if (type != FTW_F || !strstr(path, ".png") || !strncmp(rel, "dan_", 4) || s_item_count >= 4000) return 0;
  long size;
  int w, h;
  void* const file = read_file(path, &size);
  uint32_t* const px = file ? pictures_decode(file, (int)size, &w, &h) : NULL;
  free(file);
  if (px) item(rel, px, (uLong)w * (uLong)h * 4, w, h);
  return 0;
}
static int by_name(const void* a, const void* b) { return strcmp(((const Packed*)a)->name, ((const Packed*)b)->name); }
static void pack_skin(const char* skin, const char* lists, const char* to) {
  s_root = strlen(skin);
  nftw(skin, found, 16, FTW_PHYS);
  const int pictures = s_item_count;
  qsort(s_items, (size_t)pictures, sizeof *s_items, by_name);
  long size = 0;
  char* const text = (char*)read_file(lists, &size);
  if (!text) { printf("cannot read %s\n", lists); exit(2); }
  int begun = pictures;
  for (char *save, *line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
    char screen[40] = "@", rel[160];
    if (sscanf(line, "%30s %159s", screen + 1, rel) != 2) continue;
    if (!bsearch(&(Packed){.name = rel}, s_items, (size_t)pictures, sizeof *s_items, by_name)) continue;
    for (begun = pictures; begun < s_item_count && strcmp(s_items[begun].name, screen); ++begun) {}
    if (begun == s_item_count) item(screen, calloc(1, 65536), 0, 0, 0);
    Packed* const list = &s_items[begun];
    list->size += (uLong)sprintf((char*)list->data + list->size, "%s%s", list->size ? "\n" : "", rel);
  }
  free(text);
  qsort(s_items, (size_t)s_item_count, sizeof *s_items, by_name);
  FILE* f = fopen(to, "wb");
  if (!f) { printf("cannot write %s\n", to); exit(2); }
  uint32_t names = 0;
  for (int i = 0; i < s_item_count; ++i) names += (uint32_t)strlen(s_items[i].name) + 1;
  uint32_t at = 20 + 24 * (uint32_t)s_item_count + names, name = 0;
  uint32_t* const table = (uint32_t*)calloc((size_t)s_item_count, 24);
  fseek(f, (long)at, SEEK_SET);
  for (int i = 0; i < s_item_count; ++i) {
    z_stream z = {0};
    deflateInit2(&z, 1, Z_DEFLATED, -15, 9, Z_DEFAULT_STRATEGY);
    const uLong most = deflateBound(&z, s_items[i].size);
    Bytef* const out = (Bytef*)malloc(most);
    z.next_in = (Bytef*)s_items[i].data; z.avail_in = (uInt)s_items[i].size;
    z.next_out = out; z.avail_out = (uInt)most;
    deflate(&z, Z_FINISH);
    fwrite(out, 1, z.total_out, f);
    const uint32_t row[6] = {name, at, (uint32_t)z.total_out, (uint32_t)s_items[i].size, (uint32_t)s_items[i].w | (uint32_t)s_items[i].h << 16, 0};
    memcpy(&table[6 * i], row, 24);
    at += (uint32_t)z.total_out;
    name += (uint32_t)strlen(s_items[i].name) + 1;
    deflateEnd(&z);
    free(out);
    free(s_items[i].data);
  }
  const uint32_t head[4] = {1, (uint32_t)s_item_count, names, at};
  fseek(f, 0, SEEK_SET);
  fwrite("OTPP", 1, 4, f);
  fwrite(head, 4, 4, f);
  fwrite(table, 24, (size_t)s_item_count, f);
  for (int i = 0; i < s_item_count; ++i) fwrite(s_items[i].name, 1, strlen(s_items[i].name) + 1, f);
  fclose(f);
  free(table);
}

// ---------------------------------------------------------------- what is cut from the sheets is empty
static void trims_are_empty(const char* skin) {
  static const Pictures SHEETS[] = {{"game/gogo_time/fire.png", 0}, {"game/hit_effect/outer_good.png", 0}, {"game/hit_effect/outer_ok.png", 0},
                                    {"game/hit_effect/outer_good_big.png", 0}, {"game/hit_effect/outer_ok_big.png", 0},
                                    {"game/gogo_time/explosion/explosion_%d.png", 30}, {"game/gauge/tamashii_fire/%d.png", 8},
                                    {"game/kusudama/kusudama/%d.png", 5}};
  int sheets = 0, trims = 0, lost = 0, uneven = 0;
  for (size_t i = 0; i < sizeof SHEETS / sizeof *SHEETS; ++i)
    for (int n = 0; n < (SHEETS[i].count ? SHEETS[i].count : 1); ++n) {
      char rel[96], path[600];
      const char* const cell = strstr(SHEETS[i].path, "%d");
      if (cell) snprintf(rel, sizeof rel, "%.*s%d%s", (int)(cell - SHEETS[i].path), SHEETS[i].path, n, cell + 2);
      else snprintf(rel, sizeof rel, "%s", SHEETS[i].path);
      snprintf(path, sizeof path, "%s/%s", skin, rel);
      long size;
      int w = 0, h = 0;
      void* const file = read_file(path, &size);
      uint32_t* const px = file ? pictures_decode(file, (int)size, &w, &h) : NULL;
      free(file);
      const SkinTrim* const t = skin_trim(rel);
      ++sheets;
      if (!px || !t) { free(px); continue; }
      ++trims;
      uneven += w % t->cell_w || h % t->cell_h;
      for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
          const int cx = x % t->cell_w, cy = y % t->cell_h;
          const int in = cx >= t->x && cx < t->x + t->w && cy >= t->y && cy < t->y + t->h;
          lost += !in && px[y * w + x] >> 24;
        }
      free(px);
    }
  want("sheets that are kept without their borders", trims, sheets);
  want("of which the cells do not fill the sheet", uneven, 0);
  want("texels cut that show something", lost, 0);
}

// ---------------------------------------------------------------- the battles
static float s_step = 1.0f / 30;
static int s_pace = 3000, s_shots, s_frames, s_unread, s_late;
static char s_which[16] = "";
static uint64_t now_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static void frame(uint32_t pressed) {
  static uint64_t next;
  const uint64_t at = now_us();
  if (next > at) usleep((useconds_t)(next - at));
  next = (next > at ? next : at) + (uint64_t)s_pace;
  game_update(&g, s_step, 0, 0, pressed);
  if (g.screen == OTPV_SCREEN_PLAY) p1->auto_play = 1;
  game_prepare(&g);
  skin_frame();
  text_frame();
  const int shot = s_shots && ++s_frames % s_shots == 0;
  gfx_soft_idle(!shot);
  if (shot) gfx_soft_clear(OTPV_RGB(0, 0, 0));
  game_render(&g);
  const char* last;
  const int unread = skin_unexpected(&last), ms = (int)(g.screen == OTPV_SCREEN_RESULT ? g.res_ms : g.song_ms);
  if (unread && !game_still(&g)) {
    printf("     %s, screen %d at %d ms: %d pictures nobody has read, such as %s\n", s_which, (int)g.screen, ms, unread, last);
    s_unread += unread;
  }
  skin_drawn(game_still(&g), (int)g.screen, ms);
  for (const SkinLate* l; (l = skin_late()); s_late += l->frames)
    printf("     %s, screen %d at %d ms: %d frames without %s\n", s_which, l->screen, l->ms, l->frames, l->rel);
  if (shot) {
    char path[600];
    snprintf(path, sizeof path, "%s/%s_%05d_s%d.png", s_dir, s_which, s_frames, (int)g.screen);
    gfx_soft_save_png(path);
  }
}
static void frames(int n) { while (n-- > 0) frame(0); }
static void until(OtpvScreen screen, int most) {
  for (int i = 0; i < most && !(g.screen == screen && !g.cover); ++i) frame(0);
  if (g.screen != screen) { printf("FAIL %s: never on screen %d, still on %d\n", s_which, (int)screen, (int)g.screen); s_fail = 1; }
}
static void battle(int n) {
  snprintf(s_which, sizeof s_which, "battle %d", n);
  want("a battle begins", battle_demo(&g), 1);
  until(OTPV_SCREEN_PLAY, 2000);
  int kusudama = 0, gogo = 0, balloon = 0, full = 0;
  for (int i = 0; i < 6000 && g.screen == OTPV_SCREEN_PLAY; ++i) {
    frame(0);
    kusudama |= g.kusudama_active;
    gogo |= p1->gogo_active;
    balloon |= p1->is_balloon_active;
    full |= g.ending_active;
  }
  want("it had a kusudama, a balloon, GOGO and its ending", kusudama + balloon + gogo + full, 4);
  until(OTPV_SCREEN_RESULT, 600);
  frames((int)(15 / s_step));
  frame(OTPV_BTN_RIGHT);  // the judge details
  frames(60);
  frame(OTPV_BTN_LEFT);
  frames(60);
  frame(OTPV_BTN_CIRCLE);
  until(OTPV_SCREEN_GHOST_SELECT, 600);
  frames(120);  // the two scores
}

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  setvbuf(stdout, NULL, _IOLBF, BUFSIZ);
  s_dir = argv[1];
  if (getenv("PACE")) s_pace = atoi(getenv("PACE")), s_step = 1.0f / 60;
  if (getenv("SHOTS")) s_shots = atoi(getenv("SHOTS"));
  if (getenv("SLOW")) skin_slow(atoi(getenv("SLOW")));
  trims_are_empty(argv[2]);

  char path[600], skin[600];
  snprintf(skin, sizeof skin, "%s/skin", s_dir);
  mkdir(skin, 0777);
  snprintf(path, sizeof path, "%s/pictures.pak", skin);
  pack_skin(argv[2], argv[5], path);
  skin_set_root(skin); don3d_set_root(argv[2]); stage_set_root(argv[3]);
  snprintf(path, sizeof path, "%s/ui.ttf", argv[4]); gfx_font_load(GFX_FONT_UI, path);
  snprintf(path, sizeof path, "%s/title.ttf", argv[4]); gfx_font_load(GFX_FONT_TITLE, path);
  snprintf(path, sizeof path, "%s/zh.ttf", argv[4]); gfx_font_load(GFX_FONT_ZH, path);
  snprintf(path, sizeof path, "%s/faces.bin", argv[4]); ui_font_load_table(path);

  snprintf(path, sizeof path, "%s/ghost.tja", s_dir);
  FILE* f = fopen(path, "wb");
  if (!f) { printf("cannot write %s\n", path); return 2; }
  fputs("TITLE:Ghost\nSUBTITLE:--sub\nBPM:240\nOFFSET:0\nCOURSE:Oni\nLEVEL:9\nBALLOON:5,20\n#START\n"
        "1212121212121212,\n#GOGOSTART\n3434,\n5008,\n6008,\n1111,\n#GOGOEND\n7008,\n1212121212121212,\n9008,\n"
        "1212121212121212,\n#END\n", f);
  fclose(f);
  game_init(&g, s_dir, NULL, NULL, (OtpvCallbacks){act, NULL});
  g.settings.drum_pad = 1;
  skin_patient(1);
  switch_scene(&g, OTPV_SCREEN_GHOST_SELECT);
  snprintf(s_which, sizeof s_which, "before");
  until(OTPV_SCREEN_GHOST_SELECT, 600);
  frames(30);
  s_unread = s_late = 0;  // of Entry, which this has not begun as the title does
  battle(1);
  battle(2);
  want("pictures wanted in a frame that nobody had read ahead", s_unread, 0);
  printf("     %d frames without a picture at %d us a frame\n", s_late, s_pace);
  game_fini(&g);
  return s_fail;
}
