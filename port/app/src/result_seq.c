#include "result_seq.h"

#include <math.h>
#include <string.h>

#define FRAME (1000.0 / 120.0)  // the cabinet's script clock
#define WAIT_GAUGE_MS (100 * FRAME)
#define CELL_MS (7 * FRAME)
#define WAIT_SCORE_MS (100 * FRAME)
#define ROW_MS (50 * FRAME)
#define SCORE_MS (100 * FRAME)
#define RANK_MS (77.5 * (1000.0 / 60.0))
#define SCORE_TO_CROWN_MS (500 * FRAME)
#define CROWN_TO_ACTION_MS (150 * FRAME)

void result_seq_begin(ResultSeq* s, int cells, int cleared, int full, int ranked, int high_score) {
  memset(s, 0, sizeof *s);
  s->cells = cells;
  s->cleared = cleared;
  s->full = full;
  s->ranked = ranked;
  s->high_score = high_score;
  s->score_ms = s->rainbow_ms = s->rank_ms = s->crown_ms = s->message_ms = s->high_score_ms = -1;
  s->score_at = s->next_row_at = -1;
}

static unsigned stop_loop(ResultSeq* s) {
  if (!s->looping) return 0;
  s->looping = 0;
  return RESULT_CUE_LOOP_STOP;
}

static unsigned high_score(ResultSeq* s) {
  if (!s->high_score || s->high_score_done) return 0;
  s->high_score_done = 1;
  s->high_score_ms = s->now;
  return RESULT_CUE_HIGH_SCORE;
}

unsigned result_seq_update(ResultSeq* s, double now) {
  unsigned cues = 0;
  s->now = now;
  if (now < RESULT_FADE_END_MS) return 0;
  if (s->skipped) {
    if (s->message_done) return 0;
    s->cells_shown = s->cells;
    s->gauge_done = 1;
    cues |= stop_loop(s);
    if (s->full && s->rainbow_ms < 0) s->rainbow_ms = now;
    if (s->score_ms < 0) s->score_ms = now;
    cues |= high_score(s);
    if (s->ranked) {
      s->rank_ms = now;
      s->rank_done = 1;
    }
    s->crown_ms = s->message_ms = now;
    if (s->cleared && !s->crown_done) {
      s->crown_done = 1;
      cues |= RESULT_CUE_CROWN;
    }
    s->message_done = 1;
    return cues | RESULT_CUE_MESSAGE | (s->cleared ? RESULT_CUE_SUCCESS : 0);
  }

  const double elapsed = now - RESULT_FADE_END_MS - WAIT_GAUGE_MS;
  if (elapsed > 0) {
    if (!s->looping && !s->gauge_done) {
      s->looping = 1;
      cues |= RESULT_CUE_LOOP_START;
    }
    const double shown = floor(elapsed / CELL_MS);
    s->cells_shown = shown < s->cells ? (int)shown : s->cells;
    if (!s->soul_done && s->full && s->cells_shown >= 50) {
      s->soul_done = 1;
      cues |= RESULT_CUE_SOUL;
    }
    if (s->cells_shown >= s->cells && !s->gauge_done) {
      s->gauge_done = 1;
      s->score_at = now + WAIT_SCORE_MS;
      cues |= stop_loop(s);
    }
  }
  if (s->full && s->cells_shown >= 50 && s->rainbow_ms < 0) s->rainbow_ms = now;

  if (s->score_at >= 0 && now > s->score_at && s->next_row_at < 0) {
    s->next_row_at = now;
    s->crown_ms = now + SCORE_TO_CROWN_MS;
    if (s->ranked) {
      s->rank_ms = s->crown_ms;
      s->crown_ms += RANK_MS;
    }
    s->message_ms = s->crown_ms + (s->cleared ? CROWN_TO_ACTION_MS : 0.0);
  }
  while (s->next_row_at >= 0 && s->rows_landed <= RESULT_ROWS && now > s->next_row_at) {
    if (s->rows_landed < RESULT_ROWS) {
      s->row_ms[s->rows_landed] = now;
      cues |= RESULT_CUE_ROW;
    } else {
      s->score_ms = now;
      cues |= RESULT_CUE_SCORE;
    }
    ++s->rows_landed;
    s->next_row_at += s->rows_landed == RESULT_ROWS ? SCORE_MS : ROW_MS;
  }
  if (s->score_ms >= 0) cues |= high_score(s);
  if (s->rank_ms >= 0 && now >= s->rank_ms && !s->rank_done) {
    s->rank_done = 1;
    cues |= RESULT_CUE_RANK;
  }
  if (s->crown_ms >= 0 && now >= s->crown_ms && s->cleared && !s->crown_done) {
    s->crown_done = 1;
    s->crown_ms = now;
    cues |= RESULT_CUE_CROWN;
  }
  if (s->message_ms >= 0 && now >= s->message_ms && !s->message_done) {
    s->message_done = 1;
    cues |= RESULT_CUE_MESSAGE | (s->cleared ? RESULT_CUE_SUCCESS : 0);
  }
  return cues;
}

int result_seq_skip(ResultSeq* s) {
  if (s->skipped || s->message_done || s->now < RESULT_FADE_END_MS) return 0;
  s->skipped = 1;
  s->looping = 0;  // the caller stops the sound
  for (int i = s->rows_landed; i < RESULT_ROWS; ++i) s->row_ms[i] = s->now;
  s->rows_landed = RESULT_ROWS + 1;
  if (s->score_ms < 0) s->score_ms = s->now;
  return 1;
}
