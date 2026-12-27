#include "chart_digest.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "net.h"
#include "tja.hpp"

using namespace ot::tja;

namespace {

double seconds(double ms) { return std::round(ms * 1000.0) / 1e6; }

// Math.Round(v, digits)
double rounded(double v, double power) { return std::fabs(v) < 1e16 ? std::nearbyint(v * power) / power : v; }
double speed_of(double bpm, double scroll) { return rounded(bpm * scroll, 1e9); }
double clock_of(double clock16) { return rounded(clock16 / 16.0, 1e12); }

struct Writer {
  NetHash hash, digest;
  std::string pending;
  std::string* all;
  bool hashed = false;  // past the canonical text

  explicit Writer(std::string* to) : all(to) {}
  void flush() {
    if (!hashed) hash.add(pending.data(), pending.size());
    digest.add(pending.data(), pending.size());
    if (all) *all += pending;
    pending.clear();
  }
  Writer& s(const char* text) {
    pending += text;
    return *this;
  }
  Writer& i(int v) {
    char text[16];
    snprintf(text, sizeof text, " %d", v);
    return s(text);
  }
  Writer& n(double v) {
    pending += ' ';
    pending += chart_number(v);
    return *this;
  }
  Writer& t(double ms) { return n(seconds(ms)); }
  void ref(char kind, int number) {
    char text[16];
    snprintf(text, sizeof text, " %c%d", kind, number);
    s(text);
  }
  void end() {
    pending += '\n';
    if (pending.size() > 4096) flush();
  }
  void section(const char* name, std::size_t count) { s(name).i((int)count).end(); }
};

std::string hex(const char* prefix, const std::string& sum) {
  std::string out = prefix;
  for (unsigned char c : sum) {
    char two[3];
    snprintf(two, sizeof two, "%02x", c);
    out += two;
  }
  return out;
}

// How a note or bar line moves: across at a speed, or by the beat clock (BM forces the SCROLL).
void movement(Writer& w, int mode, double bpm, double x, double y, double clock16, double end_clock16) {
  if (!mode) w.s(" nm").n(speed_of(bpm, x)).n(speed_of(bpm, y));
  else w.s(mode == 1 ? " bm" : " hb").n(clock_of(clock16)).n(clock_of(end_clock16)).n(mode == 1 ? 1 : x).n(mode == 1 ? 0 : y);
}
double unset(double sudden) { return sudden >= 1e30 ? INFINITY : sudden; }

NoteKind other(NoteKind k) {
  switch (k) {
    case NoteKind::Don: return NoteKind::Ka;
    case NoteKind::Ka: return NoteKind::Don;
    case NoteKind::BigDon: return NoteKind::BigKa;
    case NoteKind::BigKa: return NoteKind::BigDon;
    default: return k;
  }
}

template <class T>
std::vector<const T*> by_number(const std::vector<T>& list) {
  std::vector<const T*> out(list.size());
  for (const T& one : list) out[(std::size_t)one.number] = &one;
  return out;
}

const CourseChart* block_of(const Song& song, const ChartDigestAsk& ask) {
  unsigned sides = 0;
  for (const CourseChart& c : song.courses)
    if ((int)c.course == ask.course) sides |= 1u << c.side;
  const int side = ask.side < 0 ? seat_side(sides, ask.seat, ask.together) : ask.side;
  for (const CourseChart& c : song.courses)
    if ((int)c.course == ask.course && c.side == side) return &c;
  return nullptr;
}

void write_moves(Writer& w, const std::vector<JudgeMove>& moves) {  // JudgeShift.Link
  double x = 0, y = 0;
  w.section("judgemoves", moves.size());
  for (std::size_t i = 0; i < moves.size(); ++i) {
    const JudgeMove& m = moves[i];
    double lasts = m.duration_ms;
    if (i + 1 < moves.size()) {
      const auto whole_ms = [](double ms) { return std::trunc(rounded(seconds(ms) * 1000, 1e6)); };
      lasts = std::fmin(lasts, std::fmax(0, whole_ms(moves[i + 1].time_ms) - whole_ms(m.time_ms)));
    }
    w.s("j").t(m.time_ms).n(lasts).n(m.move_x).n(m.move_y).n(x).n(y).end();
    x += m.move_x;
    y += m.move_y;
  }
}

void write_clocks(Writer& w, const CourseChart& c) {  // ChartCanonical.Timeline
  bool by_clock = false;
  for (const Note& n : c.notes) by_clock |= n.scroll_mode != 0;
  for (const BarLine& b : c.bars) by_clock |= b.scroll_mode != 0;
  std::vector<const ClockPoint*> kept;
  if (by_clock)
    for (const ClockPoint& p : c.clocks) {
      const ClockPoint* last = kept.empty() ? nullptr : kept.back();
      const bool same = last && last->branch == p.branch && last->route == p.route;
      if (same && last->time_ms == p.time_ms) kept.back() = &p;
      else if (!same || last->bpm != p.bpm) kept.push_back(&p);
    }
  w.section("clocks", kept.size());
  for (const ClockPoint* p : kept) w.s("c").t(p->time_ms).n(clock_of(p->clock16)).n(p->bpm).i(p->branch).i(p->route).end();
}

}  // namespace

