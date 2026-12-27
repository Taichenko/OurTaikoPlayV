// Song select's wheel (wheel.c) against SongSelectManager / SongSelectScene's rules.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/wheel.h"

static int checks, failures;
#define CHECK(c)                                                   \
  do {                                                             \
    ++checks;                                                      \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)
#define NEAR(a, b) CHECK(fabs((double)(a) - (double)(b)) < 0.01)

static OtpvSongEntry songs[5000];
static OtpvFolder folders[OTPV_MAX_FOLDERS];
static Wheel w;

static int find(int kind, int folder) {
  for (int i = 0; i < w.count; ++i) if (w.boards[i].kind == kind && w.boards[i].folder == folder) return i;
  return -1;
}
static void focus_on(int board, double now) { while (w.focused != board) wheel_navigate(&w, 1, now); }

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

  int* lists = songlib_link_folders(songs, n, folders, 4);
  wheel_reset(&w, songs, folders, 4);
  wheel_load(&w, -1, 0);
  CHECK(w.count == 3 && w.boards[0].kind == WHEEL_FOLDER && w.boards[1].kind == WHEEL_SEARCH && w.boards[2].kind == WHEEL_BACK);
  CHECK(w.focused == 0 && w.boards[1].folder == -1 && w.boards[2].folder == -1);
  CHECK(wheel_folder_songs(&w, 0) == 18 && wheel_folder_songs(&w, 2) == 1);
  NEAR(w.boards[0].open, 0);
  wheel_update(&w, 233);
  NEAR(w.boards[0].open, 1);  // opens at once on loading

  CHECK(wheel_current_folder(&w) == -1);

  // Local: back, search, A, B, two songs; no random board beside sub-folders
  wheel_open_folder(&w, 1000);
  CHECK(w.count == 6 && count_kind(WHEEL_BACK) == 1 && count_kind(WHEEL_SEARCH) == 1 && count_kind(WHEEL_RANDOM) == 0);
  CHECK(w.focused == 0 && wheel_focus(&w)->kind == WHEEL_BACK);
  CHECK(w.boards[1].kind == WHEEL_SEARCH && w.boards[1].folder == 0 && w.boards[2].folder == 1 && w.boards[3].folder == 2 && w.boards[4].kind == WHEEL_SONG);
  // new boards leave the opened folder's slot
  wheel_update(&w, 1000);
  NEAR(w.boards[2].position, 540);
  NEAR(w.boards[4].alpha, 0);
  wheel_update(&w, 1120);
  NEAR(w.boards[2].position, 540 + 2 * 135);
  NEAR(w.boards[2].x, 960 + 2 * 40);

  // navigation: 120 ms cubic out, then the focused board opens after 250 ms
  wheel_navigate(&w, 1, 1500);
  wheel_update(&w, 1999);
  wheel_navigate(&w, 1, 2000);
  CHECK(wheel_scrolling(&w, 2119) && !wheel_scrolling(&w, 2120));
  wheel_update(&w, 2060);
  NEAR(w.boards[2].position, 675 - 135 * (1 - pow(0.5, 3)));
  wheel_update(&w, 2250);
  NEAR(w.boards[2].open, 0);
  wheel_update(&w, 2483);
  NEAR(w.boards[2].open, 1);
  NEAR(w.boards[3].y - w.boards[2].y, 135 + 120);
  CHECK(w.genre == 1 && w.previous_genre == 0);

  // A: 15 songs are back+random before every seventh, and Local's own back boards are gone
  wheel_open_folder(&w, 3000);
  CHECK(w.open_count == 2 && count_kind(WHEEL_BACK) == 3 && count_kind(WHEEL_RANDOM) == 3);
  CHECK(w.count == 15 + 6 + 2 + 2);
  CHECK(w.boards[0].kind == WHEEL_SEARCH && w.boards[1].kind == WHEEL_BACK && w.boards[2].kind == WHEEL_RANDOM && w.boards[10].kind == WHEEL_BACK && w.boards[11].kind == WHEEL_RANDOM);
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
  CHECK(w.open_count == 0 && w.count == 3 && wheel_focus(&w)->folder == 0);

  // closing a board takes over from as far as it had opened
  wheel_load(&w, -1, 10000);
  wheel_update(&w, 10233);
  wheel_navigate(&w, 1, 10300);
  wheel_update(&w, 10300);
  NEAR(w.boards[0].open, 1);
  wheel_update(&w, 10300 + 8 / 0.06 + 1);
  NEAR(w.boards[0].open, 0);

  // the search board of the source; its results stand in for the library until they are cleared
  w.reopen = 1;
  wheel_load(&w, 9, 20000);
  wheel_focus_search(&w, 0, 20000);
  CHECK(wheel_focus(&w)->kind == WHEEL_SEARCH && wheel_focus(&w)->folder == 0);
  const int found[2] = {15, 3};
  OtpvFolder results = {.parent = -1, .search = 1, .songs = found, .song_count = 2};
  wheel_show(&w, &results, 1, 1);
  wheel_load_search(&w, 21000);
  CHECK(w.searching && w.open_count == 1 && count_kind(WHEEL_SONG) == 2);
  CHECK(find(WHEEL_BACK, 0) >= 0 && find(WHEEL_BACK, -1) < 0);
  wheel_close_folder(&w, 21500);
  CHECK(find(WHEEL_BACK, -1) >= 0 && w.boards[0].kind == WHEEL_FOLDER);
  wheel_load_search(&w, 21600);
  int first = -1;
  for (int i = 0; i < w.count && first < 0; ++i) if (w.boards[i].kind == WHEEL_SONG) first = i;
  CHECK(w.boards[first].song == 15 && w.boards[first + 1].song == 3);
  wheel_show(&w, folders, 4, 0);
  w.reopen = 1;
  wheel_load(&w, -1, 22000);
  CHECK(!w.searching && w.open_count == 2 && wheel_current_folder(&w) == 1);

  // a swipe walks the focus row by row, throws the wheel, and a touch stops it
  double now = 30000;
  const int before = w.focused;
  CHECK(!wheel_press(&w));
  wheel_drag_begin(&w, now);
  int walked = 0;
  for (int i = 0; i < 10; ++i) {
    now += 16;
    wheel_drag(&w, 0.3, now);
    walked += wheel_swipe(&w, now);
    wheel_update(&w, now);
  }
  CHECK(walked == 3 && w.focused == (before + 3) % w.count && wheel_swiping(&w));
  wheel_release(&w, now);
  CHECK(wheel_swiping(&w) && w.swipe.velocity > 0);
  for (int i = 0; i < 10; ++i) { now += 16; walked += wheel_swipe(&w, now); wheel_update(&w, now); }
  CHECK(walked > 3 && wheel_press(&w));
  CHECK(!w.swipe.velocity);
  wheel_release(&w, now);
  for (int i = 0; i < 60; ++i) { now += 16; wheel_swipe(&w, now); wheel_update(&w, now); }
  CHECK(!wheel_swiping(&w) && !w.swipe.layout);
  NEAR(w.boards[w.focused].position, 540);

  // more songs come while the wheel is up, and it stays on its board
  focus_on(find(WHEEL_FOLDER, 2), now);
  static OtpvFolder more[7];
  memcpy(more, folders, sizeof folders[0] * 4);
  static int many[3800];
  for (int i = 0; i < 3800; ++i) { songs[n + i].folder = 5 + i % 2; songs[n + i].server = 1; many[i / 2 + i % 2 * 1900] = n + i; }
  more[4] = (OtpvFolder){.parent = -1, .genre = 10};
  more[5] = (OtpvFolder){.parent = 4, .genre = 1, .songs = many, .song_count = 1900};
  more[6] = (OtpvFolder){.parent = 4, .genre = 2, .songs = many + 1900, .song_count = 1900};
  wheel_extend(&w, songs, more, 7, now);
  CHECK(wheel_focus(&w)->kind == WHEEL_FOLDER && wheel_focus(&w)->folder == 2);
  CHECK(find(WHEEL_FOLDER, 4) >= 0 && wheel_folder_songs(&w, 4) == 3800);
  w.reopen = 6;
  wheel_load(&w, n + 3799, now);
  CHECK(wheel_current_folder(&w) == 6 && wheel_focus(&w)->song == n + 3799 && count_kind(WHEEL_SONG) == 1900);
  for (int i = 0; i < 400; ++i) { wheel_navigate(&w, 7, now); wheel_update(&w, now += 16); }
  CHECK(w.near_count > 0 && w.near_count <= 2 * WHEEL_NEAR + 1);

  // a skip is seven boards, or as many as there are on that side of a small wheel
  int from = w.focused;
  wheel_skip(&w, 1, now);
  CHECK(w.focused == (from + 7) % w.count && wheel_scrolling(&w, now + 119));
  wheel_skip(&w, -1, now);
  CHECK(w.focused == from);
  static const int SKIPS[][2] = {{1, 0}, {2, 1}, {3, 1}, {4, 1}, {5, 2}, {7, 3}, {8, 3}, {14, 6}, {15, 7}, {16, 7}};
  const int all = w.count;
  for (int i = 0; i < (int)(sizeof SKIPS / sizeof *SKIPS); ++i) {
    w.count = SKIPS[i][0];
    w.focused = 0;
    wheel_skip(&w, 1, now);
    CHECK(w.focused == SKIPS[i][1]);
    wheel_skip(&w, -1, now);
    CHECK(w.focused == 0);
  }
  w.count = 0;
  wheel_skip(&w, 1, now);
  w.count = all;

  // a room's round: the servers' folders only, whichever the player opens or searches
  wheel_reset(&w, songs, more, 7);
  w.first_folder = 4;
  wheel_load(&w, -1, now);
  CHECK(w.count == 3 && w.boards[0].folder == 4 && w.boards[1].kind == WHEEL_SEARCH && w.boards[2].kind == WHEEL_BACK);
  w.reopen = 6;
  wheel_load(&w, n + 1, now);
  CHECK(wheel_current_folder(&w) == 6 && wheel_focus(&w)->song == n + 1);
  // the draw's boards, of which two may be one song; the folder comes back with the next select
  wheel_show_songs(&w, (const int[]){3, -1, 3}, 3, now);
  CHECK(w.count == 3 && !w.open_count && w.focused == 0 && wheel_current_folder(&w) == -1);
  CHECK(w.boards[0].kind == WHEEL_SONG && w.boards[1].kind == WHEEL_RANDOM && w.boards[2].song == 3 && w.boards[2].ordinal == 2);
  wheel_navigate(&w, 1, now);
  wheel_reveal(&w, n + 2, now);
  CHECK(w.count == 3 && w.focused == 1 && wheel_focus(&w)->kind == WHEEL_SONG && wheel_focus(&w)->song == n + 2 && wheel_focus(&w)->ordinal == 1);
  wheel_show_songs(&w, NULL, 0, now);
  CHECK(w.count == 3);
  wheel_load(&w, n + 1, now);
  CHECK(wheel_current_folder(&w) == 6 && wheel_focus(&w)->song == n + 1);
  wheel_show(&w, more, 7, 1);  // what a search found is told by its own folders
  CHECK(!w.first_folder);
  free(lists);

  printf("wheel_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
