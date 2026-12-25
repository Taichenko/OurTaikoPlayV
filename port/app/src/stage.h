#ifndef OTPV_STAGE_H
#define OTPV_STAGE_H

// The play screen's backdrop: header band, festival scene, dancers and footer, all read from
// OurTaikoPlay's Resources/Stage .otanim animations.

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

void stage_set_root(const char* dir);
const char* stage_root(void);
void stage_shutdown(void);

// StageCatalog's preset whose header and scene are `set` ("practice", "dojo"; a literal), or with NULL the
// festival's: a change drops the files of the other.
void stage_use_preset(const char* set);

// ChartBackdropView: the chart's BGIMAGE, which takes the place of the header band and the scene and
// covers the play area; the dancers, the drumroll effect and the footer stay over it.
// The stage keeps it until the next call or stage_shutdown. NULL, a missing file or one that is no
// picture leaves the stage. Returns whether there is a picture.
int stage_use_picture(const char* path);
// The same in two: read on any thread, and then handed to the stage, or freed.
typedef struct {
  uint32_t* px;  // of these one, or none
  GfxTexture* tex;
  int w, h;
} StagePicture;
void stage_picture_read(const char* path, StagePicture* out);
int stage_picture_show(StagePicture* picture);
void stage_picture_free(StagePicture* picture);
// Whether it shows, for as long as the stage keeps it.
void stage_show_picture(int on);

// Has a thread begin with the stage's files. Without it stage_load_step reads them.
void stage_prepare(void);
// Takes over the next of the stage's files that is not here yet. Returns 0 once there is none, and -1 while the
// thread is still at it. Drawing waits for whatever is left.
int stage_load_step(void);

// StageRendaView.Hit: a drumroll hit throws a random renda/common_0 clip (hit_0..hit_5) at a
// random offset inside the catalog's hit spread (±375, ±15 design px for common_0).
void stage_renda_hit(void);

// The stage as at a song's start: the dancers come anew and nothing is thrown.
void stage_restart(void);

typedef struct {
  double now;          // seconds on the frames' clock, which the bands run on, in the pause menu too
  double song;         // on the chart's, which the dancers run on
  int running;         // the chart's clock has started: no dancers before
  double bpm;
  double gauge_ratio;  // the soul gauge relative to the clear line
  int is_clear;        // SoulGauge.IsClear
  float clear_alpha;   // how far the bands have turned to their clear clips
  float header_shade;  // how bright the header band is
} StageView;
void stage_draw(const StageView* view);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_STAGE_H