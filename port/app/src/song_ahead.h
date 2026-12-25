// What a song needs of its own files, read behind the shut curtain on a thread: the chart, the lyrics, the picture.
#ifndef OTPV_SONG_AHEAD_H
#define OTPV_SONG_AHEAD_H

#include "lyrics.h"
#include "songlib.h"
#include "stage.h"

// Which chart: a course of the song's list, and the side of it (songlib_load_side), or -1 for the one a play alone has.
typedef struct { int course, side; } ChartAsk;

typedef struct {
  OtpvLoadedChart charts[2];  // the second of a play of two
  int has_chart;  // 0: it cannot be played
  Lyrics* lyrics;
  StagePicture picture;
} SongAhead;

// `lyrics` and `background`: an online song's, NULL for what a song of the device names itself. Without threads
// nothing is begun. asks[1].course is -1 for a play of one.
void song_ahead_begin(const OtpvSongEntry* song, const ChartAsk asks[2], int with_lyrics, const char* lyrics, const char* background);
int song_ahead_ready(void);  // it has been read, or nothing was begun
const OtpvLoadedChart* song_ahead_chart(int seat);  // once ready; NULL without one
// Reads it here if it was not begun for this song and these charts; `out` is the caller's.
void song_ahead_take(const OtpvSongEntry* song, const ChartAsk asks[2], int with_lyrics, const char* lyrics, const char* background, SongAhead* out);
void song_ahead_drop(void);

#endif  // OTPV_SONG_AHEAD_H
