#ifndef OTPV_SONGLIB_H
#define OTPV_SONGLIB_H

#include <stdint.h>

#include "lang.h"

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
  OTPV_NOTE_MINE = 12,   // C: not to be hit
  OTPV_NOTE_ADLIB = 15,  // F: a hidden bonus note
  OTPV_NOTE_KADON = 16,  // G: one don and one ka together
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
  int missed;      // its window passed without a hit, or a mine was left alone: it scrolls on
  int roll_hits;
  int skipped;     // practice began behind it
  int timed;       // 1: struck `offset_ms` off its time
  float offset_ms;
  int plain_kind;  // before the options turned its colour
  double beat;     // quarter notes from #START
  int moji;        // NoteMoji frame of the text under it, -1 for none
  int branch;      // the branch it stands in, -1 for the common part
  int route;       // 0 Normal, 1 Expert, 2 Master
  int number;      // its place in upstream's list of the notes, by which a replay names it
  int judged;      // OtpvSeat.judged when it was, or when it went by
} OtpvNote;

typedef struct {
  double time_ms;
  double bpm;
  double scroll;
  double scroll_y;
  int scroll_mode;
  double clock16;
  int visible;
  int branch, route;
  int branch_start;      // a route's first bar line
} OtpvBar;

typedef struct {
  double time_ms;
  double duration_ms;
  double move_x, move_y;
  double from_x, from_y;
} OtpvJudgeMove;

// #GOGOSTART / #GOGOEND.
typedef struct {
  double time_ms;
  int on;
  int branch, route;
} OtpvGogo;

// From time_ms the beat is `beat` plus the time since resume_ms at `bpm` (ChartTempo).
typedef struct {
  double time_ms, resume_ms;
  double beat, bpm;
  int branch, route;
} OtpvTempo;

// A BPM point of the BM/HB scroll clock (ChartClockPoint).
typedef struct {
  double time_ms, raw_ms;
  double clock16, bpm;
  int branch, route;
} OtpvClockPoint;

// #LANE_ALPHA.
typedef struct {
  double start_ms, end_ms;
  double alpha;
  int branch, route;
} OtpvLaneAlpha;

// BranchCondition, in its order.
typedef enum {
  OTPV_COND_ACCURACY, OTPV_COND_DRUMROLL, OTPV_COND_SCORE, OTPV_COND_PERCENT_PERFECT,
  OTPV_COND_JUDGE_PERFECT, OTPV_COND_JUDGE_GOOD, OTPV_COND_JUDGE_BAD, OTPV_COND_BALLOON_HITS,
  OTPV_COND_NONE
} OtpvCondition;

typedef struct {
  double time_ms, end_ms;
  int condition;         // OtpvCondition
  int big_only, less;
  double expert, master;
  int hold[3];           // #LEVELHOLD in the route
  int routes[3];         // the route played for each one asked for
  int selected;          // the route decided, -1 until then (branch.c)
} OtpvBranch;

// PlaySession.TimelineEvent, in order of time and then of kind.
enum { OTPV_EVENT_LEVEL_HOLD = 0, OTPV_EVENT_BRANCH = 1, OTPV_EVENT_SECTION = 2 };
typedef struct {
  double time_ms;
  int kind;
  int branch;
} OtpvChartEvent;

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
  int best_counts[4]; // 良 可 不可 連打 of the best score
  int has_counts;     // a best kept before the counts were stored has none
  uint64_t score_key;
  int has_branch;     // chart has #BRANCHSTART
  int side;           // an online chart's: 0 for one player, 1 or 2 one side of two
  uint64_t block;     // tells an online chart's notes from those of its other versions, 0 for a local one
} OtpvCourseInfo;

#define OTPV_MAX_COURSES 5
#define OTPV_MAX_LOCAL_SONGS 600

