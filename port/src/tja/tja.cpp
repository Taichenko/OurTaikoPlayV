#include <cmath>
#include "tja.hpp"
#include "fraction.hpp"
#include "lines.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace ot {
namespace tja {
namespace {

// ---------------------------------------------------------------- small helpers

// Upstream sorts its notes, and its bar lines, with List<T>.Sort, which leaves those of one time (the
// routes of a branch) in an order of its own. A replay names notes by their place in that list, so the
// sort is followed step by step (.NET's ArraySortHelper: introspective sort, by comparisons alone).
struct ListSort {
  struct Item { double time; int index; };
  std::vector<Item> v;

  bool less(const Item& a, const Item& b) const { return a.time < b.time; }
  void order(int a, int b) { if (a != b && less(v[b], v[a])) std::swap(v[a], v[b]); }

  void insertion(int lo, int hi) {
    for (int i = lo; i < hi; ++i) {
      const Item t = v[i + 1];
      int j = i;
      for (; j >= lo && less(t, v[j]); --j) v[j + 1] = v[j];
      v[j + 1] = t;
    }
  }

  void down_heap(int i, int n, int lo) {
    const Item d = v[lo + i - 1];
    while (i <= n / 2) {
      int child = 2 * i;
      if (child < n && less(v[lo + child - 1], v[lo + child])) ++child;
      if (!less(d, v[lo + child - 1])) break;
      v[lo + i - 1] = v[lo + child - 1];
      i = child;
    }
    v[lo + i - 1] = d;
  }

  void heap(int lo, int hi) {
    const int n = hi - lo + 1;
    for (int i = n / 2; i >= 1; --i) down_heap(i, n, lo);
    for (int i = n; i > 1; --i) {
      std::swap(v[lo], v[lo + i - 1]);
      down_heap(1, i - 1, lo);
    }
  }

  int partition(int lo, int hi) {
    const int middle = lo + (hi - lo) / 2;
    order(lo, middle);
    order(lo, hi);
    order(middle, hi);
    const Item pivot = v[middle];
    std::swap(v[middle], v[hi - 1]);
    int left = lo, right = hi - 1;
    while (left < right) {
      while (less(v[++left], pivot)) {}
      while (less(pivot, v[--right])) {}
      if (left >= right) break;
      std::swap(v[left], v[right]);
    }
    if (left != hi - 1) std::swap(v[left], v[hi - 1]);
    return left;
  }

  void intro(int lo, int hi, int depth) {
    while (hi > lo) {
      const int size = hi - lo + 1;
      if (size == 2) return order(lo, hi);
      if (size == 3) {
        order(lo, hi - 1);
        order(lo, hi);
        return order(hi - 1, hi);
      }
      if (size <= 16) return insertion(lo, hi);
      if (depth-- == 0) return heap(lo, hi);
      const int p = partition(lo, hi);
      intro(p + 1, hi, depth);
      hi = p - 1;
    }
  }

  void sort() {
    int log2 = 0;
    for (std::size_t n = v.size(); n; n >>= 1) ++log2;
    if (v.size() > 1) intro(0, (int)v.size() - 1, 2 * log2);
  }
};

template <class T>
void number_as_listed(std::vector<T>& notes) {
  ListSort list;
  list.v.reserve(notes.size());
  for (std::size_t i = 0; i < notes.size(); ++i) list.v.push_back({notes[i].time_ms, (int)i});
  list.sort();
  for (std::size_t i = 0; i < list.v.size(); ++i) notes[(std::size_t)list.v[i].index].number = (int)i;
}

// Leading '#COMMAND' of a line, uppercased, without the argument.
std::string command_name(const std::string& line) {
  if (line.empty() || line[0] != '#') return std::string();
  std::size_t sp = 1;
  while (sp < line.size() && line[sp] != ' ' && line[sp] != '\t') ++sp;
  return upper(line.substr(1, sp - 1));
}

// The white space int.TryParse and double.TryParse let pass, which is less than Trim takes.
std::string narrow_trim(const std::string& s) {
  const char* const SPACE = " \t\n\v\f\r";
  const std::size_t a = s.find_first_not_of(SPACE);
  return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(SPACE) - a + 1);
}

// double.TryParse: a decimal number, infinity or nan, and nothing else.
bool plain_double(const std::string& written, double* out) {
  const std::string s = narrow_trim(written);
  std::size_t i = 0, digits = 0;
  const auto run = [&] {
    const std::size_t from = i;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
    return i - from;
  };
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
  const std::string word = upper(s.substr(i, 9));
  if (word == "INFINITY" || word == "NAN") {
    *out = word == "NAN" ? NAN : s[0] == '-' ? -INFINITY : INFINITY;
    return true;
  }
  digits = run();
  if (i < s.size() && s[i] == '.') ++i, digits += run();
  if (!digits) return false;
  if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
    ++i;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
    if (!run()) return false;
  }
  if (i != s.size()) return false;
  *out = std::strtod(s.c_str(), nullptr);
  return true;
}

// TjaNumber.Normalize: a comma within is a decimal point, those at the end are nothing.
std::string plain_number(const std::string& s) {
  std::string t = trim(s);
  while (!t.empty() && (t.back() == ',' || t.back() == ' ')) t.pop_back();
  for (char& c : t) if (c == ',') c = '.';
  return t;
}

// TjaNumber.TryParse.
bool read_double(const std::string& s, double* out) { return plain_double(plain_number(s), out); }

// For what upstream gives no chart without: where it does not read, the number it begins with, else `fallback`.
double to_double(const std::string& s, double fallback) {
  double v = 0.0;
  if (read_double(s, &v)) return v;
  char* end = nullptr;
  v = std::strtod(s.c_str(), &end);
  return end == s.c_str() ? fallback : v;
}

// A whole number and nothing else (int.TryParse, NumberStyles.Integer).
bool whole_int(const std::string& s, int* out) {
  const std::string t = narrow_trim(s);
  if (t.empty()) return false;
  char* end = nullptr;
  const long long v = std::strtoll(t.c_str(), &end, 10);
  if (end == t.c_str() || *end != 0 || v < INT32_MIN || v > INT32_MAX) return false;
  *out = (int)v;
  return true;
}

// TjaParser.Balloons: comma-separated whole numbers, read up to the first empty item; a number
// that does not read rejects the whole line.
bool balloon_list(const std::string& s, std::vector<int>& out) {
  out.clear();
  std::size_t from = 0;
  while (from <= s.size()) {
    std::size_t to = s.find(',', from);
    if (to == std::string::npos) to = s.size();
    const std::string item = s.substr(from, to - from);
    if (item.empty()) break;
    int v = 0;
    if (!whole_int(item, &v)) return false;
    out.push_back(v);
    from = to + 1;
  }
  return true;
}

