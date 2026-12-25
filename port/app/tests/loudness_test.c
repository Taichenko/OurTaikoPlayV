// A song's loudness and what it is played at for it: LoudnessTests.cs, and known signals.
#include "loudness.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed;
static void near(const char* what, double got, double wanted, double within) {
  const int ok = isnan(wanted) ? isnan(got) : fabs(got - wanted) <= within;
  printf("%-64s %10.4f, wanted %.4f +- %g  %s\n", what, got, wanted, within, ok ? "ok" : "FAILED");
  if (!ok) g_failed = 1;
}

// `seconds` of a sine on every channel after `silence` seconds of nothing, measured `chunk` frames at once.
static AudioLevel sine(int rate, int channels, double silence, double seconds, double amplitude, double hz, int chunk) {
  const int before = (int)(rate * silence), frames = before + (int)(rate * seconds);
  int16_t* pcm = (int16_t*)calloc((size_t)frames * (size_t)channels, sizeof *pcm);
  for (int i = before; i < frames; ++i)
    for (int c = 0; c < channels; ++c)
      pcm[i * channels + c] = (int16_t)lrint(32768 * amplitude * sin(2 * M_PI * hz * (i - before) / rate));
  LoudnessMeter m;
  if (!loudness_begin(&m, rate, channels)) exit(1);
  for (int at = 0; at < frames; at += chunk) loudness_add(&m, pcm + at * channels, frames - at < chunk ? frames - at : chunk);
  const AudioLevel level = loudness_level(&m);
  loudness_end(&m);
  free(pcm);
  return level;
}

int main(void) {
  near("a -20 dBFS sine on both channels, 48 kHz", sine(48000, 2, 0, 5, 0.1, 997, 1024).loudness, -20, 0.1);
  near("44.1 kHz", sine(44100, 2, 0, 5, 0.1, 997, 1024).loudness, -20, 0.1);
  near("32 kHz", sine(32000, 2, 0, 5, 0.1, 997, 1024).loudness, -20, 0.1);
  near("one channel, heard from both speakers", sine(48000, 1, 0, 5, 0.1, 997, 1024).loudness, -20, 0.1);
  // The K curve itself, from its transfer function: more high up, and much less far down.
  near("the same at 10 kHz", sine(48000, 2, 0, 5, 0.1, 10000, 1024).loudness, -16.649, 0.02);
  near("and at 25 Hz", sine(48000, 2, 0, 5, 0.1, 25, 1024).loudness, -31.084, 0.02);
  near("pieces of any size measure the same", sine(44100, 2, 0, 3, 0.3, 997, 1).loudness, sine(44100, 2, 0, 3, 0.3, 997, 16384).loudness, 1e-9);
  near("silence before it is not counted", sine(48000, 2, 20, 4, 0.1, 997, 1024).loudness, sine(48000, 2, 0, 4, 0.1, 997, 1024).loudness, 0.3);
  near("silence has none", sine(48000, 2, 0, 3, 0, 997, 1024).loudness, NAN, 0);
  near("nor has what is shorter than 400 ms", sine(48000, 2, 0, 0.3, 0.5, 997, 1024).loudness, NAN, 0);
  near("the loudest sample", sine(48000, 2, 0, 1, 0.75, 997, 1024).peak, 0.75, 1e-4);
  near("nothing measured: as it is", audio_level_gain(audio_level_unmeasured(), 1), 1, 0);

  near("off: the loudest sample at full scale", audio_level_gain(audio_level(0.5, -6), 0), 2, 0);
  near("a silent file stays as it is", audio_level_gain(audio_level(0, NAN), 1), 1, 0);
  near("a loud one is turned down", audio_level_gain(audio_level(1, -4), 1), pow(10, -6 / 20.0), 1e-6);
  near("a quiet one with room is turned up", audio_level_gain(audio_level(0.25, -14), 1), pow(10, 4 / 20.0), 1e-6);
  near("and stops at full scale", audio_level_gain(audio_level(0.8, -16), 1), 1.25, 1e-6);
  near("no loudness: by its peak", audio_level_gain(audio_level(0.5, NAN), 1), 2, 0);
  near("a peak above full scale is one at it", audio_level(1.5, -8).peak, 1, 0);
  near("no number is full scale", audio_level(NAN, INFINITY).peak, 1, 0);

  LoudnessMeter m;
  if (loudness_begin(&m, 48000, 3) || loudness_begin(&m, 0, 2)) g_failed = 1;
  puts(g_failed ? "FAILED" : "passed");
  return g_failed;
}
