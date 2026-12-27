// A song measured behind the game: what is found, what is kept on the card, and what is left when nobody wants it.
#include "song_measure.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "game.h"
#include "game_parts.h"

static int g_failed;
static void want(const char* what, double got, double wanted, double within) {
  const int ok = fabs(got - wanted) <= within;
  printf("%-60s %.3f, wanted %.3f  %s\n", what, got, wanted, ok ? "ok" : "FAILED");
  if (!ok) g_failed = 1;
}

// ---------------------------------------------------------------- files: a rate, and samples
#define RATE 16000
#define PIECE 500
typedef struct { FILE* f; int16_t piece[PIECE]; } File;
static int s_opened, s_closed, s_reads, s_slow;  // the last: us for each piece
static void* file_open(const char* path, int* rate, int* channels) {
  __atomic_add_fetch(&s_opened, 1, __ATOMIC_SEQ_CST);
  FILE* f = fopen(path, "rb");
  int32_t r;
  if (!f) return __atomic_add_fetch(&s_closed, 1, __ATOMIC_SEQ_CST), NULL;
  if (fread(&r, sizeof r, 1, f) != 1) return fclose(f), __atomic_add_fetch(&s_closed, 1, __ATOMIC_SEQ_CST), NULL;
  File* s = (File*)malloc(sizeof *s);
  s->f = f;
  *rate = r;
  *channels = 1;
  return s;
}
static int file_read(void* stream, const int16_t** samples) {
  File* s = (File*)stream;
  __atomic_add_fetch(&s_reads, 1, __ATOMIC_SEQ_CST);
  const int slow = __atomic_load_n(&s_slow, __ATOMIC_SEQ_CST);
  if (slow) usleep((useconds_t)slow);
  *samples = s->piece;
  return (int)fread(s->piece, sizeof *s->piece, PIECE, s->f);
}
static void file_close(void* stream) {
  fclose(((File*)stream)->f);
  free(stream);
  __atomic_add_fetch(&s_closed, 1, __ATOMIC_SEQ_CST);
}
static uint64_t spent_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
}
static void say(const char* format, ...) {
  va_list args;
  va_start(args, format);
  printf("  | ");
  vprintf(format, args);
  printf("\n");
  va_end(args);
}
static const MeasureSource SOURCE = {file_open, file_read, file_close, spent_us, say};

static uint32_t s_random = 1;
static double chance(void) {
  s_random = s_random * 1664525u + 1013904223u;
  return (s_random >> 8) / 16777216.0;
}

static void sine_file(const char* path, double amplitude, double seconds) {
  FILE* f = fopen(path, "wb");
  const int32_t rate = RATE;
  fwrite(&rate, sizeof rate, 1, f);
  for (int i = 0; i < (int)(seconds * RATE); ++i) {
    const int16_t x = (int16_t)lrint(32768 * amplitude * sin(2 * M_PI * 997 * i / RATE));
    fwrite(&x, sizeof x, 1, f);
  }
  fclose(f);
}

// ClickTrack.cs, a chart with one OFFSET and hits by another.
static const char* const ONI[4] = {"1020100210201002", "1000200010102000", "1012001020010120", "2010102010002010"};
static void click_song(const char* tja, const char* music, double chart_offset, double music_offset) {
  FILE* f = fopen(tja, "w");
  fprintf(f, "TITLE:Click Track\nBPM:150\nWAVE:click.wav\nOFFSET:%g\n\nCOURSE:Oni\nLEVEL:8\n#START\n", chart_offset);
  for (int bar = 0; bar < 16; ++bar) fprintf(f, "%s,\n", ONI[bar % 4]);
  fprintf(f, "#END\n\nCOURSE:Easy\nLEVEL:2\n#START\n");
  for (int bar = 0; bar < 16; ++bar) fprintf(f, "1000100010001000,\n");
  fprintf(f, "#END\n");
  fclose(f);
  static double pcm[30 * RATE];
  for (int i = 0; i < 30 * RATE; ++i) pcm[i] = 0.02 * (2 * chance() - 1);
  for (int bar = 0; bar < 16; ++bar)
    for (int i = 0; i < 16; ++i) {
      if (ONI[bar % 4][i] == '0' && i % 4) continue;
      const int at = (int)rint((-music_offset + bar * 1.6 + i * 0.1) * RATE);
      for (int k = 0; k < RATE / 5; ++k)
        pcm[at + k] += 0.8 * (2 * chance() - 1) * exp(-(double)k / RATE / 0.0003) + 0.8 * sin(2 * M_PI * 90 * k / RATE) * exp(-(double)k / RATE / 0.06);
    }
  f = fopen(music, "wb");
  const int32_t rate = RATE;
  fwrite(&rate, sizeof rate, 1, f);
  for (int i = 0; i < 30 * RATE; ++i) {
    const int16_t x = (int16_t)rint(32767 * fmax(-1, fmin(1, pcm[i])));
    fwrite(&x, sizeof x, 1, f);
  }
  fclose(f);
}

