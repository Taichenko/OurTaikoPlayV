// TJA chart core — portable C++17 port of OurTaiko.TjaParser (v0.23.0) semantics.
//
// No platform dependency, no exceptions, no iostream: this file must compile unchanged
// for arm-vita-eabi (VitaSDK, newlib) and for the host (used to cross-check against the
// original C# parser via tools/tja_dump).
//
// Dialect notes (verified against OurTaiko.TjaParser/Runtime/TjaParser.cs + NoteMoji.cs):
//   note chars  : 0 empty | 1 Don | 2 Ka | 3 BigDon | 4 BigKa | 5 Roll | 6 BigRoll
//                 | 7 Balloon | 8 long-note end | 9 Kusudama
//   header keys : TITLE SUBTITLE ARTIST GENRE MAKER BPM OFFSET DEMOSTART WAVE BGMOVIE BGIMAGE
//                 COURSE LEVEL BALLOON BALLOONNOR BALLOONEXP BALLOONMAS PREIMAGE
//   commands    : #START #END #MEASURE n/d #BPMCHANGE v #SCROLL v #GOGOSTART #GOGOEND
//                 #SECTION #LEVELHOLD #BRANCHSTART cond,v1,v2[,l|m] #N #E #M #BRANCHEND #DELAY v
//                 #BARLINEOFF #BARLINEON #NM/BM/HBSCROLL #SUDDEN #JPOSSCROLL #LANE_ALPHA
//
// Branches (TjaParser.cs StartBranch / SelectRoute / EndBranch): every route is read, each from
// the state #BRANCHSTART stood in; what a route holds carries its branch and route, everything
// else has branch -1. After #BRANCHEND the chart goes on from the route written last. Which
// route is played is the session's choice (port/app/src/branch.c).
//
// Times are milliseconds from #START on upstream's grid of a thousandth of a millisecond.

#ifndef OT_TJA_HPP
#define OT_TJA_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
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
  Mine = 12,   // C: not to be hit
  AdLib = 15,  // F: a hidden bonus note
  Kadon = 16,  // G: one don and one ka together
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
  int balloon_hits = 0;   // BALLOON list entry for balloons and kusudamas
  bool gogo = false;
  int branch = -1;        // the branch it stands in, -1 for the common part
  int route = 0;          // 0 Normal, 1 Expert, 2 Master; no meaning without a branch
  int moji = 0;           // NoteMoji frame of the text under it
  int number = 0;         // its place in upstream's list of the notes, by which a replay names it
};

struct BarLine {
  double time_ms = 0.0;
  double bpm = 120.0;
  double scroll = 1.0;
  double scroll_y = 0.0;
  uint8_t scroll_mode = 0;
  double scroll_clock16 = 0.0;
  bool visible = true;
  int branch = -1;
  int route = 0;
  bool branch_start = false;  // the first bar line of a route
  int number = 0;             // as Note.number
};

struct JudgeMove {
  double time_ms = 0.0;
  double duration_ms = 0.0;
  double move_x = 0.0, move_y = 0.0;   // OpenTaiko 1280-wide pixels
  double from_x = 0.0, from_y = 0.0;
};

// #GOGOSTART / #GOGOEND, in time order.
struct GogoEvent {
  double time_ms = 0.0;
  bool on = false;
  int branch = -1, route = 0;
};

// ChartTempo: from time_ms the beat is `beat` + the time since resume_ms at `bpm`.
struct Tempo {
  double time_ms = 0.0, resume_ms = 0.0;
  double beat = 0.0, bpm = 120.0;
  int branch = -1, route = 0;
};

// ChartClockPoint: a BPM point of the beat clock BM/HB notes scroll by.
struct ClockPoint {
  double time_ms = 0.0;   // on the grid of chart times
  double raw_ms = 0.0;    // not rounded
  double clock16 = 0.0;
  double bpm = 120.0;
  int branch = -1, route = 0;
};

// #LANE_ALPHA: the lane background's opacity goes to `alpha` from start_ms to end_ms.
struct LaneAlpha {
  double start_ms = 0.0, end_ms = 0.0;
  double alpha = 1.0;
  int branch = -1, route = 0;
};

