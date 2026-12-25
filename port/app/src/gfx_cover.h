// Which parts of a picture can be seen through, for the renderers. The console's GPU shades every pixel of what
// is blended, a clear one as well, and what is under it; of what is opaque only the one in front. So the clear
// parts are left out, and the opaque ones drawn without blending. No pixel comes out differently
// but by the rounding of an alpha of 254.
#ifndef OTPV_GFX_COVER_H
#define OTPV_GFX_COVER_H

#include <stdint.h>

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GfxCover GfxCover;

// Of a picture's w x h colours; NULL when it does not matter. A `sheet` is one of many pictures, of which each is
// looked at when it is first drawn; any other as a whole, here. Any thread.
GfxCover* gfx_cover_of(const uint32_t* px, int w, int h, int sheet);
void gfx_cover_free(GfxCover* c);

#define GFX_COVER_SOFT 8
#define GFX_COVER_SOLID 16
#define GFX_COVER_LEAST 4096  // screen pixels: a smaller shape is not worth the parts
typedef struct {
  int softs, solids;
  GfxPiece soft[GFX_COVER_SOFT], solid[GFX_COVER_SOLID];
} GfxCoverPlan;

// How to draw a piece: as the `soft` ones, blended, which do not overlap one another, and over them the `solid`
// ones, which are opaque all through. Those are only looked for if `opaque`: the piece is blended by its own alphas
// and not faded. 0: in one piece, as if this were not here. One thread's alone: what was found is kept.
extern int gfx_cover_made;  // how many had to be found
int gfx_cover_plan(GfxCover* c, const GfxPiece* piece, int opaque, GfxCoverPlan* out);
// At the start of a frame: it looks at no more parts of sheets than have `cells` of 8 x 8 texels between them, or at
// one; the others are drawn in one piece until a later frame has come to them. Without it there is no end to them.
void gfx_cover_frame(int cells);

// The one colour that does what `under` and `over` do one after the other: light, and an alpha.
void gfx_cover_fold(const float under[4], const float over[4], float out[4]);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_GFX_COVER_H
