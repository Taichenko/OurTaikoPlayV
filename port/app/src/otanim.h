#ifndef OTPV_OTANIM_H
#define OTPV_OTANIM_H

// Reader/renderer for the game's .otanim stage animations (format documented by
// OuRustTaiko/src/backdrop.rs). One file is loaded per clip: the caller names the clip it wants
// ("normal" for the header/scene/footer, "rig" for a dancer), which keeps the big files small in RAM.

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Otanim Otanim;

// `dir` is the folder containing the .otanim files, `name` the file stem (e.g. "header/common_0").
// Returns NULL when the file cannot be read or the clip is missing.
Otanim* otanim_load(const char* dir, const char* name, const char* clip_name);
void otanim_free(Otanim* a);

float otanim_fps(const Otanim* a);
int otanim_frame_count(const Otanim* a);

// Draws the clip at `seconds` into `area` (screen pixels). `alpha` scales every part's opacity.
// Non-upright (rotated) parts are not drawn; the stage files are mostly upright quads.
void otanim_draw(Otanim* a, double seconds, float area_x, float area_y, float area_w,
                 float area_h, float alpha);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_OTANIM_H
