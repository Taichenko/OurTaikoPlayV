#include <cmath>
#include "tja.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace ot {
namespace tja {
namespace {

// ---------------------------------------------------------------- small helpers

std::string trim(const std::string& s) {
  std::size_t a = 0, b = s.size();
  while (a < b && (unsigned char)s[a] <= 0x20) ++a;
  while (b > a && (unsigned char)s[b - 1] <= 0x20) --b;
  return s.substr(a, b - a);
}

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
  return s;
}

// Leading '#COMMAND' of a line, uppercased, without the argument.
std::string command_name(const std::string& line) {
  if (line.empty() || line[0] != '#') return std::string();
  std::size_t sp = 1;
  while (sp < line.size() && line[sp] != ' ' && line[sp] != '\t') ++sp;
  return upper(line.substr(1, sp - 1));
}

double to_double(const std::string& s, double fallback) {
  if (s.empty()) return fallback;
  const char* c = s.c_str();
  char* end = nullptr;
  double v = std::strtod(c, &end);
  if (end == c) return fallback;
  return v;
}

int to_int(const std::string& s, int fallback) {
  if (s.empty()) return fallback;
  const char* c = s.c_str();
  char* end = nullptr;
  long v = std::strtol(c, &end, 10);
  if (end == c) return fallback;
  return (int)v;
}

std::vector<int> int_list(const std::string& s) {
  std::vector<int> out;
  std::string cur;
  for (char c : s) {
    if (c == ',' || (unsigned char)c <= 0x20) {
      std::string t = trim(cur);
      if (!t.empty()) out.push_back(to_int(t, 0));
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  std::string t = trim(cur);
  if (!t.empty()) out.push_back(to_int(t, 0));
  return out;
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
    case 'G': return NoteKind::BigDon;   // Kadon: playable big note (purple badge not rendered yet)
    default: return NoteKind::None;      // '0', 'C' mine, 'F' ad-lib, 'E' and anything else
  }
}

Course course_of(const std::string& v) {
  const std::string u = upper(trim(v));
  if (u == "EASY" || u == "0") return Course::Easy;
  if (u == "NORMAL" || u == "1") return Course::Normal;
  if (u == "HARD" || u == "2") return Course::Hard;
  if (u == "EDIT" || u == "URAO" || u == "4") return Course::Edit;
  return Course::Oni;
}

// ---------------------------------------------------------------- timing

struct Timing {
  double bpm = 120.0;
  double scroll = 1.0;
  double scroll_y = 0.0;
  int mode = 0;            // 0 NM, 1 BM, 2 HB
  double clock16 = 0.0;    // beat clock in sixteenths (BM/HB scroll)
  double ms = 0.0;
  double beat = 0.0;
  double sudden_show = 1e30, sudden_move = 1e30;
  int num = 4, den = 4;
  int measures = 0;

  double beats_per_measure() const { return 4.0 * (double)num / (double)den; }
  double measure_ms() const { return beats_per_measure() * 60000.0 / bpm; }
};

// TjaParser.Scroll: a real (SCROLL X) or a complex value (SCROLL X+Yi / Xi).
bool parse_scroll_value(const std::string& src, double* ox, double* oy) {
  std::string t;
  t.reserve(src.size());
  for (char c : src) if (c != ' ' && c != '\t') t.push_back(c);
  *oy = 0.0;
  const std::size_t ip = t.find('i');
  if (ip == std::string::npos) { *ox = to_double(t, 1.0); return true; }
  std::string prefix = t.substr(0, ip);
  if (prefix.empty() || prefix == "+") { *ox = 0.0; *oy = 1.0; return true; }
  if (prefix == "-") { *ox = 0.0; *oy = -1.0; return true; }
  std::size_t split = std::string::npos;
  for (std::size_t i = 1; i < prefix.size(); ++i) {
    if (prefix[i] == '+' || prefix[i] == '-') { split = i; break; }
  }
  if (split == std::string::npos) { *ox = 0.0; *oy = to_double(prefix, 1.0); return true; }
  *ox = to_double(prefix.substr(0, split), 0.0);
  const std::string ys = prefix.substr(split);
  *oy = (ys == "+") ? 1.0 : (ys == "-") ? -1.0 : to_double(ys, 0.0);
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

struct Route {
  char label = 'N';
  std::vector<std::string> lines;
};

struct Parser {
  Song* song = nullptr;
  std::vector<std::string>* warnings = nullptr;

  int course_index = -1;
  Timing t;
  bool in_body = false;
  bool gogo = false;
  bool barline = true;
  double gogo_start_ms = 0.0;

  bool have_long = false;

  std::vector<int> balloons;
  std::size_t balloon_used = 0;

  bool collecting = false;
  std::vector<Route> routes;

  // TJA measures are token streams across lines: only a comma ends a measure. Command
  // lines and note characters are kept in order until the measure is flushed.
  std::vector<std::string> pending;
  int pending_notes = 0;

  CourseChart* chart() {
    if (course_index < 0 || (std::size_t)course_index >= song->courses.size()) return nullptr;
    return &song->courses[(std::size_t)course_index];
  }

  void warn(const std::string& msg) {
    if (warnings && warnings->size() < 512) warnings->push_back(msg);
  }

  // ---- measures as token streams (TjaParser.Flush) --------------------------
  void add_bar(bool emit) {
    CourseChart* c = chart();
    if (!emit || !c) return;
    BarLine b;
    b.time_ms = t.ms;
    b.bpm = t.bpm;
    b.scroll = t.scroll;
    b.scroll_y = t.scroll_y;
    b.scroll_mode = (uint8_t)t.mode;
    b.scroll_clock16 = t.clock16;
    b.visible = barline;
    c->bars.push_back(b);
  }

  static int inline_count(const std::string& tok) {
    const std::size_t a = tok.find('[');
    if (a == std::string::npos) return -1;
    const std::size_t b = tok.find(']', a);
    if (b == std::string::npos) return -1;
    return to_int(tok.substr(a + 1, b - a - 1), -1);
  }

  void flush_commands(bool emit) {
    for (const std::string& tok : pending) {
      if (!tok.empty() && tok[0] == '#') command(tok, emit);
    }
    pending.clear();
    pending_notes = 0;
  }

  // at_comma is true for a real comma (an empty measure still advances); false for the
  // implicit end of a block, where an empty pending list means nothing to do.
  void flush_measure(bool emit, bool at_comma) {
    if (pending.empty() && pending_notes == 0) {
      if (!at_comma) return;
      add_bar(emit);
      t.ms += t.measure_ms();
      t.beat += t.beats_per_measure();
      t.clock16 += t.beats_per_measure() * 4.0;
      ++t.measures;
      if (CourseChart* c = chart()) c->measures = t.measures;
      return;
    }
    const int slots = pending_notes;
    CourseChart* c = chart();
    bool bar_added = false;
    for (std::size_t k = 0; k < pending.size(); ++k) {
      const std::string& tok = pending[k];
      if (!tok.empty() && tok[0] == '#') {
        command(tok, emit);
        continue;
      }
      if (tok.empty()) continue;
      if (slots > 0 && !bar_added) {
        add_bar(emit);
        bar_added = true;
      }
      const NoteKind kind = kind_of(tok[0]);
      if (kind == NoteKind::LongEnd) {
        if (have_long && emit && c && !c->notes.empty()) {
          Note& last = c->notes.back();
          if (is_long_start(last.kind)) {
            last.end_ms = t.ms;
            last.end_scroll_clock16 = t.clock16;
          }
        }
        have_long = false;
      } else if (kind != NoteKind::None) {
        if (emit && c) {
          Note note;
          note.kind = kind;
          note.time_ms = t.ms;
          note.beat = t.beat;
          note.bpm = t.bpm;
          note.scroll = t.scroll;
          note.scroll_y = t.scroll_y;
          note.scroll_mode = (uint8_t)t.mode;
          note.scroll_clock16 = t.clock16;
          note.end_scroll_clock16 = t.clock16;
          note.sudden_show = t.sudden_show;
          note.sudden_move = t.sudden_move;
          note.end_ms = t.ms;
          note.gogo = gogo;
          if (kind == NoteKind::Balloon) {
            const int ic = inline_count(tok);
            if (ic >= 0) {
              note.balloon_hits = ic;
              ++balloon_used;
            } else {
              // TJAParser: an entry list shorter than the balloons defaults the rest to 5; an
              // explicit #BALLOON 0 stays 0 (a balloon with 0 hits never pops).
              note.balloon_hits = balloon_used < balloons.size() ? balloons[balloon_used] : 5;
              ++balloon_used;
            }
          }
          c->notes.push_back(note);
          if (is_long_start(kind)) have_long = true;
        }
      }
      if (slots > 0) {
        t.ms += t.measure_ms() / (double)slots;
        t.beat += t.beats_per_measure() / (double)slots;
        t.clock16 += t.beats_per_measure() * 4.0 / (double)slots;
      }
    }
    if (slots == 0) {
      if (!bar_added) add_bar(emit);
      t.ms += t.measure_ms();
      t.beat += t.beats_per_measure();
      t.clock16 += t.beats_per_measure() * 4.0;
    }
    ++t.measures;
    if (c) c->measures = t.measures;
    pending.clear();
    pending_notes = 0;
  }

  // ---- a command line ------------------------------------------------------
  void command(const std::string& line, bool emit) {
    const std::string name = command_name(line);
    std::size_t sp = 1;
    while (sp < line.size() && line[sp] != ' ' && line[sp] != '\t') ++sp;
    const std::string arg = sp < line.size() ? trim(line.substr(sp + 1)) : std::string();

    if (name == "START") {
      in_body = true;
      const double bpm = t.bpm > 0 ? t.bpm : (song->bpm > 0 ? song->bpm : 120.0);
      t = Timing{};
      t.bpm = bpm;
      t.scroll = 1.0;
      t.scroll_y = 0.0;
      t.mode = 0;
      t.clock16 = 0.0;
      balloon_used = 0;
      have_long = false;
      gogo = false;
      barline = true;
      gogo_start_ms = 0.0;
      return;
    }
    if (name == "END") {
      if (gogo && emit) {
        if (CourseChart* c = chart()) c->gogos.push_back(GogoRange{gogo_start_ms, t.ms});
      }
      gogo = false;
      in_body = false;
      have_long = false;
      if (CourseChart* c = chart()) c->measures = t.measures;
      return;
    }
    if (!in_body) return;

    if (name == "MEASURE") {
      std::string a = arg, b = "4";
      const std::size_t slash = arg.find('/');
      if (slash != std::string::npos) {
        a = arg.substr(0, slash);
        b = arg.substr(slash + 1);
      }
      t.num = std::max(1, to_int(trim(a), 4));
      t.den = std::max(1, to_int(trim(b), 4));
      return;
    }
    if (name == "BPMCHANGE") {
      const double v = to_double(arg, t.bpm);
      if (v > 0.0) t.bpm = v;
      else warn("#BPMCHANGE with a non-positive value");
      return;
    }
    if (name == "DELAY") {
      const double v = to_double(arg, 0.0);
      if (v > 0.0) {
        t.ms += v * 1000.0;
        // TJAParser TjaParser.Delay: the beat clock keeps running through a delay.
        t.beat += v * t.bpm / 60.0;
        t.clock16 += v * 1000.0 * t.bpm / 15000.0;
      }
      return;
    }
    if (name == "SCROLL") {
      double sx = t.scroll, sy = t.scroll_y;
      if (parse_scroll_value(arg, &sx, &sy)) {
        t.scroll = sx;
        t.scroll_y = sy;
      }
      return;
    }
    if (name == "NMSCROLL") { t.mode = 0; return; }
    if (name == "BMSCROLL") { t.mode = 1; return; }
    if (name == "HBSCROLL") { t.mode = 2; return; }
    if (name == "SUDDEN") {
      std::vector<std::string> a;
      split_blanks(arg, a);
      if (a.size() >= 2) {
        const double show = to_double(a[0], 0.0), move = to_double(a[1], 0.0);
        t.sudden_show = (fabs(show * 1000.0) >= 1.0) ? show : 1e30;
        const double mv_ms = move * 1000.0;
        t.sudden_move = (fabs(mv_ms) >= 1.0) ? ((double)(long long)mv_ms) / 1000.0 : 1e30;
      }
      return;
    }
    if (name == "JPOSSCROLL") {
      std::vector<std::string> a;
      split_blanks(arg, a);
      if (a.size() >= 2) {
        const double seconds = to_double(a[0], 0.0);
        double mx = 0.0, my = 0.0;
        parse_scroll_value(a[1], &mx, &my);
        const int dir = a.size() >= 3 ? to_int(a[2], 0) : 0;
        if (dir == 0) { mx = -mx; my = -my; }
        if (emit) {
          if (CourseChart* c = chart()) {
            JudgeMove m;
            m.time_ms = t.ms;
            m.duration_ms = seconds > 0.0 ? seconds * 1000.0 : 0.0;
            m.move_x = mx;
            m.move_y = my;
            c->judge_moves.push_back(m);
          }
        }
      }
      return;
    }
    if (name == "GOGOSTART") {
      if (!gogo) { gogo = true; gogo_start_ms = t.ms; }
      return;
    }
    if (name == "GOGOEND") {
      if (gogo) {
        if (emit) {
          if (CourseChart* c = chart()) c->gogos.push_back(GogoRange{gogo_start_ms, t.ms});
        }
        gogo = false;
      }
      return;
    }
    if (name == "BARLINEOFF") { barline = false; return; }
    if (name == "BARLINEON") { barline = true; return; }
    if (name == "SECTION") return;
    if (name == "BRANCHSTART") return;
    // Unknown commands are ignored: TJA is an open dialect.
  }

  // ---- a body line: tokens accumulate across lines -------------------------
  void body_line(const std::string& l, bool emit) {
    for (std::size_t i = 0; i < l.size(); ++i) {
      const char ch = l[i];
      if (ch == ' ' || ch == '\t' || ch == '\r') continue;
      if (ch == ',') {
        flush_measure(emit, true);
        continue;
      }
      if (ch == '[') {
        const std::size_t close = l.find(']', i);
        if (close != std::string::npos && !pending.empty()) {
          pending.back().append(l.substr(i, close - i + 1));
          i = close;
        }
        continue;
      }
      pending.emplace_back(1, ch);
      ++pending_notes;
    }
  }

  void header(const std::string& l) {
    const std::size_t colon = l.find(':');
    if (colon == std::string::npos) return;
    const std::string key = upper(trim(l.substr(0, colon)));
    const std::string val = trim(l.substr(colon + 1));

    if (key == "COURSE") {
      song->courses.emplace_back();
      course_index = (int)song->courses.size() - 1;
      CourseChart* c = chart();
      c->course = course_of(val);
      t = Timing{};
      t.bpm = song->bpm > 0 ? song->bpm : 120.0;
      balloons.clear();
      balloon_used = 0;
      in_body = false;
      return;
    }
    if (key == "LEVEL") {
      if (CourseChart* c = chart()) c->level = to_double(val, 0.0);
      return;
    }
    if (key == "BALLOON") {
      balloons = int_list(val);
      if (CourseChart* c = chart()) {
        c->balloon_total = 0;
        for (int x : balloons) c->balloon_total += x;
      }
      return;
    }
    if (key == "BPM") {
      const double v = to_double(val, 120.0);
      song->bpm = v;
      t.bpm = v;
      return;
    }
    if (key == "TITLE") { song->title = val; return; }
    if (key == "SUBTITLE") { song->subtitle = val; return; }
    if (key == "ARTIST") { song->artist = val; return; }
    if (key == "GENRE") { song->genre = val; return; }
    if (key == "MAKER" || key == "MAKERDESIGNER") { song->maker = val; return; }
    if (key == "WAVE") { song->wave = val; return; }
    if (key == "BGMOVIE" || key == "MOVIE") { song->bgmovie = val; return; }
    if (key == "PREIMAGE") { song->preimage = val; return; }
    if (key == "OFFSET") { song->offset_sec = to_double(val, 0.0); return; }
    if (key == "DEMOSTART") { song->demo_start_sec = to_double(val, 0.0); return; }
  }

  // ---- branch block replay ------------------------------------------------
  void replay_routes() {
    const Timing saved = t;
    if (routes.empty()) return;

    int chosen = -1;
    for (std::size_t i = 0; i < routes.size(); ++i)
      if (routes[i].label == 'M') { chosen = (int)i; break; }
    if (chosen < 0)
      for (std::size_t i = 0; i < routes.size(); ++i)
        if (routes[i].label == 'N') { chosen = (int)i; break; }
    if (chosen < 0) chosen = 0;

    const bool saved_gogo = gogo;
    const std::size_t saved_balloon = balloon_used;

    Timing result = saved;
    bool result_gogo = saved_gogo;
    std::size_t result_balloon = saved_balloon;

    for (std::size_t i = 0; i < routes.size(); ++i) {
      const bool emit = ((int)i == chosen);
      t = saved;
      gogo = saved_gogo;
      balloon_used = saved_balloon;
      have_long = false;
      pending.clear();
      pending_notes = 0;

      CourseChart* c = chart();
      const std::size_t mark = c ? c->notes.size() : 0;
      const std::size_t bar_mark = c ? c->bars.size() : 0;
      const std::size_t gogo_mark = c ? c->gogos.size() : 0;
      const std::size_t jm_mark = c ? c->judge_moves.size() : 0;

      for (const std::string& l : routes[i].lines) {
        if (!l.empty() && l[0] == '#') {
          if (pending_notes > 0) pending.push_back(l);
          else command(l, emit);
        } else {
          body_line(l, emit);
        }
      }
      if (pending_notes > 0) flush_measure(emit, false);
      else flush_commands(emit);

      if (emit) {
        result = t;
        result_gogo = gogo;
        result_balloon = balloon_used;
      } else if (c) {
        c->notes.resize(mark);
        c->bars.resize(bar_mark);
        c->gogos.resize(gogo_mark);
        c->judge_moves.resize(jm_mark);
      }
    }

    t = result;
    gogo = result_gogo;
    balloon_used = result_balloon;
    pending.clear();
    pending_notes = 0;
    routes.clear();
  }

  // ---- the single entry point for one raw line ---------------------------
  void line(std::string l) {
    const std::size_t slash = l.find("//");
    if (slash != std::string::npos) l.erase(slash);
    l = trim(l);
    if (l.empty()) return;

    if (collecting) {
      if (l[0] == '#') {
        const std::string name = command_name(l);
        if (name == "N" || name == "E" || name == "M") {
          Route r;
          r.label = name[0];
          routes.push_back(r);
          return;
        }
        if (name == "BRANCHEND") {
          collecting = false;
          replay_routes();
          return;
        }
      }
      if (!routes.empty()) routes.back().lines.push_back(l);
      return;
    }

    if (l[0] == '#') {
      const std::string name = command_name(l);
      if (name == "BRANCHSTART") {
        if (pending_notes > 0) flush_measure(true, false);
        else flush_commands(true);
        if (CourseChart* bc = chart()) bc->has_branch = true;
        collecting = true;
        routes.clear();
        return;
      }
      if (name == "START" || name == "END") {
        if (pending_notes > 0) flush_measure(true, false);
        else flush_commands(true);
        command(l, true);
        return;
      }
      // A command inside a measure is applied at its slot position when the measure is
      // flushed. With no pending note it is at the measure boundary and applies now.
      if (pending_notes > 0) pending.push_back(l);
      else command(l, true);
      return;
    }

    if (!in_body) {
      header(l);
      return;
    }
    body_line(l, true);
  }

  void end_pending() {
    if (pending_notes > 0) flush_measure(true, false);
    else flush_commands(true);
  }

  void finish() {
    have_long = false;
    for (CourseChart& c : song->courses) {
      c.don = c.ka = c.big_don = c.big_ka = c.roll = c.balloon = c.kusudama = 0;
      double last = 0.0;
      for (const Note& n : c.notes) {
        switch (n.kind) {
          case NoteKind::Don: ++c.don; break;
          case NoteKind::Ka: ++c.ka; break;
          case NoteKind::BigDon: ++c.big_don; break;
          case NoteKind::BigKa: ++c.big_ka; break;
          case NoteKind::Roll: case NoteKind::BigRoll: ++c.roll; break;
          case NoteKind::Balloon: ++c.balloon; break;
          case NoteKind::Kusudama: ++c.kusudama; break;
          default: break;
        }
        if (n.time_ms > last) last = n.time_ms;
        if (n.end_ms > last) last = n.end_ms;
      }
      c.duration_ms = last;
    }
  }
};

}  // namespace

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

ParseResult parse(const char* text, std::size_t len) {
  ParseResult r;
  if (text == nullptr || len == 0) {
    r.error = "empty input";
    return r;
  }

  std::size_t start = 0;
  if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
      (unsigned char)text[2] == 0xBF)
    start = 3;

  Parser p;
  p.song = &r.song;
  p.warnings = &r.warnings;

  std::string cur;
  cur.reserve(256);
  for (std::size_t i = start; i <= len; ++i) {
    const bool eol = (i == len) || text[i] == '\n';
    if (!eol) {
      cur.push_back(text[i]);
      continue;
    }
    if (!cur.empty() && cur.back() == '\r') cur.pop_back();
    p.line(cur);
    cur.clear();
  }
  p.end_pending();
  p.finish();

  r.ok = !r.song.courses.empty();
  if (!r.ok && r.error.empty()) r.error = "no COURSE block found";
  return r;
}

}  // namespace tja
}  // namespace ot
