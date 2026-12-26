#include "song_ahead.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "pictures.h"
#include "threads_vita.h"

static struct {
  OtpvSongEntry song;
  ChartAsk asks[2];
  int with_lyrics, server;
  char lyrics[256], background[256];
  SongAhead made;
  pthread_t thread;
  int begun, ready;
} s_next;

static int read_chart(const OtpvSongEntry* song, ChartAsk ask, OtpvLoadedChart* out) {
  return ask.side < 0 ? songlib_load_chart(song, ask.course, out) : songlib_load_side(song, ask.course, ask.side, out);
}

static void read_song(const OtpvSongEntry* song, const ChartAsk asks[2], int with_lyrics, const char* lyrics, const char* background, SongAhead* out) {
  memset(out, 0, sizeof *out);
  out->has_chart = read_chart(song, asks[0], &out->charts[0]);
  if (out->has_chart && asks[1].course >= 0 && !read_chart(song, asks[1], &out->charts[1])) {
    songlib_free_chart(&out->charts[0]);
    out->has_chart = 0;
  }
  if (!out->has_chart) return;
  if (with_lyrics) out->lyrics = lyrics_load(lyrics ? lyrics : out->charts[0].lyrics);
  stage_picture_read(background ? background : out->charts[0].background, &out->picture);
}

static void* read_main(void* arg) {
  (void)arg;
  thread_be(PRIORITY_PICTURES, CORE_HELPERS);
  read_song(&s_next.song, s_next.asks, s_next.with_lyrics, s_next.server ? s_next.lyrics : NULL, s_next.server ? s_next.background : NULL, &s_next.made);
  __atomic_store_n(&s_next.ready, 1, __ATOMIC_RELEASE);
  return NULL;
}

void song_ahead_begin(const OtpvSongEntry* song, const ChartAsk asks[2], int with_lyrics, const char* lyrics, const char* background) {
  song_ahead_drop();
  if (pictures_are_at_once()) return;
  s_next.song = *song;
  memcpy(s_next.asks, asks, sizeof s_next.asks);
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

const OtpvLoadedChart* song_ahead_chart(int seat) {
  return s_next.begun && song_ahead_ready() && s_next.made.has_chart && s_next.asks[seat].course >= 0 ? &s_next.made.charts[seat] : NULL;
}

void song_ahead_take(const OtpvSongEntry* song, const ChartAsk asks[2], int with_lyrics, const char* lyrics, const char* background, SongAhead* out) {
  if (s_next.begun && !memcmp(s_next.asks, asks, sizeof s_next.asks) && s_next.with_lyrics == with_lyrics && s_next.song.builtin_idx == song->builtin_idx &&
      !strcmp(s_next.song.tja_path, song->tja_path) && !strcmp(s_next.lyrics, lyrics ? lyrics : "") && !strcmp(s_next.background, background ? background : "")) {
    pthread_join(s_next.thread, NULL);
    s_next.begun = 0;
    *out = s_next.made;
    return;
  }
  song_ahead_drop();
  read_song(song, asks, with_lyrics, lyrics, background, out);
}

void song_ahead_drop(void) {
  if (!s_next.begun) return;
  pthread_join(s_next.thread, NULL);
  s_next.begun = 0;
  for (int i = 0; i < 2; ++i) songlib_free_chart(&s_next.made.charts[i]);  // or there is none
  lyrics_free(s_next.made.lyrics);
  stage_picture_free(&s_next.made.picture);
}