NoteKind kind_of(char c) {
  switch (c) {
    case '1': return NoteKind::Don;
    case '2': return NoteKind::Ka;
    case '3': return NoteKind::BigDon;
    case '4': return NoteKind::BigKa;
    case '5': return NoteKind::Roll;
    case '6': return NoteKind::BigRoll;
    case '7': return NoteKind::Balloon;
    case '8': return NoteKind::LongEnd;
    case '9': return NoteKind::Kusudama;
    case 'A': return NoteKind::BigDon;   // big note with partner (TJAParser A)
    case 'B': return NoteKind::BigKa;
    case 'C': return NoteKind::Mine;
    case 'F': return NoteKind::AdLib;
    case 'G': return NoteKind::Kadon;
    default: return NoteKind::None;      // '0', 'E' and anything else
  }
}

// SongInfo.DifficultyOf: a name or a number, up to a _. One that is none is Oni here; upstream does not list the song.
Course course_of(const std::string& v) {
  const std::string u = upper(v.substr(0, v.find('_')));
  int number = 0;
  if (whole_int(u, &number) && number >= 0 && number < 5) return (Course)number;
  if (u == "EASY") return Course::Easy;
  if (u == "NORMAL") return Course::Normal;
  if (u == "HARD") return Course::Hard;
  if (u == "EDIT" || u == "URA" || u == "URAO") return Course::Edit;
  return Course::Oni;
}

// What COURSE was before it was read as upstream reads it, for CourseChart.records.
Course course_of_records(const std::string& u) {
  if (u == "EASY" || u == "0") return Course::Easy;
  if (u == "NORMAL" || u == "1") return Course::Normal;
  if (u == "HARD" || u == "2") return Course::Hard;
  if (u == "EDIT" || u == "URAO" || u == "4") return Course::Edit;
  return Course::Oni;
}

// ---------------------------------------------------------------- timing

// The grid of chart times: a thousandth of a millisecond (TjaTime.OnGrid).
double on_grid(double ms) { return std::round(ms * 1000.0) / 1000.0; }

// TjaParser.TimingState: a place is its run's start plus the run's share of the measure, in one
// multiplication and one division, and the starts are summed with what each sum loses carried
// over, so the same rhythm written on another grid stands at the same times.
struct Timing {
  double ms = 0.0, beat = 0.0, clock16 = 0.0;
  double bpm = 120.0, measure = 1.0;
  double scroll = 1.0, scroll_y = 0.0;
  int mode = 0;            // 0 NM, 1 BM, 2 HB
  double sudden_show = 1e30, sudden_move = 1e30;
  bool barline = true, gogo = false;
  double offset_ms = 0.0;  // ParseOptions.exact

  double start[3] = {0, 0, 0}, lost[3] = {0, 0, 0}, run_whole[3] = {0, 0, 0};
  double run_bpm = 0.0, run_measure = 0.0;
  int run_slots = 0, run_count = 0;

  double part(int i) const {
    return run_count == run_slots ? run_whole[i] : run_whole[i] * run_count / run_slots;
  }
  double sum(int i, double x, double* loses) const {
    const double s = start[i], y = x + lost[i], t = s + y, b = t - s, a = t - b;
    *loses = (s - a) + (y - b);
    return t;
  }
  void end_run() {
    if (run_count == 0) return;
    for (int i = 0; i < 3; ++i) {
      double l;
      start[i] = sum(i, part(i), &l);
      lost[i] = l;
    }
    run_count = 0;
  }
  // One slot of a measure divided in `slots`.
  void step(int slots) {
    if (run_count == 0 || slots != run_slots || bpm != run_bpm || measure != run_measure) {
      end_run();
      run_slots = slots; run_bpm = bpm; run_measure = measure;
      run_whole[0] = 15000.0 / bpm * measure * 16.0;
      run_whole[1] = 4.0 * measure;
      run_whole[2] = measure * 16.0;
    }
    ++run_count;
    double l;
    ms = sum(0, part(0), &l);
    beat = sum(1, part(1), &l);
    clock16 = sum(2, part(2), &l);
  }
  // A length of its own: an empty measure, a #DELAY.
  void move(double dms, double dbeat, double d16) {
    end_run();
    const double x[3] = {dms, dbeat, d16};
    for (int i = 0; i < 3; ++i) {
      double l;
      start[i] = sum(i, x[i], &l);
      lost[i] = l;
    }
    ms = start[0]; beat = start[1]; clock16 = start[2];
  }
  void move_measure() { move(15000.0 / bpm * measure * 16.0, 4.0 * measure, measure * 16.0); }
  double now() const { return on_grid(ms - offset_ms); }
};

// Regex.Replace(s, "inf(?:inity)?", "Infinity", IgnoreCase)
std::string with_infinity(const std::string& s) {
  const std::string u = upper(s);
  std::string out;
  for (std::size_t i = 0; i < s.size();) {
    const int size = u.compare(i, 8, "INFINITY") == 0 ? 8 : u.compare(i, 3, "INF") == 0 ? 3 : 0;
    if (size) out += "Infinity";
    else out += s[i];
    i += size ? size : 1;
  }
  return out;
}

// TjaParser.ComplexParts: a new part begins at a sign, or after a space; but the sign of an exponent.
std::vector<std::string> complex_parts(const std::string& s) {
  const auto exponent = [&](std::size_t i) { return s[i] == 'e' || s[i] == 'E'; };
  std::vector<std::string> parts;
  std::size_t from = 0;
  bool after_space = true;  // or at the start
  for (std::size_t i = 0; i < s.size();) {
    std::size_t to = i;
    while (const std::size_t n = space_at(s, to)) to += n;
    if (!after_space && !exponent(i - 1) && to < s.size() && (s[to] == '+' || s[to] == '-' || (to > i && !exponent(to)))) {
      parts.push_back(s.substr(from, i - from));
      from = to;
    }
    after_space = to > i;
    i = to > i ? to : i + 1;
  }
  parts.push_back(s.substr(from));
  return parts;
}

// TjaParser.Scroll: a real number, or a complex one: X+Yi, X Yi, Yi. false, with nothing read, for anything else.
bool read_scroll(const std::string& s, double* x, double* y) {
  double read[2] = {0.0, 0.0};
  if (s.find('i') == std::string::npos) {
    if (!read_double(with_infinity(s), &read[0])) return false;
  } else {
    const std::vector<std::string> parts = complex_parts(s);
    const std::size_t first = !parts[0].empty() && parts[0].back() == 'i';
    for (std::size_t k = first; k < 2 && k - first < parts.size(); ++k) {
      std::string part = with_infinity(parts[k - first]);
      part.erase(std::remove(part.begin(), part.end(), ' '), part.end());
      if (k == 1 && !part.empty() && part.back() == 'i') {
        while (!part.empty() && part.back() == 'i') part.pop_back();
        if (part.empty() || part.back() == '+' || part.back() == '-') part += '1';
      }
      if (!plain_double(part, &read[k])) return false;
    }
  }
  *x = read[0];
  *y = read[1];
  return true;
}

