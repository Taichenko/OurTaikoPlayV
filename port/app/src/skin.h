#ifndef OTPV_SKIN_H
#define OTPV_SKIN_H

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

// Points the loader at the skin's "Graphics" folder (e.g. "app0:/data/skin" on the Vita or
// "ref/OurTaikoPlay/Assets/OurTaiko/DefaultSkin/Graphics" on the host).
void skin_set_root(const char* root);
const char* skin_root(void);

// Loads (and caches) a picture by its path relative to Graphics, e.g. "game/lane/drum.png".
// Returns NULL when the file is missing or cannot be decoded.
GfxTexture* skin_get(const char* rel);

// Has the picture read and decoded on pictures.h's thread, for a skin_get that does not wait: 1 once it is
// there (or cannot be). Ask again every frame; with too many on their way a call does nothing.
int skin_want(const char* rel);

// Frees every cached picture whose path starts with `prefix` (memory optimisation when leaving
// a screen: e.g. the 3 MB song-select backdrop).
void skin_evict(const char* prefix);

void skin_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SKIN_H
