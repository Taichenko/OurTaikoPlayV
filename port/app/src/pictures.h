// Pictures the game does not carry: songs' covers and account pictures (SongJackets.cs, MultiAvatars.cs,
// Pictures.cs). They are PNG, JPEG or WebP, read and decoded on a thread of its own.
#ifndef OTPV_PICTURES_H
#define OTPV_PICTURES_H

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

void pictures_prepare(void);  // its locks; before the network starts (threads_vita.h)
// The file's picture, its longer side at most `side` pixels, or as a `disc` of that width out of its middle.
// NULL while it is on its way, or when there is none that can be shown; ask again every frame.
GfxTexture* pictures_get(const char* path, int side, int disc);
// `disc` may be this too: what a card of the rooms' scoreboard shows of it (room_play.h), 80 x 96 with round corners.
#define PICTURE_CARD 2
#define PICTURE_CARD_W 80
#define PICTURE_CARD_H 96
// Decodes on the calling thread from now on: the picture is there at once.
void pictures_at_once(void);
int pictures_are_at_once(void);
// A PNG, JPEG or WebP in memory as w x h of OTPV_RGBA, for the caller to free; NULL for anything else.
uint32_t* pictures_decode(const void* data, int size, int* w, int* h);
uint32_t* pictures_decode_within(const void* data, int size, int most, int* w, int* h);  // no side over `most` pixels
int pictures_is_webp(const void* data, int size);
// A chart's own WebP, averaged down as gfx_picture_load does; NULL for anything else.
uint32_t* pictures_webp(const char* path, int* w, int* h);
// Runs `job` on that thread, before the pictures that wait.
void pictures_run(void (*job)(void*), void* arg);
// Lets go of the pictures, which are read again when they are asked for.
void pictures_free(void);
void pictures_stop(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PICTURES_H