void split_blanks(const std::string& s, std::vector<std::string>& out) {
  std::size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    std::size_t j = i;
    while (j < s.size() && s[j] != ' ' && s[j] != '\t') ++j;
    if (j > i) out.push_back(s.substr(i, j - i));
    i = j;
  }
}

// ---------------------------------------------------------------- NoteMoji.cs: the text under each note
enum { kDon = 0, kDonShort = 1, kKo = 2, kKa = 3, kKaShort = 4, kBigDon = 5, kBigKa = 6,
       kRoll = 7, kBigRoll = 8, kBalloon = 9, kKusudama = 11, kKadon = 12 };

static double moji_gap(const std::vector<Note*>& n, int i) { return n[i + 1]->beat - n[i]->beat; }
static bool moji_eighth(const std::vector<Note*>& n, int i) {
  return i >= 0 && i + 1 < (int)n.size() && std::fabs(moji_gap(n, i) - 0.5) <= 1e-3;
}
// Whether n[i + 1] continues the stream of n[i]. A long note may end a stream, never continue one.
static bool moji_joins(const std::vector<Note*>& n, int i, bool dense) {
  if (i + 1 >= (int)n.size() || is_long_start(n[i]->kind)) return false;
  if (dense) return moji_gap(n, i) < 0.5 - 1e-3;
  return std::fabs(moji_gap(n, i) - 0.5) <= 1e-3 && !moji_joins(n, i + 1, true);
}
static int moji_base(NoteKind k) {
  switch (k) {
    case NoteKind::BigDon: return kBigDon;
    case NoteKind::BigKa: return kBigKa;
    case NoteKind::Roll: return kRoll;
    case NoteKind::BigRoll: return kBigRoll;
    case NoteKind::Balloon: return kBalloon;
    case NoteKind::Kusudama: return kKusudama;
    case NoteKind::Kadon: return kKadon;
    case NoteKind::Mine: return -1;  // drawn bare, but in its place in a stream
    default: return kDon;
  }
}
static void moji_stream(const std::vector<Note*>& n, int start, int end, bool dense) {
  for (int i = start; i <= end; ++i) {
    // The last note is ドン／カッ unless it follows within a twenty-fourth.
    const bool full = i == end && (i == start || moji_gap(n, i - 1) > 1.0 / 6 + 1e-3);
    n[i]->moji = n[i]->kind == NoteKind::Don ? (full ? kDon : kDonShort)
               : n[i]->kind == NoteKind::Ka ? (full ? kKa : kKaShort) : moji_base(n[i]->kind);
  }
  // コ only in streams of small dons; a dense one may end on a long note.
  const bool before_long = dense && is_long_start(n[end]->kind);
  const int dons = end - start + (before_long ? 0 : 1);
  for (int i = start; i < start + dons; ++i)
    if (n[i]->kind != NoteKind::Don) return;
  bool alternate;
  if (!dense) alternate = dons == 3 && !(moji_eighth(n, start - 1) && moji_eighth(n, end));
  else if (before_long) alternate = dons >= 10 && dons % 2 == 0;
  else alternate = dons == 3 || (dons >= 11 && dons % 2 == 1);
  if (!alternate) return;
  for (int i = start + 1; i < start + dons; i += 2) n[i]->moji = kKo;
}

// ---------------------------------------------------------------- ParseOptions.exact

// The clock long notes score by (TimingState.ScoreTime and what it runs on), in fractions.
struct ScoreClock {
  Fraction time, measure{1}, beat_micros{500000}, position;  // position: since the measure's start, in beats
  int slots = 0, steps = 0;                                  // taken since, all of one length

  Fraction beats() const { return measure * Fraction(Whole(4), Whole((uint64_t)slots)); }
  void settle() {
    if (!steps) return;
    const Fraction by = beats() * Fraction((uint64_t)steps);
    steps = 0;
    position = position + by;
    time = time + beat_micros * by;
  }
  void step(int of) { slots = of; ++steps; }
  void set_bpm(const Fraction& bpm) { beat_micros = (Fraction(60000000) / bpm + Fraction(Whole(1), Whole(2))).floor(); }
};

struct ExactReader {
  Exact* out = nullptr;
  std::string bpm, offset, level, course = "Oni";  // the headers as written
  bool has_bpm = false, has_offset = false, has_level = false;
  const double* given_offset = nullptr;
  ScoreClock clock, branch_clock;
  std::vector<std::pair<int, Fraction>> open;                     // long notes: their place as written, the clock at their head
  std::vector<std::pair<int, std::string>> longs;
  struct Entry { int list; char kind; int at; };                  // `at`: the place as written
  std::vector<Entry> entries;
};

struct Parser {
  Song* song = nullptr;
  std::unique_ptr<ExactReader> exact;
  std::vector<std::string>* warnings = nullptr;

  // Headers in force for the next #START.
  Course course = Course::Oni, records = Course::Oni;
  double level = 0.0;
  int start_mode = 0;
  bool seen_course = false;
  std::vector<int> balloons[3], global_balloons[3];

  // The block being read.
  bool in_body = false;
  int course_index = -1;
  Timing t, branch_start;
  int route = 0;
  bool has_route = false, branch_bar = false;
  int branch = -1;                      // index into chart()->branches, -1 outside
  bool routes_seen[3] = {false, false, false};
  std::size_t balloon_index[3] = {0, 0, 0};
  int open_roll[3] = {-1, -1, -1};      // the open long note of each route, an index into notes
  bool bar_set[3] = {false, false, false}, end_set[3] = {false, false, false};
  double last_bar[3] = {0, 0, 0}, roll_end[3] = {0, 0, 0};  // roll_end: after that bar line
  double duration = 0.0;

  // TJA measures are token streams across lines: only a comma ends a measure. Command lines and
  // note characters are kept in order until the measure is flushed.
  std::vector<std::string> pending;
  int pending_notes = 0;

  CourseChart* chart() { return &song->courses[(std::size_t)course_index]; }

  void refuse(const std::string& why) {
    if (exact && exact->out && exact->out->refused.empty()) exact->out->refused = why;
  }
  void entry(char kind, std::size_t at) {
    if (exact) exact->entries.push_back({in_route() ? 1 + 3 * branch + route : 0, kind, (int)at});
  }

