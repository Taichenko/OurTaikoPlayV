// C interface to the Rust judgment core (port/rust).
//
// Link against libourtaiko_core.a built for armv7-sony-vita-newlibeabihf:
//   cargo build -Z build-std=std,panic_abort --target=armv7-sony-vita-newlibeabihf --release
//
// All chart times are seconds on the chart clock (the value the audio clock advances).
// Strings handed out by the library are borrowed and live as long as their owner; only the
// strings written to an `err` out-parameter must be released with ot_string_free.

#ifndef OURTAIKO_CORE_H
#define OURTAIKO_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { OT_JUDGMENT_NONE = -1, OT_JUDGMENT_GOOD = 0, OT_JUDGMENT_OK = 1, OT_JUDGMENT_BAD = 2, OT_JUDGMENT_ROLL = 3 };
enum { OT_FACE_REST = 0, OT_FACE_OPEN = 1, OT_FACE_ANGRY = 2, OT_FACE_CLOSED = 3 };
enum { OT_ROUTE_AUTO = -1, OT_ROUTE_NORMAL = 0, OT_ROUTE_EXPERT = 1, OT_ROUTE_MASTER = 2 };

typedef struct OtSong OtSong;
typedef struct OtSession OtSession;

typedef struct OtNote {
  int32_t kind;  // TJAParser NoteKind: 1 Don, 2 Ka, 3 BigDon, 4 BigKa, 5 Roll, 6 BigRoll, 7 Balloon, 9 Kusudama
  double time;
  double end_time;
  double beat;
  double bpm;
  int32_t balloon_hits;
  int32_t moji;  // -1 = no text under the note
  bool is_ka;
  bool is_big;
  bool is_long;
  bool is_balloon;
  bool display;
} OtNote;

typedef struct OtJudged {
  uint32_t note;
  int32_t judgment;  // OT_JUDGMENT_*
  bool missed;
  bool exploded;
  bool has_offset;
  double offset_ms;  // positive = late
} OtJudged;

// One note to draw now, in the chart's 1920-design canvas units (see TJAParser-Rust scroll.rs).
typedef struct OtVisible {
  uint32_t index;
  double dx;       // distance from the judge point, positive = still scrolling in
  double dy;
  double tail_dx;  // == dx for a short note
  double tail_dy;
  int32_t kind;
  bool is_ka;
  bool is_big;
  bool is_long;
} OtVisible;

typedef struct OtSummary {
  uint32_t hits;
  uint32_t early;
  uint32_t late;
  bool has_mean;
  double mean_ms;
  bool has_deviation;
  double deviation_ms;
} OtSummary;

const char* ot_version(void);
void ot_string_free(char* s);

// Loads one course block ("Oni"/"Hard"/"Normal"/"Easy"/"Edit"). NULL on failure, message in *err.
OtSong* ot_load(const char* tja_utf8, size_t len, const char* course, char** err);
void ot_song_free(OtSong* song);
const char* ot_song_title(const OtSong* song);
const char* ot_song_hash(const OtSong* song);
int32_t ot_song_level(const OtSong* song);
double ot_song_duration(const OtSong* song);
uint32_t ot_note_count(const OtSong* song);
bool ot_note(const OtSong* song, uint32_t index, OtNote* out);

// forced_route: OT_ROUTE_AUTO to follow the chart's branch conditions. rate: 1.0 = normal speed.
OtSession* ot_play(const OtSong* song, int32_t forced_route, double rate, char** err);
void ot_session_free(OtSession* session);

uint32_t ot_advance(OtSession* session, double time, bool auto_play, OtJudged* out, size_t cap);
// Notes to draw at `time`; pass ot_travel_default() for `travel`. Returns the count written.
uint32_t ot_visible(OtSession* session, double time, double travel, OtVisible* out, size_t cap);
double ot_travel_default(void);
double ot_note_half_width(void);
double ot_measure_width(void);
uint32_t ot_hit(OtSession* session, bool ka, double time, int32_t* judgment_out, OtJudged* out, size_t cap);
void ot_summary(const OtSession* session, OtSummary* out);
double ot_bpm_at(const OtSession* session, double time);
int32_t ot_gogo_at(const OtSession* session, double time, double* progress);
int32_t ot_face_at(const OtSession* session, double time);
bool ot_note_shown(const OtSession* session, const OtSong* song, uint32_t index);

#ifdef __cplusplus
}
#endif

#endif  // OURTAIKO_CORE_H
