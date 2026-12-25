// What is measured of a song's own music, on a thread that nothing waits for: how loud it is (loudness.h) and how far
// its chart is off it (chart_offset.h). Upstream decodes a song whole before it plays and measures it on the way
// (NativeAudioSample, SongLoadingScene.DecodeAudio); here it is decoded as it plays, so this is a second pass over the
// file, and what it finds is kept on the memory card (AudioLevelStore).
#ifndef OTPV_SONG_MEASURE_H
#define OTPV_SONG_MEASURE_H

#include <stdint.h>

#include "loudness.h"
#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MeasureSource {
  void* (*open)(const char* path, int* rate, int* channels);  // NULL: it cannot be decoded
  int (*read)(void* stream, const int16_t** samples);         // the next frames, 0 at the end
  void (*close)(void* stream);
  uint64_t (*spent_us)(void);                                 // what the calling thread has run
  void (*log)(const char* format, ...);
} MeasureSource;

typedef struct {
  const char* path;           // of the music
  const OtpvSongEntry* song;  // whose chart is measured too; NULL: only the loudness is
  int passing;                // the file is another song's soon: nothing of it is kept
} MeasureAsk;

#define MEASURE_ASKS 8  // the most at once

// All of these are the game's thread's, and none of them waits; without a start nothing is ever measured.
void song_measure_start(const char* store_path, const MeasureSource* source);
void song_measure_stop(void);
// In this order from now on. What was asked for before and is not asked for again is left.
void song_measure_ask(const MeasureAsk* asks, int count);
void song_measure_frame(void);  // once a frame: takes what has been found
int song_measure_level(const char* path, AudioLevel* out);  // 0: not known yet
// 0 while it is still to be found; `ms` is what the chart moves by, 0 where the measurement is not sure.
int song_measure_offset(const char* path, float* ms);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SONG_MEASURE_H
