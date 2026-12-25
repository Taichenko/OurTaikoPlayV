// How loud a song is, and what it is played at for it (LoudnessMeter.cs, AudioLevel.cs): integrated loudness by
// ITU-R BS.1770-4 and the loudest sample.
#ifndef OTPV_LOUDNESS_H
#define OTPV_LOUDNESS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOUDNESS_TARGET (-10.0)  // AudioLevel.TargetLufs
#define LOUDNESS_METER 1         // AudioLevel.MeterVersion: a level kept by another one counts as none

typedef struct {
  float peak;       // the loudest sample, 0 to 1
  double loudness;  // LUFS; NaN: silent, shorter than 400 ms or not measured
} AudioLevel;

AudioLevel audio_level(double peak, double loudness);  // both made sound, as AudioLevel's constructor does
AudioLevel audio_level_unmeasured(void);               // played as it is
// Up to the target but never past full scale, or with `balance` off the loudest sample at full scale.
float audio_level_gain(AudioLevel level, int balance);

typedef struct {
  double shelf_b[3], shelf_a[3], pass_b[3], pass_a[3];
  double state[2][4], current;
  double* blocks;  // the sum of squares of each 100 ms
  int count, room, frames, block_frames, channels, peak, failed;
} LoudnessMeter;

int loudness_begin(LoudnessMeter* m, int rate, int channels);  // 1 or 2 channels; 0: it cannot
void loudness_add(LoudnessMeter* m, const int16_t* samples, int frames);
AudioLevel loudness_level(const LoudnessMeter* m);
void loudness_end(LoudnessMeter* m);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_LOUDNESS_H
