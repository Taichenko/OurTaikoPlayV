// How far a chart is off its music: AutoOffsetTests.cs and OTOffset's own tests, on tracks made here.
#include "chart_offset.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failed;
static void want(const char* what, int ok, const OffsetResult* r) {
  char told[320] = "";
  if (r) offset_told(r, told, sizeof told);
  printf("%-46s %s  %s\n", what, ok ? "ok" : "FAILED", told);
  if (!ok) g_failed = 1;
}

static uint32_t s_random = 1;
static double chance(void) {  // 0 to 1
  s_random = s_random * 1664525u + 1013904223u;
  return (s_random >> 8) / 16777216.0;
}

#define MOST 1000
static double s_notes[MOST], s_asked[MOST];

// ClickTrack.cs: 16 bars at 150 BPM, a sixteenth is 0.1 s; `offset` is the TJA's.
static int click_notes(double offset, double* out) {
  static const char* const ONI[4] = {"1020100210201002", "1000200010102000", "1012001020010120", "2010102010002010"};
  static const char EASY[] = "1000100010001000";
  int n = 0;
  for (int bar = 0; bar < 16; ++bar)
    for (int i = 0; i < 16; ++i)
      if (ONI[bar % 4][i] != '0' || EASY[i] != '0') out[n++] = -offset + bar * 1.6 + i * 0.1;
  return n;
}

// Notes on a grid of sixteenths, some of them left out.
static int pattern(double bpm, double from, double to, double* out) {
  int n = 0;
  for (double t = from; t < to - 1 && n < MOST; t += 60 / bpm / 4)
    if (chance() < 0.55) out[n++] = t;
  return n;
}

// A click and a low thump at each time, over faint noise; both channels the same.
static OnsetEnvelope track(int rate, int channels, double seconds, const double* times, int count) {
  const int frames = (int)(seconds * rate);
  double* pcm = (double*)malloc((size_t)frames * sizeof *pcm);
  for (int i = 0; i < frames; ++i) pcm[i] = 0.02 * (2 * chance() - 1);
  for (int k = 0; k < count; ++k) {
    const int start = (int)rint(times[k] * rate);
    for (int i = 0; i < rate / 5 && start + i < frames; ++i) {
      if (start + i < 0) continue;
      const double t = (double)i / rate;
      pcm[start + i] += 0.8 * (2 * chance() - 1) * exp(-t / 0.0003) + 0.8 * sin(2 * M_PI * 90 * t) * exp(-t / 0.06);
    }
  }
  int16_t* out = (int16_t*)malloc((size_t)(frames * channels) * sizeof *out);
  for (int i = 0; i < frames * channels; ++i) out[i] = (int16_t)rint(32767 * fmax(-1, fmin(1, pcm[i / channels])));
  OnsetBuilder* b = onsets_begin(rate, channels);
  OnsetEnvelope e;
  for (int at = 0, piece = 1; at < frames; at += piece, piece = piece * 3 % 4001 + 1)  // any pieces
    onsets_add(b, out + at * channels, frames - at < piece ? frames - at : piece);
  if (!onsets_end(b, &e)) exit(1);
  free(out);
  free(pcm);
  return e;
}

static OffsetResult against(const OnsetEnvelope* e, int count, double later_sec, double pace) {
  OffsetResult r;
  for (int i = 0; i < count; ++i) s_asked[count - 1 - i] = 1 + (s_notes[i] - 1) * pace + later_sec;  // in any order
  offset_measure(e, s_asked, count, &r);
  return r;
}

int main(void) {
  static const int RATES[] = {16000, 22050, 32000, 44100, 48000};
  OffsetResult r;
  OnsetEnvelope e;
  char what[64];
  int n = click_notes(-1.2, s_notes);
  for (int i = 0; i < 5; ++i) {
    e = track(RATES[i], 1 + i % 2, 30, s_notes, n);
    r = against(&e, n, 0.015, 1);  // the chart says -1.215
    snprintf(what, sizeof what, "15 ms late on its music, %d Hz", RATES[i]);
    want(what, r.confidence == OFFSET_HIGH && fabs(offset_correction(&r) + 15) <= 2, &r);
    if (i < 4) free(e.values);
  }
  want("30 s are 7501 frames", e.count == 7501, NULL);
  double elsewhere[200];
  for (int i = 0; i < 200; ++i) elsewhere[i] = 1 + chance() * 27;
  free(e.values);
  e = track(16000, 1, 30, elsewhere, 200);
  r = against(&e, n, 0, 1);
  want("hits at no note's time move nothing", r.confidence != OFFSET_HIGH && offset_correction(&r) == 0, &r);
  free(e.values);

  n = pattern(140, 1, 60, s_notes);
  e = track(44100, 2, 60, s_notes, n);
  static const double SHIFTS[] = {0, -37, -6, 2.5, 23};
  for (int i = 0; i < 5; ++i) {
    r = against(&e, n, -SHIFTS[i] / 1000, 1);
    snprintf(what, sizeof what, "notes %+.1f ms before the attacks", SHIFTS[i]);
    want(what, r.confidence == OFFSET_HIGH && fabs(r.delta_ms - SHIFTS[i]) <= 1, &r);
  }
  r = against(&e, n, 0, 0.996);
  want("a wrong tempo is not sure", r.confidence == OFFSET_UNRELIABLE, &r);
  for (int i = 0; i < n; ++i) s_asked[i] = s_notes[i] + (s_notes[i] < 30 ? 0 : 0.030);
  offset_measure(&e, s_asked, n, &r);
  want("nor is a jump half way", r.confidence == OFFSET_UNRELIABLE && r.drift_ms > 25, &r);
  memcpy(s_asked, s_notes, sizeof(double) * (size_t)n);
  memcpy(s_asked + n, s_notes, sizeof(double) * 5);
  offset_measure(&e, s_asked, n + 5, &r);
  want("notes at one time count once", r.notes == n, &r);
  memcpy(s_asked, s_notes, sizeof(double) * 3);
  offset_measure(&e, s_asked, 3, &r);
  want("three notes measure nothing", isnan(r.delta_ms) && offset_correction(&r) == 0, &r);
  free(e.values);

  // Quarter notes on a track of eighths: an eighth further every note is on a hit as well.
  const double eighth = 60 / 150.0 / 2;
  for (int i = 0; i < 200; ++i) s_notes[i] = 1 + i * eighth;
  e = track(16000, 1, 45, s_notes, 200);
  n = 0;
  for (int i = 0; i < 200; i += 2) s_asked[n++] = s_notes[i] - 0.003;
  offset_measure(&e, s_asked, n, &r);
  want("of equal shifts the smallest", fabs(r.delta_ms - 3) <= 1, &r);
  free(e.values);

  want("a track too short has none", !onsets_end(onsets_begin(44100, 2), &e), NULL);
  want("nor has one of six channels", !onsets_begin(48000, 6) && !onsets_end(NULL, &e), NULL);
  puts(g_failed ? "FAILED" : "passed");
  return g_failed;
}
