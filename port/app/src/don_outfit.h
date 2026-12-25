// The Don in a look (Chara3D, DonLibrary): its models and pictures, read from the files the site has them in. What is
// not there or broken is left out or stood in for as upstream does it.
#ifndef OTPV_DON_OUTFIT_H
#define OTPV_DON_OUTFIT_H

#include "don_look.h"
#include "don_model.h"
#include "otanim.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  DonLook look;
  char path[DON_FILES][256];  // "": there is no such file. By don_look_kind's order
} DonDress;

typedef struct {
  DonLook look;
  DonModel model;  // no primitives: nothing of it could be read, and nothing is shown
  DonModel back;   // the background it stands in; none without primitives
  DonSheet puchi;  // the puchichara: two frames, one under the other; or
  Otanim* puchi_anim;
} DonOutfit;

// Its clips, by PuchiAnimGraphic.ClipsFor: the first is what it rests in, or the file's first one.
enum { DON_PUCHI_IDLE, DON_PUCHI_GOGO, DON_PUCHI_COMBO, DON_PUCHI_FULL_GAUGE, DON_PUCHI_HAPPY, DON_PUCHI_MISS, DON_PUCHI_CLEAR, DON_PUCHI_BALLOON };
extern const char* const DON_PUCHI_CLIPS[OTANIM_CLIPS];

// On any thread. `plain` is cos/0 as it was baked, `bones` the motions' joints. NULL: no memory, or none of these.
DonOutfit* don_outfit_read(const DonDress* dress, const DonModel* plain, const DonBone* bones, int nbones);
// On the game's thread: some of the textures that could not be made ahead. 1: all are there, 0: call it again, -1: one
// cannot be had.
int don_outfit_ready(DonOutfit* o);
void don_outfit_free(DonOutfit* o);
unsigned don_outfit_texture_bytes(const DonOutfit* o);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_DON_OUTFIT_H
