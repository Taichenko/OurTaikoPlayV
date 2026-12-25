#ifndef OTPV_SKIN_H
#define OTPV_SKIN_H

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

// Points the loader at the skin's "Graphics" folder, or at one with pack_pictures.py's pictures.pak (e.g. "app0:/data/skin" on the Vita or
// "ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics" on the host).
void skin_set_root(const char* root);
const char* skin_root(void);

// Loads (and caches) a picture by its path relative to Graphics, e.g. "game/lane/drum.png".
// Returns NULL when the file is missing or cannot be decoded.
GfxTexture* skin_get(const char* rel);

// Its w x h pixels, for the caller to free, on any thread.
uint32_t* skin_read(const char* rel, int* w, int* h);

// The same outside of the cache: for the caller to free.
GfxTexture* skin_load(const char* rel);

// Has the picture read and decoded on another thread, for a skin_get that does not wait: 1 once it is there
// (or cannot be). Ask again every frame; one a frame becomes ready.
int skin_want(const char* rel);
// The next screen is `screen`: what it begins with (pack_pictures.py's lists) is decoded on the threads from
// now on. NULL: it has begun.
void skin_expect(const char* screen);
// Of what skin_expect asked for, makes a texture of one that is decoded: 0 once none is left. Call it every
// frame while there is time before the screen begins.
int skin_settle(void);
// This one is about to be shown too: it is decoded after those, and forgotten when another screen is next.
void skin_expect_too(const char* rel);
// Whether skin_get would neither read nor wait.
int skin_ready(const char* rel);
void skin_frame(void);  // once a frame
int skin_unexpected(const char** last);  // how many pictures skin_get has decoded since the last call, and one of them

// Frees every cached picture whose path starts with `prefix` (memory optimisation when leaving
// a screen: e.g. the 3 MB song-select backdrop).
void skin_evict(const char* prefix);

void skin_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SKIN_H
