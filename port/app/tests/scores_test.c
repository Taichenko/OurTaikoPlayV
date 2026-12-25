// The device's own bests: raised at once, in the files a little later, and all there for who reads them next.
//   scores_test <empty folder>
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/songlib.h"

enum { SONGS = 3900, COURSES = 4 };
static OtpvSongEntry *g_songs, *g_read;

static void* writer(void* unused) {
  songlib_write_scores(unused);
  return NULL;
}

static uint64_t key_of(int song, int course) { return (uint64_t)(song * COURSES + course + 1) * 0x9E3779B97F4A7C15ull; }
static OtpvSongEntry* library(void) {
  OtpvSongEntry* s = (OtpvSongEntry*)calloc(SONGS, sizeof *s);
  assert(s);
  for (int i = 0; i < SONGS; ++i) {
    s[i].num_courses = COURSES;
    for (int c = 0; c < COURSES; ++c) s[i].courses[c].score_key = key_of(i, c);
  }
  return s;
}
static void read_again(const char* path) {
  free(g_read);
  g_read = library();
  songlib_load_scores(path, g_read, SONGS);
}
static void same_everywhere(void) {
  for (int i = 0; i < SONGS; ++i)
    for (int c = 0; c < COURSES; ++c) {
      const OtpvCourseInfo *a = &g_songs[i].courses[c], *b = &g_read[i].courses[c];
      assert(a->best_score == b->best_score && a->best_crown == b->best_crown && a->best_rank == b->best_rank && a->has_counts == b->has_counts);
      assert(!memcmp(a->best_counts, b->best_counts, sizeof a->best_counts));
    }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  char path[600];
  snprintf(path, sizeof path, "%s/scores.bin", argv[1]);
  songlib_prepare();
  g_songs = library();
  read_again(path);  // no file yet
  same_everywhere();

  const int first[4] = {100, 5, 1, 30}, worse[4] = {90, 10, 6, 20}, better[4] = {106, 0, 0, 40};
  songlib_save_score(path, &g_songs[7], 3, 900000, 1, 5, first);
  assert(g_songs[7].courses[3].best_score == 900000);  // before any file
  FILE* f = fopen(path, "rb");
  assert(!f);
  read_again(path);  // writes it first
  same_everywhere();
  songlib_save_score(path, &g_songs[7], 3, 800000, 2, 4, worse);  // a better crown, but the counts stay
  assert(g_songs[7].courses[3].best_score == 900000 && g_songs[7].courses[3].best_crown == 2 && g_songs[7].courses[3].best_counts[0] == 100);
  songlib_save_score(path, &g_songs[7], 3, 1000000, 3, 7, better);
  songlib_save_score(path, &g_songs[SONGS - 1], 0, 5, 0, 0, NULL);
  songlib_write_scores(NULL);
  songlib_write_scores(NULL);  // nothing is left
  read_again(path);
  same_everywhere();

  // Another thread writes while plays are saved and read.
  srand(1);
  for (int round = 0; round < 60; ++round) {
    const int counts[4] = {round, 1, 2, 3};
    songlib_save_score(path, &g_songs[rand() % SONGS], rand() % COURSES, 1 + rand() % 1000000, rand() % 4, rand() % 8, counts);
    pthread_t t;
    assert(!pthread_create(&t, NULL, writer, NULL));
    if (round % 3 == 0) {
      read_again(path);
      same_everywhere();
    }
    pthread_join(t, NULL);
  }
  read_again(path);
  same_everywhere();
  free(g_songs);
  free(g_read);
  return 0;
}
