// The frames of an MP3 file, and where its music begins in what they decode to, as BASS has it: a
// decoder is 529 samples late, and what the encoder put before the music is left out where the file
// says how much that is (LAME's tag, iTunes' iTunSMPB, Fraunhofer's VBRI).
#ifndef OTPV_MP3_FILE_H
#define OTPV_MP3_FILE_H

#include <stdint.h>
#include <stdio.h>

#define MP3_FRAME_BYTES 1441
#define MP3_WINDOW 16384

typedef struct {
  FILE* file;
  int version;         // 3: MPEG 1, 2: MPEG 2, 0: MPEG 2.5
  int rate, channels;
  int samples;         // a frame's
  int skip;            // samples before the music
  int64_t total;       // the music's samples as far as the file's head can tell, never 0
  int next;            // the frame mp3_frame gives next
  uint32_t* at;        // where the frames known so far start; the last is where the search goes on
  int known, room;
  uint8_t window[MP3_WINDOW];
  int64_t window_at;
  int window_size;
} Mp3File;

// 0 for a file that is no MP3; the file is then still the caller's. It is read on the go.
int mp3_open(Mp3File* m, FILE* file);
void mp3_close(Mp3File* m);
// The next frame's bytes into `out`, MP3_FRAME_BYTES of room; 0 at the end.
int mp3_frame(Mp3File* m, uint8_t* out);
// Goes on at a frame; to the end when there are not as many.
void mp3_go(Mp3File* m, int frame);

#endif  // OTPV_MP3_FILE_H