std::string chart_number(double v) {
  if (std::isnan(v)) return "nan";
  if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
  if (v == 0) return "0";
  // Of fifteen digits no two read back to the same number, so without its zeros at the end that is the shortest; but for
  // the very smallest numbers, which have fewer.
  char text[40];
  for (int places = std::fabs(v) < 1e-290 ? 0 : 14; places <= 16; ++places) {
    snprintf(text, sizeof text, "%.*e", places, v);
    if (strtod(text, nullptr) == v) break;
  }
  std::string out = v < 0 ? "-" : "", digits;
  const char* mark = strchr(text, 'e');
  for (const char* p = text; p < mark; ++p)
    if (*p >= '0' && *p <= '9') digits += *p;
  while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
  const int size = (int)digits.size(), point = atoi(mark + 1) + 1;
  // .NET's "R": plain from 0.0001 up, and as long as there are no more than fifteen places before the point.
  if (point > (size > 15 ? size : 15) || point < -3) {
    out += digits[0];
    if (size > 1) out += "." + digits.substr(1);
    snprintf(text, sizeof text, "E%c%02d", point > 0 ? '+' : '-', std::abs(point - 1));
    return out + text;
  }
  if (point <= 0) return out + "0." + std::string((std::size_t)-point, '0') + digits;
  if (point >= size) return out + digits + std::string((std::size_t)(point - size), '0');
  return out + digits.substr(0, (std::size_t)point) + "." + digits.substr((std::size_t)point);
}

ChartDigest chart_digest(const std::string& tja, const ChartDigestAsk& ask) { return chart_digest(tja, ask, nullptr); }

ChartDigest chart_digest(const std::string& tja, const ChartDigestAsk& ask, std::string* text) {
  ChartDigest out;
  ParseOptions options;
  options.exact = true;
  options.offset_sec = ask.offset_sec;
  const ParseResult read = parse(tja, options);
  const CourseChart* c = read.ok ? block_of(read.song, ask) : nullptr;
  if (!c) return out.refused = "no such block", out;
  if (!c->exact->refused.empty()) return out.refused = c->exact->refused, out;

  Writer w(text);
  const double speed = ask.speed / 10.0;
  w.s("tjaparser-canonical 2\nchart").t(c->end_ms).end();
  std::vector<char> turned(c->notes.size(), 0);
  for (int i : ask.flipped)
    if (i >= 0 && i < (int)turned.size()) turned[(std::size_t)i] = 1;
  w.section("notes", c->notes.size());
  for (const Note* n : by_number(c->notes)) {
    NoteKind kind = n->kind;
    if (ask.inverse) kind = other(kind);
    if (turned[(std::size_t)n->number]) kind = other(kind);
    w.s("n").i((int)kind).t(n->time_ms).t(n->end_ms);
    movement(w, n->scroll_mode, n->bpm, n->scroll * speed, n->scroll_y, n->scroll_clock16, n->end_scroll_clock16);
    w.n(unset(n->sudden_show)).n(unset(n->sudden_move)).i(n->balloon_hits).i(n->branch).i(n->route).i(ask.display ? 0 : 1).i(0).end();
  }
  w.section("bars", c->bars.size());
  for (const BarLine* b : by_number(c->bars)) {
    w.s("b 0").t(b->time_ms).t(b->time_ms);
    movement(w, b->scroll_mode, b->bpm, b->scroll * speed, b->scroll_y, b->scroll_clock16, b->scroll_clock16);
    w.s(" inf inf 0").i(b->branch).i(b->route).i(b->visible).i(b->branch_start).end();
  }
  w.section("branches", c->branches.size());
  for (std::size_t i = 0; i < c->branches.size(); ++i) {
    const Branch& b = c->branches[i];
    w.s("br").i((int)i).t(b.time_ms).t(b.end_ms).t(b.decision_ms).i((int)b.condition).n(b.expert).n(b.master).i(b.big_only).i(b.less);
    for (bool hold : b.hold) w.i(hold);
    for (int route : b.routes) w.i(route);
    for (int route = 0; route < 3; ++route) {
      const BarLine* first = nullptr;
      for (const BarLine& bar : c->bars)
        if (bar.branch_start && bar.branch == (int)i && bar.route == route) first = &bar;
      if (first) w.ref('b', first->number);
      else w.s(" -");
    }
    w.end();
  }
  w.section("sections", c->sections.size());
  for (std::size_t i = 0; i < c->sections.size(); ++i)
    w.s("s").t(c->sections[i]).i(c->exact->sections[i].first).i(c->exact->sections[i].second).end();
  write_moves(w, c->judge_moves);
  w.section("levelholds", c->level_holds.size());
  for (double at : c->level_holds) w.s("l").t(at).end();
  w.section("gogos", c->gogos.size());
  for (const GogoEvent& g : c->gogos) w.s("g").t(g.time_ms).i(g.on).i(g.branch).i(g.route).end();
  write_clocks(w, *c);
  w.section("notelists", c->exact->lists.size());
  for (const auto& list : c->exact->lists) {
    w.s("list").i((int)list.size());
    for (const Exact::Entry& e : list) w.ref(e.kind, e.number);
    w.end();
  }
  w.flush();
  w.hashed = true;

  // PlayableTja.Build writes an online chart's COURSE and LEVEL from the server's list.
  w.s("course ").s(ask.offset_sec ? course_name(c->course) : c->exact->course.c_str()).i(ask.level ? *ask.level : (int)c->level).end();
  for (const Exact::Long& d : c->exact->longs) w.s("d ").s(d.score.c_str()).end();
  w.flush();
  out.ok = true;
  out.hash = hex("v2:", w.hash.digest());
  out.digest = hex("d1:", w.digest.digest());
  return out;
}
