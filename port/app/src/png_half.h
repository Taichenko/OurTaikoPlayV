// A PNG that comes in pieces, given out row by row at half its size: a backdrop's picture is up to 5762 x 2440, 54 MB
// in memory, of which this holds two rows. What it reads is untrusted.
#ifndef OTPV_PNG_HALF_H
#define OTPV_PNG_HALF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The first row comes after `begin`, which is told the size, and where in it the picture ends: a picture with an odd
// side ends in the middle of its last pixel. Each returns 0 to give up.
typedef struct {
  int (*begin)(void* user, int w, int h, float ends_x, float ends_y);
  int (*row)(void* user, const uint32_t* px);  // w of OTPV_RGBA
  void* user;
} PngHalfSink;

typedef struct PngHalf PngHalf;
// Of a picture with a side above 2 * `most` a third, a quarter and so on. NULL without memory.
PngHalf* png_half_new(int most, const PngHalfSink* sink);
int png_half_feed(PngHalf* p, const void* data, size_t n);  // 0: it cannot be read (8 bits a channel, not interlaced)
int png_half_whole(const PngHalf* p);                       // every row has come
void png_half_free(PngHalf* p);
// The size it would come in, from the first 26 bytes of the file; 0 for no such picture.
int png_half_size(const uint8_t head[26], int most, int* w, int* h);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PNG_HALF_H
