#include "audio_pace.h"

void audio_pace_taken(AudioPace* p, uint64_t now_us) { p->taken_us[p->count++ % AUDIO_PACE_KEPT] = now_us; }

double audio_pace_next_us(const AudioPace* p, int samples, int rate, uint64_t now_us) {
  if (!p->count) return (double)now_us;
  const double period = 1e6 * samples / rate;
  const unsigned kept = p->count < AUDIO_PACE_KEPT ? p->count : AUDIO_PACE_KEPT;
  double next = 0;
  for (unsigned back = 0; back < kept; ++back) {
    const double told = (double)p->taken_us[(p->count - 1 - back) % AUDIO_PACE_KEPT] + period * (back + 1);
    if (!back || told < next) next = told;
  }
  return next;
}

uint64_t audio_silence_until(double zero_us, double next_us, int rate) {
  return zero_us > next_us ? (uint64_t)((zero_us - next_us) * rate / 1e6 + 0.5) : 0;
}