  void warn(const std::string& msg) {
    if (warnings && warnings->size() < 512) warnings->push_back(msg);
  }

  bool in_route() const { return branch >= 0 && has_route; }
  int branch_id() const { return in_route() ? branch : -1; }
  int route_id() const { return route; }  // stays the last route's after a branch, as upstream
  int first_route() const { return in_route() ? route : 0; }
  int last_route() const { return in_route() ? route : 2; }

  // ---- what stands in the chart ---------------------------------------------
  void add_clock_point() {
    ClockPoint p;
    p.time_ms = t.now(); p.raw_ms = t.ms; p.clock16 = t.clock16; p.bpm = t.bpm;
    p.branch = branch_id(); p.route = route_id();
    chart()->clocks.push_back(p);
  }

  void add_tempo(double at_ms) {
    Tempo p;
    p.time_ms = at_ms; p.resume_ms = t.now(); p.beat = t.beat; p.bpm = t.bpm;
    p.branch = branch_id(); p.route = route_id();
    chart()->tempos.push_back(p);
  }

  void set_gogo(bool on) {
    t.gogo = on;
    GogoEvent e;
    e.time_ms = t.now(); e.on = on; e.branch = branch_id(); e.route = route_id();
    chart()->gogos.push_back(e);
  }

  void add_bar() {
    BarLine b;
    b.time_ms = t.now();
    b.bpm = t.bpm;
    b.scroll = t.scroll;
    b.scroll_y = t.scroll_y;
    b.scroll_mode = (uint8_t)t.mode;
    b.scroll_clock16 = t.clock16;
    b.visible = t.barline;
    b.branch = branch_id();
    b.route = route_id();
    b.branch_start = branch_bar;
    chart()->bars.push_back(b);
    entry('b', chart()->bars.size() - 1);
    branch_bar = false;
    for (int r = first_route(); r <= last_route(); ++r) {
      last_bar[r] = b.time_ms; bar_set[r] = true;
      end_set[r] = false;
    }
  }

  // ---- long notes -------------------------------------------------------------
  // The distinct long notes open on the routes being written.
  int open_rolls(int heads[3]) const {
    int count = 0;
    for (int r = first_route(); r <= last_route(); ++r) {
      bool seen = open_roll[r] < 0;
      for (int k = 0; k < count; ++k) seen |= heads[k] == open_roll[r];
      if (!seen) heads[count++] = open_roll[r];
    }
    return count;
  }

  // TjaParser.CloseRoll. A long note opened outside the routes and ended inside one is an error
  // upstream; its recovery is followed: the first route to end it gives its end.
  std::vector<char> closed;
  void close_roll(int head, const Fraction* padding = nullptr) {
    CourseChart* c = chart();
    Note& n = c->notes[(std::size_t)head];
    if (in_route() && n.branch < 0) {
      warn("a long note started before the branch ends in a route");
      refuse("a long note opened before the routes ends inside one");
    }
    if ((std::size_t)head >= closed.size()) closed.resize((std::size_t)head + 1, 0);
    if (!closed[(std::size_t)head]) {
      closed[(std::size_t)head] = 1;
      n.end_ms = t.now();
      n.end_scroll_clock16 = t.clock16;
      if (exact) {
        exact->clock.settle();
        for (const auto& one : exact->open) {
          if (one.first != head) continue;
          const Fraction lasts = exact->clock.time - one.second;
          exact->longs.emplace_back(head, (padding ? lasts + *padding : lasts).text());
        }
      }
    }
    entry('t', (std::size_t)head);
    for (int r = first_route(); r <= last_route(); ++r) {
      if (open_roll[r] != head) continue;
      open_roll[r] = -1;
      roll_end[r] = end_set[r] ? std::max(roll_end[r], t.now()) : t.now();
      end_set[r] = true;
    }
  }

  int next_balloon(int r) {
    const std::size_t i = balloon_index[r]++;
    return i < balloons[r].size() ? balloons[r][i] : 5;  // no list, or past its end: 5 hits
  }

  static int inline_count(const std::string& tok) {
    const std::size_t a = tok.find('[');
    if (a == std::string::npos) return -1;
    const std::size_t b = tok.find(']', a);
    int v = -1;
    if (b == std::string::npos || !whole_int(tok.substr(a + 1, b - a - 1), &v) || v <= 0) return -1;
    return v;
  }

  // ---- branches ---------------------------------------------------------------
  void end_branch() {
    Branch& b = chart()->branches[(std::size_t)branch];
    if (!routes_seen[0]) warn("a branch without #N plays an empty normal route");
    if (!routes_seen[1]) b.routes[1] = 0;            // omitted #E uses #N; omitted #M uses #E
    if (!routes_seen[2]) b.routes[2] = b.routes[1];
    b.end_ms = t.now();
    branch = -1; has_route = false; branch_bar = false;
    add_clock_point();   // every route's beat clock goes on from here
  }

  // OpenTaiko judges a branch at the latest bar line before it, or four beats before the chart if
  // there is none; for drumroll and balloon conditions after a roll ending in that measure.
  double judge_time(bool wait_for_rolls) const {
    bool any = false, any_end = false;
    double judge = 0.0, end = 0.0;
    for (int r = 0; r < 3; ++r) {
      if (bar_set[r]) { judge = any ? std::max(judge, last_bar[r]) : last_bar[r]; any = true; }
      if (end_set[r]) { end = any_end ? std::max(end, roll_end[r]) : roll_end[r]; any_end = true; }
    }
    if (!any) judge = on_grid(-240000.0 / song->courses[(std::size_t)course_index].bpm - t.offset_ms);
    if (wait_for_rolls && any_end && end > judge) judge = std::min(end, t.now());
    return judge;
  }

