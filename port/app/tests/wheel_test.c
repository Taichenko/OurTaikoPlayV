// Song select's wheel (wheel.c) against SongSelectManager / SongSelectScene's rules.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/wheel.h"

static int checks, failures;
#define CHECK(c)                                                   \
  do {                                                             \
    ++checks;                                                      \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)
#define NEAR(a, b) CHECK(fabs((double)(a) - (double)(b)) < 0.01)

static OtpvSongEntry songs[OTPV_MAX_SONGS];
static OtpvFolder folders[OTPV_MAX_FOLDERS];
static Wheel w;

static int count_kind(int kind) {
  int n = 0;
  for (int i = 0; i < w.count; ++i) n += w.boards[i].kind == kind;
  return n;
}

int main(void) {
  // Local > { A: 15 songs, B: { C: 1 song } }, and two songs in Local itself
  const int parent[4] = {-1, 0, 0, 2}, genre[4] = {0, 1, 2, 8};
  for (int f = 0; f < 4; ++f) { folders[f].parent = parent[f]; folders[f].genre = genre[f]; }
  int n = 0;
  for (int i = 0; i < 15; ++i) { songs[n].folder = 1; songs[n++].genre_frame = 1; }
  songs[n].folder = 3; songs[n++].genre_frame = 8;
  songs[n].folder = 0; songs[n++].genre_frame = 3;
  songs[n].folder = 0; songs[n++].genre_frame = 4;

  wheel_reset(&w, songs, n, folders, 4);
  wheel_load(&w, -1, 0);
  CHECK(w.count == 2 && w.boards[0].kind == WHEEL_FOLDER && w.boards[1].kind == WHEEL_BACK);
  CHECK(w.focused == 0 && w.boards[1].folder == -1);
  CHECK(wheel_folder_songs(&w, 0) == 18 && wheel_folder_songs(&w, 2) == 1);
  NEAR(w.boards[0].open, 0);
  wheel_update(&w, 233);
  NEAR(w.boards[0].open, 1);  // opens at once on loading

  // Local: back, A, B, two songs; no random board beside sub-folders
  wheel_open_folder(&w, 1000);
  CHECK(w.count == 5 && count_kind(WHEEL_BACK) == 1 && count_kind(WHEEL_RANDOM) == 0);
  CHECK(w.focused == 0 && wheel_focus(&w)->kind == WHEEL_BACK);
  CHECK(w.boards[1].folder == 1 && w.boards[2].folder == 2 && w.boards[3].kind == WHEEL_SONG);
  // new boards leave the opened folder's slot
  wheel_update(&w, 1000);
  NEAR(w.boards[2].position, 540);
  NEAR(w.boards[3].alpha, 0);
  wheel_update(&w, 1120);
  NEAR(w.boards[2].position, 540 + 2 * 135);
  NEAR(w.boards[2].x, 960 + 2 * 40);

  // navigation: 120 ms cubic out, then the focused board opens after 250 ms
  wheel_navigate(&w, 1, 2000);
  CHECK(wheel_scrolling(&w, 2119) && !wheel_scrolling(&w, 2120));
  wheel_update(&w, 2060);
  NEAR(w.boards[1].position, 675 - 135 * (1 - pow(0.5, 3)));
  wheel_update(&w, 2250);
  NEAR(w.boards[1].open, 0);
  wheel_update(&w, 2483);
  NEAR(w.boards[1].open, 1);
  NEAR(w.boards[2].y - w.boards[1].y, 135 + 120);
  CHECK(w.genre == 1 && w.previous_genre == 0);

  // A: 15 songs are back+random before every seventh, and Local's own back boards are gone
  wheel_open_folder(&w, 3000);
  CHECK(w.open_count == 2 && count_kind(WHEEL_BACK) == 3 && count_kind(WHEEL_RANDOM) == 3);
  CHECK(w.count == 15 + 6 + 1 + 2);
  CHECK(w.boards[9].kind == WHEEL_BACK && w.boards[10].kind == WHEEL_RANDOM);
  CHECK(wheel_current_folder(&w) == 1);
  // a random draw goes straight to the song
  CHECK(wheel_go_to_song(&w, 9, 4000) && wheel_focus(&w)->song == 9);
  CHECK(!wheel_song_opened(&w, 4482) && wheel_song_opened(&w, 4483));
  wheel_update(&w, 4500);

  // the course panel sends the others away and brings them back
  wheel_enter_courses(&w, 5000);
  wheel_update(&w, 5800);
  for (int i = 0; i < w.count; ++i)
    if (i != w.focused) CHECK(w.boards[i].y < -100 || w.boards[i].y > 1180);
  NEAR(w.boards[(w.focused + 1) % w.count].alpha, 0);
  wheel_exit_courses(&w, 6000);
  wheel_update(&w, 6500);
  NEAR(w.boards[w.focused].position, 540);
  NEAR(w.boards[(w.focused + 1) % w.count].alpha, 1);
  NEAR(w.boards[(w.focused + 1) % w.count].position, 675);

  // closing focuses the folder's board, and reopening the place it was left at
  const int left = w.focused;
  wheel_close_folder(&w, 7000);
  CHECK(w.open_count == 1 && wheel_focus(&w)->kind == WHEEL_FOLDER && wheel_focus(&w)->folder == 1);
  wheel_open_folder(&w, 8000);
  CHECK(w.focused == left && wheel_focus(&w)->song == 9);

  // from the play scene: the folder reopens on the song
  wheel_load(&w, 9, 0);
  CHECK(w.open_count == 2 && wheel_focus(&w)->song == 9);

  // a board outside the open folder closes it on the way
  while (!(wheel_focus(&w)->kind == WHEEL_FOLDER && wheel_focus(&w)->folder == 2)) wheel_navigate(&w, 1, 9000);
  wheel_open_folder(&w, 9500);
  CHECK(w.open_count == 2 && w.open[1] == 2 && count_kind(WHEEL_RANDOM) == 0);
  CHECK(wheel_focus(&w)->kind == WHEEL_BACK && wheel_focus(&w)->folder == 2);
  wheel_close_folder(&w, 9900);
  wheel_close_folder(&w, 9950);
  CHECK(w.open_count == 0 && w.count == 2 && wheel_focus(&w)->folder == 0);

  // closing a board takes over from as far as it had opened
  wheel_load(&w, -1, 10000);
  wheel_update(&w, 10233);
  wheel_navigate(&w, 1, 10300);
  wheel_update(&w, 10300);
  NEAR(w.boards[0].open, 1);
  wheel_update(&w, 10300 + 8 / 0.06 + 1);
  NEAR(w.boards[0].open, 0);

  printf("wheel_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