static int offset_within(const char* path, float* ms, int frames) {
  for (int i = 0; i < frames; ++i) {
    song_measure_frame();
    if (song_measure_offset(path, ms)) return 1;
    usleep(5000);
  }
  return 0;
}
static void ask(const char* path, const OtpvSongEntry* song) { song_measure_ask(&(MeasureAsk){.path = path, .song = song}, 1); }
static long size_of(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) return -1;
  fseek(f, 0, SEEK_END);
  const long size = ftell(f);
  fclose(f);
  return size;
}

int main(int argc, char** argv) {
  const char* const dir = argc > 1 ? argv[1] : ".";
  char store[600], levels[600], music[600], tja[600], other[600], hashed[600];
  float ms = 1;
  snprintf(store, sizeof store, "%s/chart_offsets.bin", dir);
  snprintf(levels, sizeof levels, "%s/audio_levels.bin", dir);
  snprintf(music, sizeof music, "%s/click.raw", dir);
  snprintf(tja, sizeof tja, "%s/click.tja", dir);
  snprintf(other, sizeof other, "%s/other.raw", dir);
  snprintf(hashed, sizeof hashed, "%s/0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef.ogg", dir);
  if (strlen(music) > 255 || strlen(hashed) > 255) return 2;
  click_song(tja, music, -1.215, -1.2);
  sine_file(other, 0.25, 60);
  sine_file(hashed, 0.1, 5);
  FILE* f = fopen(levels, "wb");  // what the game kept when songs were evened out: two records of 48 bytes
  for (int i = 0; i < 96; ++i) fputc(i * 37 & 255, f);
  fclose(f);

  want("without a thread there is nothing to wait for", song_measure_offset(music, &ms) && ms == 0, 1, 0);

  // With the setting off nothing is asked for, and neither the card nor a core has work.
  song_measure_start(store, &SOURCE);
  song_measure_ask(&(MeasureAsk){.path = music}, 0);
  for (int i = 0; i < 20; ++i) usleep(5000), song_measure_frame();
  want("nothing asked for, no music is decoded", s_opened, 0, 0);
  want("and nothing is kept", size_of(store), -1, 0);

  // The chart
  static OtpvSongEntry song;
  song.builtin_idx = -1;
  snprintf(song.title, sizeof song.title, "Click Track");
  snprintf(song.tja_path, sizeof song.tja_path, "%s", tja);
  snprintf(song.ogg_path, sizeof song.ogg_path, "%s", music);
  double* times;
  const int notes = songlib_note_times(&song, &times);
  want("the notes of both courses", notes, 4 * (8 + 5 + 8 + 7) + 64, 0);
  double first = 1e9;
  for (int i = 0; i < notes; ++i) first = fmin(first, times[i]);
  want("from the music's start", first, 1.215, 1e-9);
  free(times);
  want("it is not known yet", song_measure_offset(music, &ms), 0, 0);
  ask(music, &song);
  want("then it is", offset_within(music, &ms, 2000), 1, 0);
  want("the chart is moved earlier", ms, -15, 2);
  const float found = ms;
  want("the levels of before are left as they are", size_of(levels), 96, 0);

  // What the game makes of it
  static OtpvGame g;
  settings_defaults(&g.settings);
  g.settings.audio_offset_ms = 5;
  g.settings.judge_offset_ms = 2;
  g.settings.auto_offset = 1;
  g.measure_wait = 0;
  want("the loading does not wait for what is known", wait_for_measure(&g, music, 0), 0, 0);
  want("but for what is not", wait_for_measure(&g, other, 0), 1, 0);
  want("until it is given up", wait_for_measure(&g, other, OTPV_BTN_CROSS) + wait_for_measure(&g, other, 0), 0, 0);
  g.settings.auto_offset = 0;
  g.measure_wait = 0;
  want("nor with the setting off", wait_for_measure(&g, other, 0), 0, 0);
  g.seats[0].played = g.settings;
  g.measured_offset_ms = found;
  want("offset A is on top", game_audio_offset_ms(&g), 5 + found, 1e-4);
  OnlinePlay play = make_play(&g, &g.seats[0], 0);
  want("the record has all of them", play.audio_offset_ms, rint(5 + (double)found) + 2, 0);
  free_play(&play);
  TimingCalibration c;
  calibration_begin(&c, &g.seats[0].played, 40, 6);
  want("what is suggested for A is by A", calibration_recommended(&c, CALIBRATE_AUDIO), 8, 0);
  want("and the setting is the player's", g.settings.audio_offset_ms, 5, 0);

  // The last request counts
  __atomic_store_n(&s_slow, 2000, __ATOMIC_SEQ_CST);
  const int opened = __atomic_load_n(&s_opened, __ATOMIC_SEQ_CST);
  ask(other, &song);
  while (__atomic_load_n(&s_opened, __ATOMIC_SEQ_CST) == opened) usleep(1000), song_measure_frame();
  ask(hashed, &song);
  want("the next is not behind the one left", offset_within(hashed, &ms, 200), 1, 0);
  want("which is not measured", song_measure_offset(other, &ms), 0, 0);
  ask(other, &song);
  while (__atomic_load_n(&s_opened, __ATOMIC_SEQ_CST) == opened + 2) usleep(1000), song_measure_frame();
  ask(other, &song);  // the song chosen is the one that was heard
  ask(other, &song);
  usleep(50000);
  want("one asked for again goes on", __atomic_load_n(&s_opened, __ATOMIC_SEQ_CST), opened + 3, 0);
  song_measure_ask(NULL, 0);
  for (int i = 0; i < 400 && __atomic_load_n(&s_closed, __ATOMIC_SEQ_CST) < opened + 3; ++i) usleep(5000), song_measure_frame();
  want("nothing asked for any more, it is left", __atomic_load_n(&s_closed, __ATOMIC_SEQ_CST), opened + 3, 0);
  ask(other, &song);
  while (__atomic_load_n(&s_opened, __ATOMIC_SEQ_CST) == opened + 3) usleep(1000), song_measure_frame();
  song_measure_stop();
  want("a stop does not wait for it", __atomic_load_n(&s_opened, __ATOMIC_SEQ_CST), __atomic_load_n(&s_closed, __ATOMIC_SEQ_CST), 0);
  __atomic_store_n(&s_slow, 0, __ATOMIC_SEQ_CST);

  // The next run
  f = fopen(store, "ab");
  fwrite("torn", 1, 4, f);  // it ended as one was written
  fclose(f);
  const int reads = s_reads;
  song_measure_start(store, &SOURCE);
  const MeasureAsk both[] = {{music, &song}, {hashed, &song}};
  song_measure_ask(both, 2);
  want("both are known", offset_within(music, &ms, 400), 1, 0);
  want("the same offset", ms, found, 0);
  want("the other's too", offset_within(hashed, &ms, 400) && ms == 0, 1, 0);
  want("without a look at the music", s_reads, reads, 0);

  // Files that change
  click_song(tja, music, -1.19, -1.2);
  ask(music, &song);
  for (int i = 0; i < 400 && (!song_measure_offset(music, &ms) || ms == found); ++i) usleep(5000), song_measure_frame();
  want("a chart with another OFFSET is measured again", ms, 10, 2);
  char none[600];
  snprintf(none, sizeof none, "%s/none.raw", dir);
  ask(none, &song);
  want("a file that is not there holds nothing up", offset_within(none, &ms, 400) && ms == 0, 1, 0);
  song_measure_stop();
  want("whole records are kept", size_of(store), 3 * 32, 0);
  want("and the levels of before still are what they were", size_of(levels), 96, 0);
  puts(g_failed ? "FAILED" : "passed");
  return g_failed;
}
