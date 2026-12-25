#include "song_ahead.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "pictures.h"
#include "threads_vita.h"

static struct {
  OtpvSongEntry song;
  int course, with_lyrics, server;
  char lyrics[256], background[256];
  SongAhead made;
  pthread_t thread;
  int begun, ready;
} s_next;

static void read_song(const OtpvSongEntry* song, int course, int with_lyrics, const char* lyrics, const char* background, SongAhead* out) {
  memset(out, 0, sizeof *out);
  out->has_chart = songlib_load_chart(song, course, &out->chart);
  if (!out->has_chart) return;
  if (with_lyrics) out->lyrics = lyrics_load(lyrics ? lyrics : out->chart.lyrics);
  stage_picture_read(background ? background : out->chart.background, &out->picture);
}

static void* read_main(void* arg) {
  (void)arg;
  thread_be(PRIORITY_PICTURES, CORE_HELPERS);
  read_song(&s_next.song, s_next.course, s_next.with_lyrics, s_next.server ? s_next.lyrics : NULL, s_next.server ? s_next.background : NULL, &s_next.made);
  __atomic_store_n(&s_next.ready, 1, __ATOMIC_RELEASE);
  return NULL;
}

void song_ahead_begin(const OtpvSongEntry* song, int course, int with_lyrics, const char* lyrics, const char* background) {
  song_ahead_drop();
  if (pictures_are_at_once()) return;
  s_next.song = *song;
  s_next.course = course;
  s_next.with_lyrics = with_lyrics;
  s_next.server = lyrics || background;
  strncpy(s_next.lyrics, lyrics ? lyrics : "", sizeof s_next.lyrics - 1);
  strncpy(s_next.background, background ? background : "", sizeof s_next.background - 1);
  s_next.ready = 0;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);
  s_next.begun = !pthread_create(&s_next.thread, &attr, read_main, NULL);
  pthread_attr_destroy(&attr);
}

int song_ahead_ready(void) { return !s_next.begun || __atomic_load_n(&s_next.ready, __ATOMIC_ACQUIRE); }

const OtpvLoadedChart* song_ahead_chart(void) { return s_next.begun && song_ahead_ready() && s_next.made.has_chart ? &s_next.made.chart : NULL; }

void song_ahead_take(const OtpvSongEntry* song, int course, int with_lyrics, const char* lyrics, const char* background, SongAhead* out) {
  if (s_next.begun && s_next.course == course && s_next.with_lyrics == with_lyrics && s_next.song.builtin_idx == song->builtin_idx &&
      !strcmp(s_next.song.tja_path, song->tja_path) && !strcmp(s_next.lyrics, lyrics ? lyrics : "") && !strcmp(s_next.background, background ? background : "")) {
    pthread_join(s_next.thread, NULL);
    s_next.begun = 0;
    *out = s_next.made;
    return;
  }
  song_ahead_drop();
  read_song(song, course, with_lyrics, lyrics, background, out);
}

void song_ahead_drop(void) {
  if (!s_next.begun) return;
  pthread_join(s_next.thread, NULL);
  s_next.begun = 0;
  if (s_next.made.has_chart) songlib_free_chart(&s_next.made.chart);
  lyrics_free(s_next.made.lyrics);
  stage_picture_free(&s_next.made.picture);
}
