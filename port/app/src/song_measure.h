// How far a song's chart is off its music (chart_offset.h), measured on a thread that nothing waits for, and only where
// the settings ask for it. Upstream decodes a song whole before it plays and measures it on the way (NativeAudioSample,
// SongLoadingScene.DecodeAudio); here it is decoded as it plays, so this is a second pass over the file, and what it
// finds is kept on the memory card. How loud a song is is not measured: MIX_SONG in mixer.h.
#ifndef OTPV_SONG_MEASURE_H
#define OTPV_SONG_MEASURE_H

#include <stdint.h>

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
  const OtpvSongEntry* song;  // whose chart it is
} MeasureAsk;

#define MEASURE_ASKS 8  // the most at once

// All of these are the game's thread's, and none of them waits; without a start nothing is ever measured. The card is
// not read before something is asked for.
void song_measure_start(const char* store_path, const MeasureSource* source);
void song_measure_stop(void);
// In this order from now on. What was asked for before and is not asked for again is left.
void song_measure_ask(const MeasureAsk* asks, int count);
void song_measure_frame(void);  // once a frame: takes what has been found
// 0 while it is still to be found; `ms` is what the chart moves by, 0 where the measurement is not sure.
int song_measure_offset(const char* path, float* ms);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SONG_MEASURE_H
