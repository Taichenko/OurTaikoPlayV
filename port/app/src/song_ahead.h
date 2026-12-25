// What a song needs of its own files, read behind the shut curtain on a thread: the chart, the lyrics, the picture.
#ifndef OTPV_SONG_AHEAD_H
#define OTPV_SONG_AHEAD_H

#include "lyrics.h"
#include "songlib.h"
#include "stage.h"

typedef struct {
  OtpvLoadedChart chart;
  int has_chart;  // 0: it cannot be played
  Lyrics* lyrics;
  StagePicture picture;
} SongAhead;

// `lyrics` and `background`: an online song's, NULL for what a song of the device names itself. Without threads
// nothing is begun.
void song_ahead_begin(const OtpvSongEntry* song, int course, int with_lyrics, const char* lyrics, const char* background);
int song_ahead_ready(void);  // it has been read, or nothing was begun
const OtpvLoadedChart* song_ahead_chart(void);  // once ready; NULL without one
// Reads it here if it was not begun for this song and course; `out` is the caller's.
void song_ahead_take(const OtpvSongEntry* song, int course, int with_lyrics, const char* lyrics, const char* background, SongAhead* out);
void song_ahead_drop(void);

#endif  // OTPV_SONG_AHEAD_H
