// How far a chart's notes are from the attacks in its music: OTOffset 0.1.0 (57763a5, GPL-3.0), which OurTaikoPlay's
// AutoOffset.cs asks, in C. The envelope is built while the music is decoded.
#ifndef OTPV_CHART_OFFSET_H
#define OTPV_CHART_OFFSET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONSET_RATE 16000
#define ONSET_FRAME 256  // 16 ms Hann frames,
#define ONSET_HOP 64     // every 4 ms
#define ONSET_SECONDS ((double)ONSET_HOP / ONSET_RATE)

// The spectral flux of every 4 ms.
typedef struct {
  float* values;
  int count;
} OnsetEnvelope;

typedef struct OnsetBuilder OnsetBuilder;
OnsetBuilder* onsets_begin(int rate, int channels);  // of 1 or 2 channels; NULL: it cannot
void onsets_add(OnsetBuilder* b, const int16_t* samples, int frames);
// Frees the builder. 0: the music is too short, or there was no memory.
int onsets_end(OnsetBuilder* b, OnsetEnvelope* out);

enum { OFFSET_UNRELIABLE, OFFSET_MEDIUM, OFFSET_HIGH };
#define OFFSET_CANDIDATES 4
typedef struct {
  double delta_ms;  // how much later the attacks are than the notes; NaN: nothing was measured
  double contrast, scatter_ms, drift_ms, window_ms;
  int beyond_window, notes, confidence;
  int candidates;
  struct { double delta_ms, relative; } candidate[OFFSET_CANDIDATES];
  char reason[160];  // why it is not sure, empty when it is
} OffsetResult;

// `times`: seconds of the music at which a note is struck, in any order; they are sorted here.
void offset_measure(const OnsetEnvelope* e, double* times, int count, OffsetResult* out);
// AutoOffset.Correction: only a sure result moves the chart.
float offset_correction(const OffsetResult* r);
void offset_told(const OffsetResult* r, char* out, int size);  // OffsetResult.ToString

#ifdef __cplusplus
}
#endif

#endif  // OTPV_CHART_OFFSET_H