  // `type, expert, master[, l|m]`; a missing comma after the type is tolerated. An empty or
  // unreadable condition keeps the route played so far.
  void read_condition(Branch& b, std::string arg) {
    std::size_t a = 0;
    while (a < arg.size() && (arg[a] == ' ' || arg[a] == '\t')) ++a;
    std::size_t z = a;
    while (z < arg.size() && std::isalpha((unsigned char)arg[z])) ++z;
    std::size_t d = z;
    while (d < arg.size() && (arg[d] == ' ' || arg[d] == '\t')) ++d;
    if (z > a && d < arg.size() && arg[d] >= '0' && arg[d] <= '9') arg = arg.substr(0, z) + "," + arg.substr(d);
    if (trim(arg).empty()) return;

    std::vector<std::string> parts;
    std::size_t from = 0;
    for (;;) {
      const std::size_t to = arg.find(',', from);
      parts.push_back(trim(arg.substr(from, to == std::string::npos ? to : to - from)));
      if (to == std::string::npos) break;
      from = to + 1;
    }
    double expert = 0.0, master = 0.0;
    if (parts.size() < 3 || parts[0].empty() || !read_double(parts[1], &expert) ||
        !read_double(parts[2], &master)) {
      warn("unreadable #BRANCHSTART condition: " + arg);
      return;
    }
    const bool is_upper = parts[0][0] >= 'A' && parts[0][0] <= 'Z';
    const std::string type = upper(parts[0]);
    const std::string range = parts.size() > 3 ? parts[3] : std::string();
    Condition c = type == "P" ? Condition::Accuracy : type == "PP" ? Condition::PercentPerfect
                : type == "JP" || type == "D" ? Condition::JudgePerfect
                : type == "JG" ? Condition::JudgeGood : type == "JB" ? Condition::JudgeBad
                : type == "R" ? Condition::Drumroll : type == "RB" ? Condition::BalloonHits
                : type == "S" ? Condition::Score : Condition::None;
    if (c == Condition::None || (!range.empty() && range != "l" && range != "m")) {
      warn("unreadable #BRANCHSTART condition: " + arg);
      return;
    }
    b.condition = c;
    b.big_only = type == "D" || (is_upper && c != Condition::Score);
    b.less = range == "l";
    b.expert = expert;
    b.master = master;
  }

  void start_branch(const std::string& arg) {
    if (branch >= 0) end_branch();
    add_clock_point();
    branch_start = t;
    if (exact) {
      exact->clock.settle();
      exact->branch_clock = exact->clock;
    }
    Branch b;
    b.time_ms = b.end_ms = t.now();
    read_condition(b, arg);
    b.decision_ms = judge_time(b.condition == Condition::Drumroll || b.condition == Condition::BalloonHits);
    chart()->branches.push_back(b);
    chart()->has_branch = true;
    branch = (int)chart()->branches.size() - 1;
    routes_seen[0] = routes_seen[1] = routes_seen[2] = false;
    has_route = false;
  }

  void select_route(int selected) {
    if (branch < 0) { warn("a route marker outside a branch"); refuse("a route marker outside a branch"); return; }
    if (routes_seen[selected]) { warn("a route written twice"); refuse("a route written twice"); return; }
    if (exact) exact->clock = exact->branch_clock;
    routes_seen[selected] = true;
    t = branch_start;
    route = selected; has_route = true; branch_bar = true;
  }

  // ---- measures as token streams (TjaParser.Flush) ----------------------------
  void flush_measure() {
    const int slots = pending_notes;
    bool added_bar = false;
    CourseChart* c = chart();
    for (std::size_t k = 0; k < pending.size(); ++k) {
      const std::string& tok = pending[k];
      if (tok[0] == '#') { command(tok); continue; }
      if (!added_bar) { add_bar(); added_bar = true; }
      const char ch = tok[0];
      const NoteKind kind = kind_of(ch);
      if (exact) check_note(tok, kind);
      int heads[3];
      const int open = open_rolls(heads);
      if (kind == NoteKind::LongEnd) {
        if (exact && open) {
          const Fraction padding = tail_padding(slots);
          for (int h = 0; h < open; ++h) close_roll(heads[h], &padding);
        } else {
          for (int h = 0; h < open; ++h) close_roll(heads[h]);
        }
      } else if (kind != NoteKind::None || ch == 'E') {
        // A long note's head while one is open is a blank; any other note ends the open one.
        bool blank = kind == NoteKind::None;
        for (int h = 0; h < open; ++h) {
          if (is_long_start(kind)) blank = true;
          else close_roll(heads[h]);
        }
        if (!blank) {
          Note note;
          note.kind = kind;
          note.time_ms = note.end_ms = t.now();
          note.beat = t.beat;
          note.bpm = t.bpm;
          note.scroll = t.scroll;
          note.scroll_y = t.scroll_y;
          note.scroll_mode = (uint8_t)t.mode;
          note.scroll_clock16 = note.end_scroll_clock16 = t.clock16;
          note.sudden_show = t.sudden_show;
          note.sudden_move = t.sudden_move;
          note.gogo = t.gogo;
          note.branch = branch_id();
          note.route = route_id();
          if (kind == NoteKind::Balloon || kind == NoteKind::Kusudama) {
            // A common balloon takes the Normal list's number and moves every route past it; an
            // inline count still takes its place in the lists.
            if (in_route()) note.balloon_hits = next_balloon(route);
            else { note.balloon_hits = next_balloon(0); next_balloon(1); next_balloon(2); }
            const int written = inline_count(tok);
            if (written > 0) note.balloon_hits = written;
          }
          c->notes.push_back(note);
          entry('n', c->notes.size() - 1);
          if (exact && is_long_start(kind)) {
            exact->clock.settle();
            exact->open.emplace_back((int)c->notes.size() - 1, exact->clock.time);
          }
          if (is_long_start(kind))
            for (int r = first_route(); r <= last_route(); ++r) open_roll[r] = (int)c->notes.size() - 1;
        }
      }
      t.step(slots);
      if (exact) exact->clock.step(slots);
    }
    if (exact) {
      exact->clock.settle();
      exact->clock.position = Fraction();
    }
    if (!added_bar) {
      add_bar();
      if (exact) exact->clock.time = exact->clock.time + exact->clock.beat_micros * exact->clock.measure * Fraction(4);
      t.move_measure();
    }
    t.end_run();
    duration = std::max(duration, t.now());
    ++c->measures;
    pending.clear();
    pending_notes = 0;
  }

  // What upstream refuses in a measure's characters (TjaParser.Flush).
  void check_note(const std::string& tok, NoteKind kind) {
    if (kind == NoteKind::None && tok[0] != '0' && tok[0] != 'E') refuse("an unsupported note: " + tok);
    if (tok.size() == 1) return;
    if (kind != NoteKind::Balloon && kind != NoteKind::Kusudama) refuse("a balloon count on a note that is no balloon: " + tok);
    if (inline_count(tok) < 0) refuse("an invalid balloon count: " + tok);
  }

  // An 8 off the beat still sounds for its own slot, a twelfth of a beat of it at most.
  Fraction tail_padding(int slots) {
    ScoreClock& clock = exact->clock;
    clock.settle();
    if ((clock.position * Fraction(4)).whole()) return Fraction();
    clock.slots = slots;
    const Fraction beats = clock.beats(), most(Whole(1), Whole(12));
    return (beats < most ? beats : most) * clock.beat_micros;
  }

  // Before a branch command and at the end: the commands waiting, or notes without a comma.
  void flush_commands() {
    if (pending_notes > 0) { flush_measure(); return; }
    for (const std::string& tok : pending) command(tok);
    pending.clear();
  }