typedef struct {
  char title[96];       // these two in the interface's language: songlib_name_songs
  char subtitle[96];
  char maker[128];
  char genre[48];
  int genre_frame;      // OnlineManager.GenreFrame: the board and backdrop it wears (0..8)
  int folder;           // index into the library's folders
  double demo_start;    // DEMOSTART, seconds
  double bpm;
  double offset_sec;
  char ogg_path[256];
  char tja_path[256];
  char jacket[300];     // PREIMAGE path (or same-name .png fallback)
  int builtin_idx;      // >= 0 if built-in fallback chart
  int num_courses;
  OtpvCourseInfo courses[OTPV_MAX_COURSES];
  // What a search looks through, one text a line: titles, subtitles, makers; "#n" is a number a
  // keyword must equal. Its owner is the library the song came with.
  const char* search;
  // Which lines of `search` the title (0) and the subtitle (1) are: the chart's own, then by Lang. The line's place
  // plus 2; 1 for an empty text, 0 where nothing is known and the text stays as it is.
  uint16_t names[2][1 + LANGUAGES];
  // A chart of an online source (online.h): its source from 1 on, 0 for a local song, and its id.
  // ogg_path and tja_path are filled in once its files are here, and OFFSET is the server's.
  int server;
  char online_id[33];
} OtpvSongEntry;

// SongFolder: folder 0 is the Local source; the others are the library's box.def folders, each
// followed by the folders inside it. The online sources follow, each with its categories and playlists.
#define OTPV_MAX_FOLDERS 192
typedef struct {
  char title[96];              // in the interface's language: songlib_name_folders
  char names[LANGUAGES][96];   // it in each, all of them or none: a directory's name, a search's folder
  const char* text;            // an N_() instead of them: the game's own folder
  int genre;   // GenreFrame, 0 for none
  int parent;  // -1 for a source folder
  int server;            // the OtpvSongEntry.server of an online source and of what is in it, 0 for the device's
  char category[33];     // a catalog category's id, "" for everything else
  int playlist;          // its songs are listed in other folders of the source too
  char cover[65];        // and it may have a picture of its own: online_folder_cover's, "" without
  int search;            // a source's part of a search's results
  const int* songs;      // the songs right in it, as indices into the library
  int song_count;
  char preset[48];  // SongFolder.ScenePreset: the backdrop for the charts in it that ask for none, "" for none
} OtpvFolder;

typedef struct {
  OtpvNote* notes;
  int note_count;
  OtpvBar* bars;
  int bar_count;
  OtpvGogo* gogos;
  int gogo_count;
  OtpvJudgeMove* judge_moves;
  int judge_move_count;
  OtpvTempo* tempos;
  int tempo_count;
  OtpvClockPoint* clocks;
  int clock_count;
  OtpvLaneAlpha* lane_alphas;
  int lane_alpha_count;
  OtpvBranch* branches;
  int branch_count;
  OtpvChartEvent* events;
  int event_count;
  char background[300];  // BGIMAGE's path, "" for none
  char preset[48];       // SCENEPRESET
  char* lyrics;          // the paths of LYRICS' files, one to a line; NULL for none
  double bpm;
  double offset_ms;
  double duration_ms;
  double level;
  int course_id;
  int total_hittable;
  int balloon_total;
  int has_branch;
} OtpvLoadedChart;

// Where songlib_scan keeps what it made of the charts, to read only new and changed ones the next time.
void songlib_keep_scan(const char* path);
int songlib_scan(const char* songs_dir, OtpvSongEntry* out, int max_songs, OtpvFolder* folders,
                 int* folder_count);
