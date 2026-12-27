// What a Don is made of: the primitives of its parts (Chara3D's DonPart), bound to the motions' joints, and their
// sheets. The plain one is baked (don_bake.py); an outfit's are read from the site's files (don_outfit.h). Read-only
// once made: the game's thread and the one that poses ahead both read it.
#ifndef OTPV_DON_MODEL_H
#define OTPV_DON_MODEL_H

#include <stdint.h>

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

// The console's CPU takes several ms of a frame's 16 for the model unless four vertices are done at a time.
// The plain C it stands for is what the host runs; port/app/tests/don_test.c built with -DDON_NEON=1 has the other.
#if defined __vita__ && !defined DON_NEON
#define DON_NEON 1
#endif

// What a file may ask for at most: the heaviest costume seen has 6359 vertices, 10506 triangles, 8 sheets, 40 joints.
#define DON_MOST_VERTS 16384
#define DON_MOST_CORNERS (3 * 32768)
#define DON_MOST_PRIMS 24
#define DON_MOST_SHEETS 25
#define DON_MOST_JOINTS 200  // of both parts, those alike counted once
#define DON_MOST_BONES 128   // of one part

typedef struct {
  float px, py, pz;
  float nx, ny, nz;
  float u, v;
  float thick;
  uint8_t j[4];
  float w[4];
} DonVertex;  // 56 bytes, matches don_bake.py

// Chara3D.Draw's order within a part.
enum { DON_OPAQUE, DON_FACE, DON_BLEND, DON_STAGES };

typedef struct {
  int part, stage, sheet;
  int two_sided;
  int base;     // its first vertex among the model's
  int vcount;   // all of them, with the `mids` last
  int mids;     // that many lie halfway between two others of it
  const uint16_t (*mid)[2];
  const DonVertex* verts;  // those that are posed; NULL once they are in `fours`
  int icount;
  int solid;  // so many corners come first whose triangles have no texel that shows what is behind
  const uint16_t* idx;
  const uint8_t* alpha;  // the sheet's at each vertex, for the black line (DonModel.shader OutlineFragment); NULL: 255
} DonPrim;

// DonLaneDriver's tints (don3d.c) are baked into three of each.
typedef struct {
  GfxTexture* tex[3];
  uint32_t* px[3];  // until there are textures
  int w, h, opaque;
} DonSheet;

// A joint of the motions, and where it is in the bind pose of cos/0, which their matrices are made for.
typedef struct { char name[32]; float bind[12]; } DonBone;

typedef struct {
  int of;         // the motions' joint, -1: it stays where the file has it
  int moved;      // it hangs otherwise than cos/0's joint does:
  float fix[12];  // the motions' matrices are of that one, so this goes before them
} DonJoint;

#if DON_NEON
// The vertices that hang on the same joints by the same weights, by four: position, normal and thickness, and
// which ones they are.
typedef struct { float px[4], py[4], pz[4], nx[4], ny[4], nz[4], thick[4]; uint16_t at[4]; } DonFour;
typedef struct { uint8_t j[4]; float w[4]; int count, four; } DonSet;
#endif

typedef struct {
  int parts, nprim, njoint, nsheet;
  int verts;    // of all primitives, their mids too
  int corners;  // of the largest number of triangles that a list may hold: all of them
  DonPrim prim[DON_MOST_PRIMS];
  DonJoint joint[DON_MOST_JOINTS];
  DonSheet sheet[DON_MOST_SHEETS];
  int faces;       // down the face's sheet
  float (*uv)[2];  // of every vertex
  DonVertex* own;  // what `verts` point into, if it is the model's
  void* held[4 * DON_MOST_PRIMS];  // and the others
  int nheld;
#if DON_NEON
  DonFour* fours;
  DonSet* sets;
  int nset;
#endif
} DonModel;

// Once its primitives are there: what posing goes by. 0: no memory.
int don_model_finish(DonModel* m);
// Hands `p`, from malloc, to the model. 0: it has no room for more, and `p` is freed.
int don_model_hold(DonModel* m, void* p);
// On the game's thread: textures of the sheets that have none yet, `most` at a time (0: all). Returns 1 when all are
// there, 0 when some are left, -1 when one cannot be had.
int don_model_textures(DonModel* m, int most);
void don_model_free(DonModel* m);  // what is in it, not `m`
unsigned don_model_texture_bytes(const DonModel* m);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_DON_MODEL_H
