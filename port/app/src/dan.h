// 段位道場 without its pictures: the courses and what they ask for (DanCourse, DanExam,
// DanCourseLoader, DanCourseResolver, DanSelectPages), a run through one (DanProgress), its records
// (DanRecordStore), the doors between songs (DanBetween) and what the two menus are at
// (DanSelectFlow, DanResultFlow).
#ifndef OTPV_DAN_H
#define OTPV_DAN_H

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DAN_SONGS 3
#define DAN_EXAMS 12
#define DAN_FRAME_MS (1000.0 / 60)
#define DAN_LUA_FRAME_MS (1000.0 / 120)

typedef enum { DAN_GAUGE, DAN_GOOD, DAN_OK, DAN_BAD, DAN_HITS, DAN_SCORE, DAN_COMBO, DAN_ROLLS } DanExamType;
#define DAN_GOLD_FULL -1  // a gold on the wrong side of its red, until dan_resolve
typedef struct { int red, gold; } DanBorder;
typedef struct {
  int type;               // DanExamType
  int less;               // pass below the border instead of from it on
  int per_song;
  DanBorder course;       // of a per-song exam, its first one
  DanBorder song[DAN_SONGS];
  int has[DAN_SONGS];     // which songs a per-song exam asks something of
} DanExam;

typedef struct {
  char sha256[65], id[33];
  char title[96], subtitle[96];
  int course;             // OtpvCourseInfo.course_id
  int side;               // 0 any, 1 or 2 one side of two, 3 the block for one player
  int hidden, available;
  // What dan_resolve_course found: a copy of the song, and which of its courses is played.
  OtpvSongEntry song;
  int slot;
} DanSong;

typedef struct {
  char id[64];
  int server;             // online.h's, 0 for a course of the device
  char title[96];
  int color, official;
  char code[8];
  int rank;               // the 段位 a server's course names (6 五級 .. 24 達人), or -1
  DanSong songs[DAN_SONGS];
  int song_count;
  DanExam exams[DAN_EXAMS];
  int exam_count;
  char error[192];        // why it cannot be played, "" when it can
  int gaiden;             // the 外传 entry: not a course, but where a code is typed
  char key[20];           // its attempts' (DanRecordStore.Key)
} DanCourse;

// ---- the pages of the select ----
enum { DAN_PAGE_LOCAL, DAN_PAGE_FANMADE, DAN_PAGE_OFFICIAL, DAN_PAGES };
typedef struct {
  DanCourse** courses;
  int count;
} DanPage;
typedef struct {
  DanPage pages[DAN_PAGES];
  int rank_max;           // the highest rank listed, -1 for none
} DanPages;

// The courses in `songs_dir`/Dan and those of the servers' lists (server_json[1] and [2], either may be
// NULL), their songs looked up among `songs`. Both are to be freed with dan_free_pages.
void dan_build_pages(DanPages* out, const char* songs_dir, const char* const server_json[3],
                     const OtpvSongEntry* songs, int song_count);
void dan_free_pages(DanPages* pages);
// The course a code fetched joins its server's page. Returns its index, -1 when it cannot be read.
int dan_insert(DanPages* pages, int server, const char* json, const OtpvSongEntry* songs, int song_count);
const char* dan_page_title(int page);
// Six capital letters or digits, or 0.
int dan_clean_code(const char* typed, char out[7]);
// "初段" in the interface's language; "" for a rank there is none of.
const char* dan_rank_name(int rank);
void dan_free_course(DanCourse* course);
DanCourse* dan_copy_course(const DanCourse* course);

// ---- exams ----
int dan_border(const DanExam* exam, int song, DanBorder* out);  // song -1: the course; 0 when it has none
DanBorder dan_resolve(const DanExam* exam, DanBorder border, int notes);
int dan_tier(const DanExam* exam, DanBorder border, int value);  // 0 failed, 1 red, 2 gold
typedef enum {
  DAN_BAR_EMPTY, DAN_BAR_UP_50, DAN_BAR_UP_80, DAN_BAR_UP_100, DAN_BAR_DOWN_80, DAN_BAR_DOWN_100,
  DAN_BAR_MAX, DAN_BAR_MAX_SOON, DAN_BAR_MAX_SOON2
} DanBar;
DanBar dan_bar(const DanExam* exam, DanBorder border, int value, int live, int near_end, int just_before_end);
void dan_caption(const DanExam* exam, int red, char* out, int size);

