#ifndef OTPV_SONGLIB_H
#define OTPV_SONGLIB_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  OTPV_NOTE_DON = 1,
  OTPV_NOTE_KA = 2,
  OTPV_NOTE_BIG_DON = 3,
  OTPV_NOTE_BIG_KA = 4,
  OTPV_NOTE_ROLL = 5,
  OTPV_NOTE_BIG_ROLL = 6,
  OTPV_NOTE_BALLOON = 7,
  OTPV_NOTE_KUSUDAMA = 9,
} OtpvNoteKind;

typedef struct {
  int kind;
  double time_ms;
  double end_ms;
  double bpm;
  double scroll;
  double scroll_y;
  int scroll_mode;       // 0 NM, 1 BM, 2 HB
  double clock16;        // beat clock at the note (sixteenths)
  double end_clock16;    // beat clock at the tail of a long note
  double sudden_show;
  double sudden_move;
  int balloon_hits;
  int gogo;
  int state;       // 0 pending, 1 good, 2 ok, 3 bad, 4 roll-done
  int roll_hits;
} OtpvNote;

typedef struct {
  double time_ms;
  double bpm;
  double scroll;
  double scroll_y;
  int scroll_mode;
  double clock16;
  int visible;
} OtpvBar;

typedef struct {
  double time_ms;
  double duration_ms;
  double move_x, move_y;
  double from_x, from_y;
} OtpvJudgeMove;

typedef struct {
  double start_ms;
  double end_ms;
} OtpvGogo;

typedef struct {
  int course_id;      // 0 Easy, 1 Normal, 2 Hard, 3 Oni, 4 Edit
  char course_name[16];
  double level;
  int total_hittable;
  int balloon_total;
  double duration_ms;
  int best_score;
  int best_crown;     // 0 none, 1 clear, 2 full combo, 3 donderful combo
  int best_rank;      // 0 none, 1 white..7 rainbow(极)
  uint64_t score_key;
  int has_branch;     // chart has #BRANCHSTART
} OtpvCourseInfo;

#define OTPV_MAX_COURSES 5
#define OTPV_MAX_SONGS 200

typedef struct {
  char title[96];
  char subtitle[96];
  char maker[128];
  char genre[48];
  int genre_color_idx;  // 0..7 Nijiiro genre palette
  double bpm;
  double offset_sec;
  char ogg_path[256];
  char tja_path[256];
  char jacket[300];     // PREIMAGE path (or same-name .png fallback)
  int builtin_idx;      // >= 0 if built-in fallback chart
  int num_courses;
  OtpvCourseInfo courses[OTPV_MAX_COURSES];
} OtpvSongEntry;

typedef struct {
  OtpvNote* notes;
  int note_count;
  OtpvBar* bars;
  int bar_count;
  OtpvGogo* gogos;
  int gogo_count;
  OtpvJudgeMove* judge_moves;
  int judge_move_count;
  double bpm;
  double offset_ms;
  double duration_ms;
  double level;
  int course_id;
  int total_hittable;
  int balloon_total;
  int has_branch;
} OtpvLoadedChart;

int songlib_scan(const char* songs_dir, OtpvSongEntry* out, int max_songs);
int songlib_load_chart(const OtpvSongEntry* entry, int course_slot, OtpvLoadedChart* out);
void songlib_free_chart(OtpvLoadedChart* c);

void songlib_load_scores(const char* path, OtpvSongEntry* songs, int count);
void songlib_save_score(const char* path, OtpvSongEntry* entry, int course_slot,
                        int score, int crown, int rank);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_SONGLIB_H
