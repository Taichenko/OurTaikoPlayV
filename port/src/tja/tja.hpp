// TJA chart core — portable C++17 port of OurTaiko.TjaParser (v0.23.0) semantics.
//
// No platform dependency, no exceptions, no iostream: this file must compile unchanged
// for arm-vita-eabi (VitaSDK, newlib) and for the host (used to cross-check against the
// original C# parser via tools/tja_dump).
//
// Dialect notes (verified against OurTaiko.TjaParser/Runtime/TjaParser.cs + NoteMoji.cs):
//   note chars  : 0 empty | 1 Don | 2 Ka | 3 BigDon | 4 BigKa | 5 Roll | 6 BigRoll
//                 | 7 Balloon | 8 long-note end | 9 Kusudama
//   header keys : TITLE SUBTITLE ARTIST GENRE MAKER BPM OFFSET DEMOSTART WAVE BGMOVIE
//                 COURSE LEVEL BALLOON PREIMAGE
//   commands    : #START #END #MEASURE n/d #BPMCHANGE v #SCROLL v #GOGOSTART #GOGOEND
//                 #SECTION #BRANCHSTART cond,v1,v2 #N #E #M #BRANCHEND #DELAY v
//                 #BARLINEOFF #BARLINEON (both parsed, no effect on note times)
//
// Branch handling for this slice: a branch block keeps the Master (#M) route when present,
// otherwise the Normal (#N) route; the discarded routes still advance the measure clock so
// that timing of everything after #BRANCHEND stays identical to the original parser.

#ifndef OT_TJA_HPP
#define OT_TJA_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ot {
namespace tja {

enum class NoteKind : uint8_t {
  None = 0,
  Don = 1,
  Ka = 2,
  BigDon = 3,
  BigKa = 4,
  Roll = 5,
  BigRoll = 6,
  Balloon = 7,
  LongEnd = 8,
  Kusudama = 9,
};

inline bool is_long_start(NoteKind k) {
  return k == NoteKind::Roll || k == NoteKind::BigRoll || k == NoteKind::Balloon ||
         k == NoteKind::Kusudama;
}
inline bool is_hittable(NoteKind k) {
  return k == NoteKind::Don || k == NoteKind::Ka || k == NoteKind::BigDon || k == NoteKind::BigKa;
}

enum class Course : uint8_t { Easy = 0, Normal = 1, Hard = 2, Oni = 3, Edit = 4 };

const char* course_name(Course c);

struct Note {
  NoteKind kind = NoteKind::None;
  double time_ms = 0.0;   // ms from #START (song clock, OFFSET not applied)
  double beat = 0.0;      // quarter-note beats from #START
  double bpm = 0.0;       // BPM in effect at the note
  double scroll = 1.0;    // #SCROLL X in effect at the note
  double scroll_y = 0.0;  // #SCROLL Y (complex second component)
  uint8_t scroll_mode = 0;    // 0 #NMSCROLL, 1 #BMSCROLL, 2 #HBSCROLL (ScrollMode)
  double scroll_clock16 = 0.0;     // beat clock at the note, in sixteenths
  double end_scroll_clock16 = 0.0; // beat clock at the tail of a long note
  double sudden_show = 1e30;       // #SUDDEN show time (seconds); 1e30 = unset
  double sudden_move = 1e30;       // #SUDDEN move time (seconds); 1e30 = unset
  double end_ms = 0.0;    // for long notes: end of the roll/balloon (== time_ms otherwise)
  int balloon_hits = 0;   // BALLOON list entry for Balloon notes
  bool gogo = false;
};

struct BarLine {
  double time_ms = 0.0;
  double bpm = 120.0;
  double scroll = 1.0;
  double scroll_y = 0.0;
  uint8_t scroll_mode = 0;
  double scroll_clock16 = 0.0;
  bool visible = true;
};

struct JudgeMove {
  double time_ms = 0.0;
  double duration_ms = 0.0;
  double move_x = 0.0, move_y = 0.0;   // OpenTaiko 1280-wide pixels
  double from_x = 0.0, from_y = 0.0;
};

struct GogoRange {
  double start_ms = 0.0;
  double end_ms = 0.0;
};

struct CourseChart {
  Course course = Course::Oni;
  double level = 0.0;
  int balloon_total = 0;
  std::vector<Note> notes;
  std::vector<BarLine> bars;
  std::vector<GogoRange> gogos;
  std::vector<JudgeMove> judge_moves;
  int don = 0, ka = 0, big_don = 0, big_ka = 0, roll = 0, balloon = 0, kusudama = 0;
  double duration_ms = 0.0;
  int measures = 0;
  bool has_branch = false;  // any #BRANCHSTART in this course
};

struct Song {
  std::string title, subtitle, artist, genre, maker;
  std::string wave, bgmovie, preimage;
  double bpm = 120.0;
  double offset_sec = 0.0;
  double demo_start_sec = 0.0;
  std::vector<CourseChart> courses;
};

struct ParseResult {
  Song song;
  bool ok = false;
  std::string error;
  std::vector<std::string> warnings;
};

// `text` need not be NUL-terminated; pass the byte length. Encoding is treated as UTF-8/ASCII
// for structural parsing (all structural characters are ASCII), so Shift-JIS files parse too.
ParseResult parse(const char* text, std::size_t len);

inline ParseResult parse(const std::string& s) { return parse(s.data(), s.size()); }

}  // namespace tja
}  // namespace ot

#endif  // OT_TJA_HPP