  // ---- the block's bounds -------------------------------------------------------
  void begin_block(const std::string& player) {
    song->courses.emplace_back();
    course_index = (int)song->courses.size() - 1;
    CourseChart* c = chart();
    c->course = course;
    c->records = records;
    c->level = level;
    c->bpm = song->bpm > 0.0 ? song->bpm : 120.0;
    c->side = player == "P1" ? 1 : player == "P2" ? 2 : 0;
    if (exact) begin_exact(c);
    for (int x : balloons[0]) c->balloon_total += x;
    in_body = true;
    t = Timing{};
    t.bpm = c->bpm;
    t.mode = start_mode;
    if (exact) t.offset_ms = on_grid((exact->given_offset ? *exact->given_offset : exact->has_offset ? song->offset_sec : 0.0) * 1000.0);
    route = 0; has_route = branch_bar = false; branch = -1;
    duration = 0.0;
    closed.clear();
    pending.clear();
    pending_notes = 0;
    for (int r = 0; r < 3; ++r) {
      balloon_index[r] = 0;
      open_roll[r] = -1;
      bar_set[r] = end_set[r] = false;
    }
    add_clock_point();
  }

  void begin_exact(CourseChart* c) {
    ExactReader& x = *exact;
    c->exact = std::make_shared<Exact>();
    x.out = c->exact.get();
    x.clock = x.branch_clock = ScoreClock();
    x.open.clear();
    x.longs.clear();
    x.entries.clear();
    int number = 0;
    const bool numbered = whole_int(x.course, &number) && number >= 0 && number < 5;
    x.out->course = numbered ? course_name((Course)number) : x.course.substr(0, x.course.find('_'));
    Fraction bpm(120), read;
    if (x.has_bpm && (!Fraction::read(plain_number(x.bpm), &bpm) || bpm.zero() || bpm.negative())) {
      refuse("BPM does not read: " + x.bpm);
      bpm = Fraction(120);
    }
    if (x.has_offset && !x.given_offset && !Fraction::read(plain_number(x.offset), &read)) refuse("OFFSET does not read: " + x.offset);
    if (x.has_level && !Fraction::read(plain_number(x.level), &read)) refuse("LEVEL does not read: " + x.level);
    x.clock.set_bpm(bpm);
  }

  // Places as written become places in upstream's list, which the notes and bar lines have been given by now.
  void end_exact(CourseChart& c) {
    ExactReader& x = *exact;
    x.out->lists.resize(1 + 3 * c.branches.size());
    for (const ExactReader::Entry& e : x.entries)
      x.out->lists[(std::size_t)e.list].push_back({e.kind, e.kind == 'b' ? c.bars[(std::size_t)e.at].number : c.notes[(std::size_t)e.at].number});
    for (const auto& one : x.longs) x.out->longs.push_back({c.notes[(std::size_t)one.first].number, one.second});
    std::sort(x.out->longs.begin(), x.out->longs.end(), [](const Exact::Long& a, const Exact::Long& b) { return a.number < b.number; });
    x.out = nullptr;
  }

  void end_block() {
    flush_commands();
    if (branch >= 0) end_branch();  // #BRANCHEND is optional before #END
    int heads[3];
    const int open = open_rolls(heads);
    for (int h = 0; h < open; ++h) close_roll(heads[h]);  // #END ends unended rolls
    in_body = false;

    CourseChart& c = *chart();
    assign_moji(c.notes, c.branches.size());
    const auto by_time = [](const auto& a, const auto& b) { return a.time_ms < b.time_ms; };
    number_as_listed(c.notes);
    number_as_listed(c.bars);
    if (exact) end_exact(c);
    std::stable_sort(c.notes.begin(), c.notes.end(), by_time);
    std::stable_sort(c.bars.begin(), c.bars.end(), by_time);
    std::stable_sort(c.gogos.begin(), c.gogos.end(), by_time);
    std::stable_sort(c.tempos.begin(), c.tempos.end(), by_time);
    std::stable_sort(c.clocks.begin(), c.clocks.end(), by_time);
    std::stable_sort(c.judge_moves.begin(), c.judge_moves.end(), by_time);
    std::stable_sort(c.lane_alphas.begin(), c.lane_alphas.end(),
                     [](const LaneAlpha& a, const LaneAlpha& b) { return a.start_ms < b.start_ms; });
    double last = c.notes.empty() ? duration : 0.0;  // SongEnd.Of
    for (const Note& n : c.notes) {
      last = std::max(last, std::max(n.time_ms, n.end_ms));
      if (n.branch >= 0 && n.route != c.branches[(std::size_t)n.branch].routes[2]) continue;
      switch (n.kind) {
        case NoteKind::Don: ++c.don; break;
        case NoteKind::Ka: ++c.ka; break;
        case NoteKind::BigDon: ++c.big_don; break;
        case NoteKind::BigKa: ++c.big_ka; break;
        case NoteKind::Kadon: ++c.kadon; break;
        case NoteKind::Roll: case NoteKind::BigRoll: ++c.roll; break;
        case NoteKind::Balloon: ++c.balloon; break;
        case NoteKind::Kusudama: ++c.kusudama; break;
        default: break;
      }
    }
    c.duration_ms = last;
    c.end_ms = exact ? std::max(duration, t.now()) : duration;
  }

  void exact_measure(const std::string& arg, std::size_t slash) {
    Fraction over, under;
    if (!Fraction::read(plain_number(arg.substr(0, slash)), &over) || !Fraction::read(plain_number(arg.substr(slash + 1)), &under) || under.zero()) return;
    exact->clock.settle();
    exact->clock.measure = over / under;
  }
  void exact_bpm(const std::string& arg) {
    Fraction bpm;
    if (!Fraction::read(plain_number(arg), &bpm) || bpm.zero() || bpm.negative()) return refuse("#BPMCHANGE does not read: " + arg);
    exact->clock.settle();
    exact->clock.set_bpm(bpm);
  }
  void exact_delay(const std::string& arg) {
    Fraction seconds;
    if (!Fraction::read(plain_number(arg), &seconds)) return;
    exact->clock.settle();
    exact->clock.time = exact->clock.time + seconds * Fraction(1000000);
  }