// Frees what a scan made for the search of its songs, which leaves them without it.
void songlib_free_search(OtpvSongEntry* songs, int count);
// OnlineManager.NameFolders, SongDisplay: the titles in the language of now. A scan and the servers' lists come
// with them; it is for after lang_choose, and on the game's thread.
void songlib_name_songs(OtpvSongEntry* songs, int count);
void songlib_name_folders(OtpvFolder* folders, int count);
// What the chart itself calls the song, whatever the language.
void songlib_own_names(const OtpvSongEntry* song, char title[96], char subtitle[96]);
// How many songs that scan has found so far, for any thread to ask.
int songlib_scanned(void);
// Lists each folder's songs from their `folder`. The lists live in the array returned, for free().
int* songlib_link_folders(const OtpvSongEntry* songs, int count, OtpvFolder* folders, int folder_count);
// OnlineManager.GenreFrame.
int songlib_genre_frame(const char* genre);
// One of a song's courses, its score kept under `key`.
void songlib_set_course(OtpvCourseInfo* c, int course_id, double level, const char* key);
// The block one player plays alone: the course's single one, else its 1P one, else its 2P one.
int songlib_load_chart(const OtpvSongEntry* entry, int course_slot, OtpvLoadedChart* out);
// SongDefinition.ParseBlock: that side's block (0 single, 1 P1, 2 P2) and no other in its place; 0 when there is none.
int songlib_load_side(const OtpvSongEntry* entry, int course_slot, int side, OtpvLoadedChart* out);
void songlib_free_chart(OtpvLoadedChart* c);
// The seconds of its music at which a note of any of its courses is struck, on every route, in no order. For free().
int songlib_note_times(const OtpvSongEntry* entry, double** out);
// NoteMoji.Assign, after the options changed the notes' kinds (PlayOptions.cs).
void songlib_assign_moji(OtpvLoadedChart* c);

void songlib_load_scores(const char* path, OtpvSongEntry* songs, int count);

// Finds the course a best belongs to, so that putting the bests on thousands of songs costs what was played and not
// what there is. Made on the thread that makes the songs.
typedef struct {
  uint64_t key;     // OtpvCourseInfo.score_key
  int song, course;
} OtpvScorePlace;
typedef struct {
  OtpvScorePlace* places;  // in the order of their keys
  int count;
  uint8_t* scored;         // of each song, whether one of its courses may have a best
  int songs;
} OtpvScoreIndex;
int songlib_index_scores(const OtpvSongEntry* songs, int count, OtpvScoreIndex* out);  // 0 without the memory
void songlib_free_index(OtpvScoreIndex* index);
// The first place of a key, NULL for none; those with the same key follow it.
const OtpvScorePlace* songlib_place(const OtpvScoreIndex* index, uint64_t key);
// No best on any of the songs. `songs` are those the index was made of, or as many of the first as there is room for.
void songlib_clear_bests(OtpvSongEntry* songs, int count, OtpvScoreIndex* index);
// The device's own bests, from memory: they were read with songlib_load_scores.
void songlib_show_scores(OtpvSongEntry* songs, int count, OtpvScoreIndex* index);
// The best is raised at once; its files, on the memory card, are for songlib_write_scores.
void songlib_save_score(const char* path, OtpvSongEntry* entry, int course_slot,
                        int score, int crown, int rank, const int counts[4]);
// Writes what was saved, on any thread; nothing if there is nothing. songlib_load_scores does so first.
void songlib_write_scores(void* unused);
void songlib_prepare(void);  // its lock; before the network starts (threads_vita.h)

#ifdef __cplusplus
}

#include <string>
#include <vector>
// The files under a directory whose names end so, in ordinal order of their paths.
std::vector<std::string> songlib_files(const std::string& dir, const char* suffix);
// A file's text as UTF-8, "" when there is none.
std::string songlib_text(const std::string& path);
uint64_t songlib_hash(const std::string& text);
// Adds a line to a song's `search` text unless it is there. Returns its place in OtpvSongEntry.names.
uint16_t songlib_search_line(std::string* search, std::string line);
// Its titles (which 0) or subtitles (1): the chart's own, and the translations by Lang, a blank one for none.
void songlib_set_names(OtpvSongEntry* song, std::string* search, int which, const std::string& own, const std::string (&translated)[LANGUAGES]);
// string.IsNullOrWhiteSpace, for a translation that was left empty.
bool songlib_blank(const std::string& text);
#endif

#endif  // OTPV_SONGLIB_H
