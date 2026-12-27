// The skin's pictures in one file (port/tools/pack_pictures.py): on a memory card opening a file takes longer
// than reading a small one, and a screen has up to a hundred. Any thread can read.
#ifndef OTPV_PACK_H
#define OTPV_PACK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int pack_open(const char* path);  // 0: there is none
int pack_is_open(void);
int pack_has(const char* name);
int pack_pixels(const char* name);  // how many it has, 0 for no picture
// The picture as w x h of OTPV_RGBA, for the caller to free; NULL when it is not in there or cannot be read.
uint32_t* pack_picture(const char* name, int* w, int* h);
// The names a screen begins with, a line each, for the caller to free; NULL without such a list.
char* pack_list(const char* screen);
// Brings the file into memory on a thread, bit by bit: from then on nothing is read from the card.
void pack_keep(void);
void pack_close(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PACK_H
