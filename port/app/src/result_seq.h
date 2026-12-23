// The result screen's reveal (ResultSequence.cs): when the gauge fills, the rows and the score land,
// and the rank, crown and message come. Times are milliseconds since the reveal began.
#ifndef OTPV_RESULT_SEQ_H
#define OTPV_RESULT_SEQ_H

#ifdef __cplusplus
extern "C" {
#endif

#define RESULT_ROWS 5  // good, ok, bad, drumroll, max combo
#define RESULT_FADE_DELAY_MS 100.0
#define RESULT_FADE_MS 316.67
#define RESULT_FADE_END_MS (RESULT_FADE_DELAY_MS + RESULT_FADE_MS)

// ResultCue, one bit each, in the order they are played in.
enum {
  RESULT_CUE_LOOP_START = 1,
  RESULT_CUE_LOOP_STOP = 2,
  RESULT_CUE_SOUL = 4,
  RESULT_CUE_ROW = 8,
  RESULT_CUE_SCORE = 16,
  RESULT_CUE_HIGH_SCORE = 32,
  RESULT_CUE_RANK = 64,
  RESULT_CUE_CROWN = 128,
  RESULT_CUE_MESSAGE = 256,
  RESULT_CUE_SUCCESS = 512
};

typedef struct {
  // The play: gauge cells of 50, whether it cleared and filled, a rank to show, a new best to announce.
  int cells, cleared, full, ranked, high_score;

  double now;
  int skipped, cells_shown, rows_landed;  // rows_landed: 6 once the score has landed too
  double row_ms[RESULT_ROWS];
  // When each comes; -1 before that is known.
  double score_ms, rainbow_ms, rank_ms, crown_ms, message_ms, high_score_ms;
  double score_at, next_row_at;
  int gauge_done, looping, soul_done, high_score_done, rank_done, crown_done, message_done;
} ResultSeq;

void result_seq_begin(ResultSeq* s, int cells, int cleared, int full, int ranked, int high_score);
// Brings the reveal to `now` and returns the cues reached since the last call.
unsigned result_seq_update(ResultSeq* s, double now);
// Lands everything at the next update; 0 while it fades in, when skipped already or over.
int result_seq_skip(ResultSeq* s);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_RESULT_SEQ_H
