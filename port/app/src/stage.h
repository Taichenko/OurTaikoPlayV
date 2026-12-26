#ifndef OTPV_STAGE_H
#define OTPV_STAGE_H

// The play screen's backdrop (StageView.cs): the band above the lane, the scene below it, what drumrolls throw, the
// dancers, the stand before them and the crowd of a full gauge, each out of the .otanim files a StagePlan names.

#include "gfx.h"
#include "stage_plan.h"

#ifdef __cplusplus
extern "C" {
#endif

void stage_set_root(const char* dir);
const char* stage_root(void);
void stage_shutdown(void);

// What the backdrop is made of, StageView.Use: another than before drops the files. Without it the first draw chooses
// one out of what is here.
void stage_use(const StagePlan* plan);
// So many bytes of the backdrop's textures are needed for something else: what the player's Don wears. Before
// stage_use; files that were read for another number are read anew where that makes a difference.
void stage_leave(uint32_t bytes);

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

// `below`: on the lower of two lanes.
// StageRendaView.Hit: a drumroll hit throws one of the renda's clips, as far from its place as the catalog says.
void stage_renda_hit(int below);
// StageView.Judged: a note was judged, which brings out one of the characters a preset may have; on the upper lane alone.
void stage_judged(int below, int missed, double bpm);

// The stage as at a song's start: the dancers come anew and nothing is thrown.
void stage_restart(void);

// What the band above a lane follows of who plays there.
typedef struct {
  int is_clear;        // SoulGauge.IsClear
  float clear_alpha;   // how far the band has turned to its clear clips
  float shade;         // how bright it is
} StageHeader;

typedef struct {
  double now;          // seconds on the frames' clock, which the bands run on, in the pause menu too
  double song;         // on the chart's, which the dancers run on
  int running;         // the chart's clock has started: no dancers before
  double bpm;
  double gauge_ratio;  // the soul gauge relative to the clear line
  int is_clear;        // SoulGauge.IsClear
  int gauge_full;      // SoulGauge.IsGaugeFull
  float clear_alpha;   // how far the bands have turned to their clear clips
  float header_shade;  // how bright the header band is
  // Play.Double: there is a lower lane too, whose band this is of. No scene shows between and below them, nor what
  // stands in it, and each lane's drumrolls throw over its own half.
  int two;
  StageHeader below;
} StageView;
void stage_draw(const StageView* view);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_STAGE_H