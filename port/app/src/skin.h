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
GfxTexture* skin_jacket(const char* chart_path);

// Frees every cached picture whose path starts with `prefix` (memory optimisation when leaving
// a screen: e.g. the 3 MB song-select backdrop).
void skin_evict(const char* prefix);

void skin_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SKIN_H
