// skin.c's threads against the pack: whatever is asked for in whatever order, every picture is the PNG's.
//   skin_test <staged skin> <folder with its pictures.pak>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/gfx.h"
#include "../src/pack.h"
#include "../src/pictures.h"
#include "../src/skin.h"

static int s_failed, s_seen;

static void check(const char* png_root, const char* rel) {
  char path[600];
  int w = 0, h = 0;
  snprintf(path, sizeof path, "%s/%s", png_root, rel);
  FILE* f = fopen(path, "rb");
  if (!f) { ++s_failed; printf("no %s\n", path); return; }
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  void* data = malloc((size_t)n);
  rewind(f);
  if (fread(data, 1, (size_t)n, f) != (size_t)n) ++s_failed;
  fclose(f);
  uint32_t* want = pictures_decode(data, (int)n, &w, &h);
  free(data);
  int pw = 0, ph = 0;
  uint32_t* have = pack_picture(rel, &pw, &ph);
  // Of a pixel nobody can see the colour matters to filtering, so it is compared as well.
  if (!want || !have || w != pw || h != ph || memcmp(want, have, (size_t)w * (size_t)h * 4)) { ++s_failed; printf("differs: %s\n", rel); }
  free(want);
  free(have);
  ++s_seen;
}

int main(int argc, char** argv) {
  static const char* const SCREENS[] = {"entry", "select", "play", "result", "dan_select", "dan_play", "dan_result"};
  if (argc < 3) return 2;
  skin_set_root(argv[2]);
  if (!pack_is_open()) return 1;
  for (int s = 0; s < 7; ++s) {
    char* list = pack_list(SCREENS[s]);
    if (!list) { ++s_failed; continue; }
    for (char* rel = strtok(list, "\n"); rel; rel = strtok(NULL, "\n")) check(argv[1], rel);
    free(list);
  }
  srand(3);
  int waited = 0;
  for (int round = 0; round < 60; ++round) {
    const char* screen = SCREENS[rand() % 7];
    skin_expect(screen);
    if (rand() % 3) usleep((useconds_t)(rand() % 60000));
    char* list = pack_list(screen);
    int n = 0;
    char* names[400];
    for (char* rel = strtok(list, "\n"); rel && n < 400; rel = strtok(NULL, "\n")) names[n++] = rel;
    for (int k = 0; k < n; ++k) {
      const char* rel = names[rand() % 4 ? k : rand() % n];
      if (rand() % 8 == 0) {
        while (!skin_want(rel)) { skin_frame(); usleep(500); ++waited; }
      }
      skin_frame();
      GfxTexture* t = skin_get(rel);
      if (!t) { ++s_failed; printf("nothing: %s\n", rel); }
      if (rand() % 100 == 0) break;  // left before all of it was asked for
    }
    if (skin_get("no/such.png")) ++s_failed;
    skin_expect(NULL);
    free(list);
    if (rand() % 2) for (const char* const* p = (const char* const[]){"entry/", "song_select/", "game/", "result/", "dan_", "global/", NULL}; *p; ++p) skin_evict(*p);
  }
  skin_shutdown();
  printf("skin: %d pictures as their PNG, %d failed, %d waits\n", s_seen, s_failed, waited);
  return s_failed != 0;
}
