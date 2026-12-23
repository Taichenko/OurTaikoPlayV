// The result screen's reveal against ResultSequence.cs's constants (120 fps script frames).
//   (objects of result_seq) result_seq_test
#include <math.h>
#include <stdio.h>

#include "result_seq.h"

static int s_checks, s_failed;
static void near(const char* what, double got, double want) {
  ++s_checks;
  if (fabs(got - want) <= 2.01) return;  // a step or two of the clock below
  ++s_failed;
  printf("FAIL %s: %.2f, want %.2f\n", what, got, want);
}
static void same(const char* what, long got, long want) {
  ++s_checks;
  if (got == want) return;
  ++s_failed;
  printf("FAIL %s: %ld, want %ld\n", what, got, want);
}
static double s_at[10];
static int s_times[10];

static void run(ResultSeq* s, double from, double to) {
  for (double t = from; t < to; t += 1.0) {
    const unsigned cues = result_seq_update(s, t);
    for (int i = 0; i < 10; ++i)
      if (cues >> i & 1) {
        if (!s_times[i]++) s_at[i] = t;
      }
  }
}
static void begin(ResultSeq* s, int cells, int cleared, int full, int ranked, int high) {
  for (int i = 0; i < 10; ++i) s_at[i] = -1, s_times[i] = 0;
  result_seq_begin(s, cells, cleared, full, ranked, high);
}
#define F (1000.0 / 120.0)

int main(void) {
  ResultSeq s;
  // a full gauge, ranked, a new best
  begin(&s, 50, 1, 1, 1, 1);
  const double gauge = 416.67 + 100 * F, filled = gauge + 350 * F, rows = filled + 100 * F;
  run(&s, 0, gauge - 2);
  same("nothing before the gauge", s_times[0], 0);
  run(&s, gauge - 2, 30000);
  near("loop starts", s_at[0], gauge);
  near("loop stops", s_at[1], filled);
  near("soul", s_at[2], filled);
  near("rainbow", s.rainbow_ms, filled);
  near("first row", s.row_ms[0], rows + 1);
  near("last row", s.row_ms[4], rows + 1 + 200 * F);
  near("score", s.score_ms, rows + 1 + 300 * F);
  near("high score", s.high_score_ms, s.score_ms);
  near("rank", s_at[6], rows + 1 + 500 * F);
  near("crown", s_at[7], s_at[6] + 77.5 * 1000 / 60);
  near("message", s_at[8], s_at[7] + 150 * F);
  near("clear backdrop", s_at[9], s_at[8]);
  for (int i = 0; i < 10; ++i) same("each once", s_times[i], i == 3 ? 5 : 1);
  same("no skip once over", result_seq_skip(&s), 0);

  // failed, no rank: no crown, the message where the crown would be
  begin(&s, 20, 0, 0, 0, 0);
  run(&s, 0, 30000);
  near("failed: message", s_at[8], gauge + 140 * F + 100 * F + 1 + 500 * F);
  same("failed: no crown", s_times[7], 0);
  same("failed: no backdrop", s_times[9], 0);
  same("failed: no rank", s_times[6], 0);

  // an empty gauge still waits its 100 frames
  begin(&s, 0, 0, 0, 0, 0);
  run(&s, 0, 30000);
  near("empty: rows", s.row_ms[0], gauge + 100 * F + 1);

  // skipped while the gauge fills
  begin(&s, 50, 1, 1, 1, 1);
  run(&s, 0, 300);
  same("no skip while fading in", result_seq_skip(&s), 0);
  run(&s, 300, 2000);
  same("skip", result_seq_skip(&s), 1);
  same("no second skip", result_seq_skip(&s), 0);
  const unsigned cues = result_seq_update(&s, 2000);
  same("skip's cues", cues, RESULT_CUE_HIGH_SCORE | RESULT_CUE_CROWN | RESULT_CUE_MESSAGE | RESULT_CUE_SUCCESS);
  same("skip: gauge", s.cells_shown, 50);
  same("skip: rows", s.rows_landed, 6);
  near("skip: crown", s.crown_ms, 2000);
  same("skip: over", s.message_done, 1);
  same("skip: quiet after", result_seq_update(&s, 2016), 0);
  printf("result_seq_test: %d checks, %d failed\n", s_checks, s_failed);
  return s_failed != 0;
}