// BranchCondition, in its order.
enum class Condition : uint8_t {
  Accuracy = 0, Drumroll, Score, PercentPerfect, JudgePerfect, JudgeGood, JudgeBad, BalloonHits, None
};

struct Branch {
  double time_ms = 0.0, end_ms = 0.0;
  double decision_ms = 0.0;    // when the route is chosen
  Condition condition = Condition::None;
  bool big_only = false, less = false;
  double expert = 0.0, master = 0.0;
  bool hold[3] = {false, false, false};  // #LEVELHOLD inside the route
  int routes[3] = {0, 1, 2};             // the route played for each one asked for
};

// What upstream's chart holds beyond what is played here, for chart_digest.cpp; read on request alone.
struct Exact {
  std::string refused;  // why upstream's parser gives no such block at all; empty where it does
  std::string course;   // TaikoChart.Course: as the file has it, but a number by its name, and up to a _
  std::vector<std::pair<int, int>> sections;  // the branch and route each #SECTION is on
  struct Entry { char kind; int number; };    // 'n' a note's head, 't' a long one's tail, 'b' a bar line; Note.number
  std::vector<std::vector<Entry>> lists;      // NoteLists: the common part, then each route of each branch, as written
  struct Long { int number; std::string score; };
  std::vector<Long> longs;                    // ChartNote.ScoreDuration, "num/den", by number
};

struct CourseChart {
  Course course = Course::Oni;
  Course records = Course::Oni;  // whose name its records are kept under: once COURSE:Ura was read as Oni
  double level = 0.0;
  double bpm = 120.0;       // BPM at #START
  int side = 0;             // #START's player: 0 single, 1 P1, 2 P2
  int balloon_total = 0;
  std::vector<Note> notes;
  std::vector<BarLine> bars;
  std::vector<GogoEvent> gogos;
  std::vector<Tempo> tempos;
  std::vector<ClockPoint> clocks;
  std::vector<LaneAlpha> lane_alphas;
  std::vector<Branch> branches;
  std::vector<double> sections;      // #SECTION on any route
  std::vector<double> level_holds;   // #LEVELHOLD outside a route
  std::vector<JudgeMove> judge_moves;
  // Counted on the common notes and each branch's Master route (ShinuchiScoring).
  int don = 0, ka = 0, big_don = 0, big_ka = 0, kadon = 0, roll = 0, balloon = 0, kusudama = 0;
  double duration_ms = 0.0;  // the last note's end, or end_ms without notes (SongEnd.Of)
  double end_ms = 0.0;       // where the last measure ends
  int measures = 0;
  bool has_branch = false;  // any #BRANCHSTART in this course
  std::shared_ptr<Exact> exact;
};

struct Song {
  std::string title, subtitle, artist, genre, maker;
  std::string wave, bgmovie, bgimage, preimage, scene_preset;
  std::vector<std::string> lyrics;  // the files named by the first LYRICS or LYRICFILE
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

// NoteMoji.Assign: gives every note its text again, as after a change of the notes' kinds. The notes
// are in time order.
void assign_moji(std::vector<Note>& notes, std::size_t branch_count);

// `text` need not be NUL-terminated; pass the byte length. Encoding is treated as UTF-8/ASCII
// for structural parsing (all structural characters are ASCII), so Shift-JIS files parse too.
struct ParseOptions {
  // A course is left with the block it is played on alone, unless this is set: then with the first of each side.
  bool sides = false;
  // For chart_digest.cpp: every block is kept in the file's order, with its Exact, and all times are from the music's
  // start, OFFSET taken off before they are put on the grid, as upstream has them.
  bool exact = false;
  const double* offset_sec = nullptr;  // with `exact`: instead of the file's OFFSET
};
ParseResult parse(const char* text, std::size_t len, const ParseOptions& options = {});

inline ParseResult parse(const std::string& s, const ParseOptions& options = {}) { return parse(s.data(), s.size(), options); }

// SeatBlocks.Reads: the CourseChart.side a seat (0: 1P, 1: 2P) plays, alone or as one of two, of those a course has
// (bit 1 << side of `sides`); -1 when there is none for it.
int seat_side(unsigned sides, int seat, bool together);

}  // namespace tja
}  // namespace ot

#endif  // OT_TJA_HPP
