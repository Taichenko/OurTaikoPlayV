// When the buffer that is being filled will begin to be heard, told from when the console took those before it, and from
// that how much silence has a sample fall on an agreed moment: remote two-player play's song time 0 (audio_song_start_at).
#ifndef OTPV_AUDIO_PACE_H
#define OTPV_AUDIO_PACE_H

#include <stdint.h>

#define AUDIO_PACE_KEPT 32  // buffers: at 256 samples a sixth of a second

typedef struct {
  uint64_t taken_us[AUDIO_PACE_KEPT];
  unsigned count;
} AudioPace;

// The console has taken a buffer and plays from it. The thread may learn of that late, but never early.
void audio_pace_taken(AudioPace* p, uint64_t now_us);
// When the next one begins to be heard; `now_us` before the first.
double audio_pace_next_us(const AudioPace* p, int samples, int rate, uint64_t now_us);
// The samples to give out from `next_us` on before the one that is to be heard at `zero_us`; none when that has passed.
uint64_t audio_silence_until(double zero_us, double next_us, int rate);

#endif  // OTPV_AUDIO_PACE_H