  // ---- a command line -----------------------------------------------------------
  void command(const std::string& line) {
    const std::string name = command_name(line);
    const std::size_t sp = name.size() + 1;
    const std::string arg = sp < line.size() ? trim(line.substr(sp + 1)) : std::string();
    CourseChart* c = chart();

    if (name == "MEASURE") {
      const std::size_t slash = arg.find('/');
      const std::string two = slash == std::string::npos ? arg : arg.substr(0, arg.find('/', slash + 1));  // of 3/4/4
      double a = 0.0, b = 0.0;
      if (slash != std::string::npos && read_double(two.substr(0, slash), &a) &&
          read_double(two.substr(slash + 1), &b)) {
        const double length = (double)((float)a / (float)b);  // divided as floats, as OpenTaiko does
        if (length > 0.0 && !std::isinf(length)) {
          t.measure = length;
          if (exact) exact_measure(two, slash);
          return;
        }
      }
      warn("unreadable #MEASURE");
      refuse("#MEASURE does not read: " + arg);
      return;
    }
    if (name == "BPMCHANGE") {
      const double v = to_double(arg, 0.0);
      if (exact) exact_bpm(arg);
      if (!(v > 0.0) || std::isinf(v)) { warn("#BPMCHANGE with a non-positive value"); return; }
      t.bpm = v;
      add_tempo(t.now());
      add_clock_point();
      return;
    }
    if (name == "DELAY") {
      double v = 0.0;
      if (!read_double(arg, &v) || std::isnan(v) || std::isinf(v)) { warn("unreadable #DELAY"); return; }
      const double start = t.now();
      if (exact) exact_delay(arg);
      // The beat stands still, the scroll clock keeps running (OpenTaiko dbNowBMScollTime).
      t.move(v * 1000.0, 0.0, v * 1000.0 * t.bpm / 15000.0);
      add_tempo(start);
      return;
    }
    if (name == "SCROLL") {
      if (!read_scroll(arg, &t.scroll, &t.scroll_y)) warn("unreadable #SCROLL");  // and the one before stays
      return;
    }
    if (name == "NMSCROLL") { t.mode = 0; return; }
    if (name == "BMSCROLL") { t.mode = 1; return; }
    if (name == "HBSCROLL") { t.mode = 2; return; }
    if (name == "SUDDEN") {
      std::vector<std::string> a;
      split_blanks(arg, a);
      double show = 0.0, move = 0.0;
      if (a.size() >= 2 && read_double(a[0], &show) && read_double(a[1], &move)) {
        t.sudden_show = std::fabs(show * 1000.0) >= 1.0 ? show : 1e30;
        t.sudden_move = std::fabs(move * 1000.0) >= 1.0 ? std::trunc(move * 1000.0) / 1000.0 : 1e30;
      }
      return;
    }
    if (name == "JPOSSCROLL") {
      std::vector<std::string> a;
      split_blanks(arg, a);
      double seconds = 0.0, mx = 0.0, my = 0.0;
      int dir = 0;
      if (a.size() >= 2 && read_double(with_infinity(a[0]), &seconds) && read_scroll(a[1], &mx, &my) && (a.size() < 3 || whole_int(a[2], &dir))) {
        if (dir == 0) { mx = -mx; my = -my; }
        JudgeMove m;  // moves on every route count
        m.time_ms = t.now();
        m.duration_ms = seconds > 0.0 ? seconds * 1000.0 : 0.0;
        m.move_x = mx;
        m.move_y = my;
        c->judge_moves.push_back(m);
      }
      return;
    }
    if (name == "LANE_ALPHA") {
      // `target[%] [ms]`: 0-100 percent; ms fades from here, or if negative up to here.
      std::vector<std::string> a;
      split_blanks(arg, a);
      double percent = 0.0, ms = 0.0;
      if (!a.empty() && a[0].size() > 1 && a[0].back() == '%') a[0].pop_back();
      if (a.empty() || a.size() > 2 || !read_double(a[0], &percent) ||
          !(percent >= 0.0 && percent <= 100.0) ||
          (a.size() == 2 && (!read_double(a[1], &ms) || std::isnan(ms) || std::isinf(ms)))) {
        warn("unreadable #LANE_ALPHA");
        return;
      }
      const double now = t.now(), fade = std::trunc(ms);
      LaneAlpha x;
      x.start_ms = std::min(now, now + fade);
      x.end_ms = std::max(now, now + fade);
      x.alpha = percent / 100.0;
      x.branch = branch_id();
      x.route = route_id();
      c->lane_alphas.push_back(x);
      return;
    }
    if (name == "GOGOSTART") { set_gogo(true); return; }
    if (name == "GOGOEND") { set_gogo(false); return; }
    if (name == "BARLINEOFF") { t.barline = false; return; }
    if (name == "BARLINEON") { t.barline = true; return; }
    if (name == "SECTION") {
      c->sections.push_back(t.now());
      if (exact) exact->out->sections.emplace_back(branch_id(), route_id());
      return;
    }
    if (name == "LEVELHOLD") {
      if (in_route()) c->branches[(std::size_t)branch].hold[route] = true;
      else c->level_holds.push_back(t.now());
      return;
    }
    if (name == "BRANCHSTART") { start_branch(arg); return; }
    if (name == "BRANCHEND") {
      if (branch >= 0) end_branch();
      else warn("#BRANCHEND without #BRANCHSTART"), refuse("#BRANCHEND without #BRANCHSTART");
      return;
    }
    if (name == "N") { select_route(0); return; }
    if (name == "E") { select_route(1); return; }
    if (name == "M") { select_route(2); return; }
    // Unknown commands are ignored: TJA is an open dialect.
  }

  // ---- a body line: tokens accumulate across lines --------------------------------
  void body_line(const std::string& l) {
    for (std::size_t i = 0; i < l.size(); ++i) {
      const char ch = l[i];
      if (const std::size_t n = space_at(l, i)) { i += n - 1; continue; }
      if (ch == ',') { flush_measure(); continue; }
      if (ch == '[') {
        const std::size_t close = l.find(']', i);
        if (close == std::string::npos) return refuse("a [ that is not closed: " + l);
        if (i == 0 || pending.empty() || pending.back().size() != 1) refuse("a [ without a note before it: " + l);
        if (!pending.empty() && pending.back().size() == 1)
          for (std::size_t k = i; k <= close;) {
            if (const std::size_t n = space_at(l, k)) k += n;
            else pending.back() += l[k++];
          }
        i = close;
        continue;
      }
      pending.emplace_back(1, ch);
      if (ch != '#') ++pending_notes;  // a # among the notes is a command without a name
    }
  }

