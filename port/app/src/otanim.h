#ifndef OTPV_OTANIM_H
#define OTPV_OTANIM_H

// Reader/renderer for the game's .otanim stage animations (format documented by
// OuRustTaiko/src/backdrop.rs). One file is loaded per clip: the caller names the clip it wants
// ("normal" for the header/scene/footer, "rig" for a dancer), which keeps the big files small in RAM.

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Otanim Otanim;

// `dir` is the folder containing the .otanim files, `name` the file stem (e.g. "header/common_0").
// Returns NULL when the file cannot be read or the clip is missing.
Otanim* otanim_load(const char* dir, const char* name, const char* clip_name);
// The same with `n` clips.
Otanim* otanim_load_clips(const char* dir, const char* name, const char* const* clips, int n);
// Several clips of one file (up to OTANIM_CLIPS). It may be called on any thread: the texture is made as it is
// first drawn, and until then otanim_cover can be asked.
// A NULL name is the file's first clip.
#define OTANIM_CLIPS 8
Otanim* otanim_open(const char* path, const char* const* clips, int n);
// All of its clips, in the file's order. `scale` below 1 makes the picture's sides that much smaller. With OTANIM_STEADY
// what moves sideways is stored a little softer, so that it does not flicker as it goes by.
#define OTANIM_MOST_CLIPS 64
enum { OTANIM_HALVED, OTANIM_WHOLE, OTANIM_STEADY };  // the picture is halved already, or it is a player's own file and is not
Otanim* otanim_open_all(const char* path, int picture, float scale);
int otanim_clip_count(const Otanim* a);
const char* otanim_clip_name(const Otanim* a, int clip);
// How many bytes the picture will take, by the file's first ones; 0 for no such file.
uint32_t otanim_picture_bytes(const char* path, int picture);
// Whether nothing can be seen through the clip, as far as a look at some places in some frames tells. Before
// otanim_make_ahead and otanim_make_texture.
int otanim_hides(const Otanim* a, int clip);
// A file from the site (a puchichara): one that does not hold what it says, or more than fits here, is NULL. What it
// has none of has no frames (otanim_clip_frames), but the first clip asked for is the file's first one then.
// `other` is the value, 0..255 each, that its second picture has for one of the first: for otanim_draw_other.
Otanim* otanim_open_site(const char* path, const char* const* clips, int n, const uint8_t other[3][256]);
int otanim_make_texture(Otanim* a);  // now rather than then; 0: it cannot be had
// The same by the thread that opened it, once otanim_cover is not asked any more: where there is room.
void otanim_make_ahead(Otanim* a);
void otanim_free(Otanim* a);

float otanim_fps(const Otanim* a);
int otanim_frame_count(const Otanim* a);

// Draws the clip at `seconds` into `area` (screen pixels). `alpha` scales every part's opacity, `shade` its
// brightness.
void otanim_draw(Otanim* a, double seconds, float area_x, float area_y, float area_w,
                 float area_h, float alpha, float shade);

// The same with one of otanim_open's clips; with `cuts`, only what is within these screen rectangles
// (x0, y0, x1, y1), which do not overlap.
// `area_w` under 0 with the area's right as `area_x`: the other way round.
void otanim_draw_clip(Otanim* a, int clip, double seconds, float area_x, float area_y, float area_w,
                      float area_h, float alpha, float shade, const float (*cuts)[4], int ncuts);
void otanim_draw_other(Otanim* a, int clip, double seconds, float area_x, float area_y, float area_w, float area_h, float alpha);
void otanim_view(const Otanim* a, float* w, float* h);
uint32_t otanim_texture_bytes(const Otanim* a);  // of its pictures, there already or not
int otanim_clip_frames(const Otanim* a, int clip);
int otanim_clip_loop(const Otanim* a, int clip);  // the frame it goes back to at its end, -1: it does not
float otanim_clip_fps(const Otanim* a, int clip);
// Whether it is drawn for a view of 0, 0, w, h.
int otanim_fits(const Otanim* a, float w, float h);
// How opaque (0..255) a frame's normally blended parts are at the middle of each unit of a w x h view,
// rows from the top.
void otanim_cover(const Otanim* a, int clip, int frame, uint8_t* cover, int w, int h);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_OTANIM_H
