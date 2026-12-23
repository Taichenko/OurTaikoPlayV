// The settings the port has: PlaySettings' two offsets and whether lyrics are shown, kept as text in the
// data folder, and the result screen's TimingCalibration, which suggests new ones.
#ifndef OTPV_SETTINGS_H
#define OTPV_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int audio_offset_ms;  // A: moves the chart against the music. Below 0 earlier, above 0 later.
  int judge_offset_ms;  // B: moves the judgment alone, the same way.
  int lyrics;           // display.lyrics
} OtpvSettings;

// A NULL path keeps them in memory only.
void settings_load(OtpvSettings* s, const char* path);
int settings_save(const OtpvSettings* s, const char* path);

typedef struct {
  OtpvSettings played;     // what the play ran with
  int known;               // a press was judged, so there is a correction
  int correction_ms;       // half the mean error
  int audio_applied, judge_applied;
} TimingCalibration;

enum { CALIBRATE_AUDIO, CALIBRATE_JUDGE };

void calibration_begin(TimingCalibration* c, const OtpvSettings* played, int judged, double mean_ms);
int calibration_recommended(const TimingCalibration* c, int which);
int calibration_matches(const TimingCalibration* c, const OtpvSettings* now);
int calibration_can_apply(const TimingCalibration* c, const OtpvSettings* now, int which);
// Puts one recommendation into `now` and saves it. Used up only once it is saved.
int calibration_apply(TimingCalibration* c, OtpvSettings* now, int which, const char* path);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SETTINGS_H