  void header(const Line& l) {
    const std::string &key = l.key, &val = l.value;
    if (key == "COURSE") {
      course = course_of(val);
      records = course_of_records(upper(val));
      if (exact) exact->course = val, exact->has_level = false;
      level = 0.0;
      start_mode = 0;
      seen_course = true;
      for (int r = 0; r < 3; ++r) balloons[r] = global_balloons[r];
      return;
    }
    if (key == "LEVEL") {
      level = to_double(val, 0.0);
      if (exact) exact->level = val, exact->has_level = true;
      return;
    }
    if (key == "BALLOON" || key == "BALLOONNOR" || key == "BALLOONEXP" || key == "BALLOONMAS") {
      const int r = key == "BALLOONEXP" ? 1 : key == "BALLOONMAS" ? 2 : 0;
      std::vector<int> hits;
      if (!balloon_list(val, hits)) { warn("unreadable " + l.text); return; }
      balloons[r] = hits;
      if (!seen_course) global_balloons[r] = hits;
      return;
    }
    if (key == "BPM") {
      song->bpm = to_double(val, 120.0);
      if (exact) exact->bpm = val, exact->has_bpm = true;
      return;
    }
    if (key == "TITLE") { song->title = val; return; }
    if (key == "SUBTITLE") { song->subtitle = val; return; }
    if (key == "ARTIST") { song->artist = val; return; }
    if (key == "GENRE") { song->genre = val; return; }
    if (key == "MAKER" || key == "MAKERDESIGNER") { song->maker = val; return; }
    if (key == "WAVE") { song->wave = val; return; }
    if (key == "BGMOVIE" || key == "MOVIE") { song->bgmovie = val; return; }
    if (key == "BGIMAGE") { song->bgimage = val; return; }
    if (key == "SCENEPRESET") { song->scene_preset = val; return; }
    if (key == "PREIMAGE") { song->preimage = val; return; }
    if (key == "LYRICS" || key == "LYRICFILE") {
      const bool first = song->lyrics.empty();
      for (size_t at = 0; first && at <= val.size();) {
        const size_t end = std::min(val.find(',', at), val.size());
        const std::string file = trim(val.substr(at, end - at));
        if (!file.empty()) song->lyrics.push_back(file);
        at = end + 1;
      }
      return;
    }
    if (key == "OFFSET") {
      song->offset_sec = to_double(val, 0.0);
      if (exact) exact->offset = val, exact->has_offset = true;
      return;
    }
    if (key == "DEMOSTART") {
      if (!read_double(val, &song->demo_start_sec)) song->demo_start_sec = 0.0;
      return;
    }
  }

  // ---- the single entry point for one line --------------------------------
  void line(const Line& l) {
    switch (l.kind) {
      case LineKind::Start: begin_block(l.value); return;
      case LineKind::End:
        if (in_body) end_block();
        return;
      case LineKind::Header: header(l); return;
      case LineKind::Other: {
        // A scroll command after COURSE: and before #START sets how the block begins.
        const std::string name = command_name(l.text);
        if (seen_course && name == "NMSCROLL") start_mode = 0;
        if (seen_course && name == "BMSCROLL") start_mode = 1;
        if (seen_course && name == "HBSCROLL") start_mode = 2;
        return;
      }
      case LineKind::Body: break;
    }
    if (l.text[0] != '#') return body_line(l.text);
    const std::string name = command_name(l.text);
    if (name == "BRANCHSTART" || name == "BRANCHEND" || name == "N" || name == "E" || name == "M") {
      if (pending_notes > 0) refuse("a measure without its comma before a branch command");
      flush_commands();
      command(l.text);
      return;
    }
    pending.push_back(l.text);  // applied where it stands when the measure is flushed
  }

  // The records of a block stay where they have been. The one that once stood for a course keeps that name; where the
  // name now is another's too, that one takes the name this one leaves.
  void settle_records() {
    CourseChart* once[5] = {};
    for (CourseChart& c : song->courses) {
      CourseChart*& had = once[(int)c.records];
      if (!had || c.side < had->side) had = &c;
    }
    for (CourseChart& c : song->courses) c.records = c.course;
    for (int old = 0; old < 5; ++old) {
      if (!once[old] || (int)once[old]->course == old) continue;
      for (CourseChart& c : song->courses)
        if ((int)c.course == old) c.records = once[old]->course;
      once[old]->records = (Course)old;
    }
  }

  // SeatBlocks.Reads("p1") for one player: a course's single block, else its 1P one; and where upstream lists no such
  // course, its 2P one. The first block of a course and side counts.
  void finish(bool sides) {
    if (exact) return;
    settle_records();
    std::vector<CourseChart> kept;
    for (int side = 0; side < 3; ++side) {
      for (CourseChart& c : song->courses) {
        bool have = c.side != side;
        for (const CourseChart& k : kept) have |= k.course == c.course && (!sides || k.side == side);
        if (!have) kept.push_back(std::move(c));
      }
    }
    song->courses.swap(kept);
  }
};


}  // namespace

// The common notes, then each route of each branch, every list alone and in the order written.
void assign_moji(std::vector<Note>& notes, std::size_t branch_count) {
  std::vector<std::vector<Note*>> lists(1 + 3 * branch_count);
  for (Note& n : notes) {
    if (n.kind == NoteKind::AdLib) { n.moji = -1; continue; }  // hidden: the streams go past it
    lists[n.branch < 0 ? 0 : (std::size_t)(1 + 3 * n.branch + n.route)].push_back(&n);
  }
  for (const std::vector<Note*>& n : lists) {
    for (int start = 0, end; start < (int)n.size(); start = end + 1) {
      end = start;
      while (moji_joins(n, end, true)) ++end;
      const bool dense = end > start;
      if (!dense) while (moji_joins(n, end, false)) ++end;
      moji_stream(n, start, end, dense);
    }
  }
}

const char* course_name(Course c) {
  switch (c) {
    case Course::Easy: return "Easy";
    case Course::Normal: return "Normal";
    case Course::Hard: return "Hard";
    case Course::Oni: return "Oni";
    case Course::Edit: return "Edit";
  }
  return "?";
}

int seat_side(unsigned sides, int seat, bool together) {
  static const int ORDER[2][2][3] = {{{0, 1, -1}, {0, 2, 1}}, {{1, 0, -1}, {2, 0, 1}}};
  for (int side : ORDER[together][seat])
    if (side >= 0 && (sides >> side & 1)) return side;
  return -1;
}

ParseResult parse(const char* text, std::size_t len, const ParseOptions& options) {
  ParseResult r;
  if (text == nullptr || len == 0) {
    r.error = "empty input";
    return r;
  }

  Parser p;
  p.song = &r.song;
  p.warnings = &r.warnings;
  if (options.exact) {
    p.exact.reset(new ExactReader);
    p.exact->given_offset = options.offset_sec;
  }

  Lines lines(text, len);
  for (Line line; lines.next(&line);) p.line(line);
  p.finish(options.sides);

  r.ok = !r.song.courses.empty();
  if (!r.ok && r.error.empty()) r.error = "no COURSE block found";
  return r;
}

}  // namespace tja
}  // namespace ot
