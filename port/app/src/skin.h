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

// Some sheets are kept without what is empty around each of their pictures: of a cell of cell_w x cell_h only the w x h at
// (x, y), side by side as the cells were. NULL: the picture is as in the skin.
typedef struct { short cell_w, cell_h, x, y, w, h; } SkinTrim;
const SkinTrim* skin_trim(const char* rel);

// The same outside of the cache: for the caller to free.
GfxTexture* skin_load(const char* rel);

// Has the picture read and decoded on another thread, for a skin_get that does not wait: 1 once it is there
// (or cannot be). Ask again every frame; one a frame becomes ready.
int skin_want(const char* rel);
// The next screen is `screen`: what it begins with (pack_pictures.py's lists) is decoded on the threads from
// now on. NULL: it has begun.
void skin_expect(const char* screen);
// Of what skin_expect asked for, takes in what the threads have made textures of, and makes some itself where they had no
// room, for 10 ms or so: 0 once none is left, 1 while the threads have some, 2 when it could go on. Call it every frame while there is time before the screen begins.
int skin_settle(void);
// This one is about to be shown too: it is decoded after those, and forgotten when another screen is next.
void skin_expect_too(const char* rel);
// Where nothing moves, the game's thread decodes one of what no thread has come to yet: the last, and a small one. 0: none.
int skin_help(void);
// Whether skin_get would neither read nor wait.
int skin_ready(const char* rel);
void skin_frame(void);  // once a frame
// From then on, with the threads, skin_get never reads: it asks for a picture that is not there yet and returns NULL, and
// the picture comes some frames later rather than all the frames.
int skin_patient(int on);  // returns what it was
int skin_missing(void);  // how many times that was since it was last asked: once none in a frame, the screen is whole
int skin_unexpected(const char** last);  // how many pictures no list had since the last call, and one of them
// The account of what was therefore not drawn, for the log. skin_drawn ends a frame, `unseen` when a cover was shut in front of
// it; skin_late gives a picture once it is not waited for any more, NULL without one: ask until then.
typedef struct {
  char rel[96];
  int frames;       // that people saw without it
  int screen, ms;   // where the first of them was
} SkinLate;
void skin_drawn(int unseen, int screen, int ms);
const SkinLate* skin_late(void);

// Frees every cached picture whose path starts with `prefix` (memory optimisation when leaving
// a screen: e.g. the 3 MB song-select backdrop).
void skin_evict(const char* prefix);
#ifndef __vita__
int skin_cached(const char* prefix);  // how many of those take memory, for the tests
void skin_slow(int us_per_kb);        // the threads take at least that long for a picture's pixels, as the console's do
#endif

void skin_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SKIN_H