// ---- a run ----
typedef struct {
  int good, ok, bad, rolls, score, max_combo;
  int adlib_good, adlib_ok, mines;
} DanStats;
typedef struct {
  const DanCourse* course;
  int notes[DAN_SONGS], total_notes;
  DanStats finished[DAN_SONGS];
  int song;               // the one played
  DanStats current;
  int gauge;              // whole percent
  int failed[DAN_EXAMS];
  int ended;
} DanProgress;
typedef struct {
  int has_border;
  int red, gold, counter;
  float progress;
  DanBar bar;
  int failed;
  int song_counter[DAN_SONGS];
  float song_progress[DAN_SONGS];
  DanBar song_bar[DAN_SONGS];
} DanView;

void dan_progress_start(DanProgress* p, const DanCourse* course, const int* notes);
int dan_progress_update(DanProgress* p, const DanStats* song, int gauge);  // how many exams failed just now
int dan_progress_end_song(DanProgress* p);                                 // as well
void dan_progress_next(DanProgress* p);
DanStats dan_total(const DanProgress* p);
int dan_value(const DanProgress* p, const DanExam* exam, int song);
void dan_view(const DanProgress* p, int exam, int live, DanView* out);
int dan_verdict(const DanProgress* p);  // 0 failed, 1..3 red, 4..6 gold: with 不可, none, only 良

// ---- records ----
typedef struct { int attempts, verdict, score, arrival; } DanBest;
typedef struct { int has[DAN_EXAMS][DAN_SONGS], value[DAN_EXAMS][DAN_SONGS]; } DanExamBests;
DanBest dan_best(const char* path, const DanCourse* course);
void dan_exam_bests(const char* path, const DanCourse* course, DanExamBests* out);
// Adds the attempt, and returns the best before it.
DanBest dan_save(const char* path, const DanProgress* p, int verdict, double gauge_points);

// ---- the select (DanSelectFlow) ----
typedef enum { DAN_BROWSING, DAN_CONFIRM, DAN_OPTIONS, DAN_STARTED, DAN_LEFT } DanSelectPhase;
typedef enum { DAN_CHOICE_OPTION, DAN_CHOICE_YES, DAN_CHOICE_NO } DanChoice;
#define DAN_SLIDE_MS 166.0
typedef struct {
  int count, selected;
  DanSelectPhase phase;
  DanChoice cursor;
  double confirm_at, moved_at;
  int last_move;
} DanSelect;
void dan_select_start(DanSelect* f, int count, int selected);
int dan_select_move(DanSelect* f, int delta, double now);
int dan_select_open(DanSelect* f, double now);
int dan_select_ready(const DanSelect* f, double now);  // the confirmation takes input
int dan_select_choice(DanSelect* f, int delta, double now);
int dan_select_decide(DanSelect* f, double now);       // DanChoice, or -1
int dan_select_back(DanSelect* f);

// ---- the doors between songs (DanBetween) ----
#define DAN_BETWEEN_OPEN_MS (199 * DAN_FRAME_MS)
#define DAN_BETWEEN_MS (364 * DAN_FRAME_MS)

// ---- the result (DanResultFlow) ----
typedef enum { DAN_RESULT_SONGS, DAN_RESULT_TOTALS, DAN_RESULT_CELEBRATING, DAN_RESULT_CONGRATS, DAN_RESULT_LEFT } DanResultPhase;
#define DAN_STAMP_MS (89 * DAN_FRAME_MS)
#define DAN_PAGE_FADE_MS 500.0
typedef struct {
  int songs, digits;          // the longest total's
  int gauge_row, gauge_value;  // -1 for none
  int rows;
  double travel[DAN_EXAMS];
  int celebrates, congratulates;
  DanResultPhase phase;
  double started_at, songs_shown_at, totals_at, changed_at, celebrated_at, congrats_at;  // -1 before they come
  double totals_start, totals_end, stamp_at, voice_at;
  struct { double land, fill, fill_ms, number; } row[DAN_EXAMS];
  int skipped;
} DanResult;
void dan_result_start(DanResult* f, double now);  // the fields up to `congratulates` filled in
double dan_result_land(int song);
double dan_result_slide(double ms);               // a plate's way still to go
double dan_result_songs_time(const DanResult* f, double now);
double dan_result_page_time(const DanResult* f, double now);  // -1 before the second page
int dan_result_hit(DanResult* f, double now);
int dan_result_update(DanResult* f, double now);  // 1 when the screen is to leave
int dan_result_leave(DanResult* f);
double dan_result_share(const DanResult* f, int row, double on);
int dan_result_gauge(const DanResult* f, double on, int* landed);
double dan_result_roll(const DanResult* f, double on);
int dan_roll_digit(int digit, int place, double roll);  // -1 while it is hidden
double dan_travel(const DanExam* exam, const DanView* view, int songs);
double dan_fill_progress(const DanExam* exam, double progress, double share);
DanBar dan_fill_bar(double progress);
void dan_best_pill(double frame, float* y, float* alpha);
int dan_rank_glyphs(int rank, int out[2]);
const char* dan_verdict_name(int verdict);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_DAN_H
