#ifndef OTPV_STAGE_H
#define OTPV_STAGE_H

// The play screen's backdrop: header band, festival scene, dancers and footer, all read from
// OurTaikoPlay's Resources/Stage .otanim animations.

#ifdef __cplusplus
extern "C" {
#endif

void stage_set_root(const char* dir);
void stage_shutdown(void);

// ChartBackdropView: the chart's BGIMAGE, which takes the place of the header band and the scene and
// covers the play area; the dancers, the drumroll effect, the footer and the crowd stay over it.
// The stage keeps it until the next call or stage_shutdown. NULL, a missing file or one that is no
// picture leaves the stage. Returns whether there is a picture.
int stage_use_picture(const char* path);

// Loads the next of the stage's files that is not here yet. Returns 0 once there is none. Drawing
// loads whatever is left at once.
int stage_load_step(void);

// StageRendaView.Hit: a drumroll hit throws a random renda/common_0 clip (hit_0..hit_5) at a
// random offset inside the catalog's hit spread (±375, ±15 design px for common_0).
void stage_renda_hit(void);

// `seconds` is the song clock, `bpm` the current tempo, `gauge_ratio` the soul gauge relative to
// the clear line (GaugePoints / ClearPoints, as StageView.Show), `is_clear` the current
// SoulGauge.IsClear (StageView's scene/header/dancer Cleared state).
void stage_draw(double seconds, double bpm, double gauge_ratio);
// `clear_alpha` (0..1) is the StageBandView crossfade toward the clear clips; header, scene and
// clear files stay resident so crossing the clear line never loads a file mid-frame.
void stage_draw_ex(double seconds, double bpm, double gauge_ratio, float clear_alpha, int is_clear,
                   int is_full);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_STAGE_H