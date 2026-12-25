// Host-side dump tool for the portable TJA core (port/src/tja).
// Build:  g++ -std=c++17 -O2 tools/tja_dump.cpp src/tja/tja.cpp -o tja_dump
// Usage:  tja_dump <chart.tja> [--notes | --raw] [--sides]
//   --raw: every field in full precision, for port/app/tests/tja_golden.py
//   --sides: the single, P1 and P2 blocks of each course, not only the one played alone

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

#include "tja.hpp"

static std::string read_file(const char* path, bool* ok) {
  std::string out;
  FILE* f = std::fopen(path, "rb");
  if (!f) { *ok = false; return out; }
  char buf[8192];
  std::size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  *ok = true;
  return out;
}

static const char* kind_name(ot::tja::NoteKind k) {
  using ot::tja::NoteKind;
  switch (k) {
    case NoteKind::Don: return "Don";
    case NoteKind::Ka: return "Ka";
    case NoteKind::BigDon: return "BigDon";
    case NoteKind::BigKa: return "BigKa";
    case NoteKind::Roll: return "Roll";
    case NoteKind::BigRoll: return "BigRoll";
    case NoteKind::Balloon: return "Balloon";
    case NoteKind::Kusudama: return "Kusudama";
    case NoteKind::Mine: return "Mine";
    case NoteKind::AdLib: return "AdLib";
    case NoteKind::Kadon: return "Kadon";
    default: return "?";
  }
}

static void nums(const char* tag, std::initializer_list<double> v) {
  std::printf("%s", tag);
  for (double x : v) std::printf("\t%.17g", x);
  std::printf("\n");
}

static void dump_raw(const ot::tja::Song& s) {
  nums("song", {s.bpm, s.offset_sec});
  for (const ot::tja::CourseChart& c : s.courses) {
    std::printf("course\t%s\t%d\t%g\t%.17g\t%.17g\n", ot::tja::course_name(c.course), c.side, c.level, c.bpm, c.end_ms);
    for (const ot::tja::Note& n : c.notes)
      nums("n", {(double)(int)n.kind, n.time_ms, n.end_ms, n.beat, n.bpm, n.scroll, n.scroll_y,
                 (double)n.scroll_mode, n.scroll_clock16, n.end_scroll_clock16, n.sudden_show,
                 n.sudden_move, (double)n.balloon_hits, (double)n.moji, (double)n.branch, (double)n.route,
                 (double)n.number});
    for (const ot::tja::BarLine& b : c.bars)
      nums("b", {b.time_ms, b.bpm, b.scroll, b.scroll_y, (double)b.scroll_mode, b.scroll_clock16,
                 (double)b.visible, (double)b.branch, (double)b.route, (double)b.branch_start,
                 (double)b.number});
    for (const ot::tja::Branch& b : c.branches)
      nums("br", {b.time_ms, b.end_ms, b.decision_ms, (double)(int)b.condition, b.expert, b.master,
                  (double)b.big_only, (double)b.less, (double)b.hold[0], (double)b.hold[1],
                  (double)b.hold[2], (double)b.routes[0], (double)b.routes[1], (double)b.routes[2]});
    for (double t : c.sections) nums("s", {t});
    for (double t : c.level_holds) nums("l", {t});
    for (const ot::tja::GogoEvent& g : c.gogos)
      nums("g", {g.time_ms, (double)g.on, (double)g.branch, (double)g.route});
    for (const ot::tja::Tempo& t : c.tempos)
      nums("t", {t.time_ms, t.bpm, t.beat, t.resume_ms, (double)t.branch, (double)t.route});
    for (const ot::tja::ClockPoint& p : c.clocks)
      nums("c", {p.time_ms, p.raw_ms, p.clock16, p.bpm, (double)p.branch, (double)p.route});
    for (const ot::tja::JudgeMove& j : c.judge_moves)
      nums("j", {j.time_ms, j.duration_ms, j.move_x, j.move_y, j.from_x, j.from_y});
    for (const ot::tja::LaneAlpha& a : c.lane_alphas)
      nums("a", {a.start_ms, a.end_ms, a.alpha, (double)a.branch, (double)a.route});
  }
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <chart.tja> [--notes | --raw] [--sides]\n", argv[0]);
    return 2;
  }
  bool ok = false;
  const std::string text = read_file(argv[1], &ok);
  if (!ok) {
    std::fprintf(stderr, "cannot open %s\n", argv[1]);
    return 1;
  }

  ot::tja::ParseOptions options;
  options.sides = argc > 2 && std::strcmp(argv[argc - 1], "--sides") == 0;
  const ot::tja::ParseResult r = ot::tja::parse(text, options);
  if (argc > 2 && std::strcmp(argv[2], "--raw") == 0) {
    dump_raw(r.song);
    return r.ok ? 0 : 1;
  }
  std::printf("file        : %s\n", argv[1]);
  std::printf("ok          : %s%s%s\n", r.ok ? "yes" : "no", r.error.empty() ? "" : "  err=",
              r.error.c_str());
  std::printf("title       : %s\n", r.song.title.c_str());
  std::printf("subtitle    : %s\n", r.song.subtitle.c_str());
  std::printf("bpm/offset  : %g / %g\n", r.song.bpm, r.song.offset_sec);
  std::printf("wave/movie  : %s / %s\n", r.song.wave.c_str(), r.song.bgmovie.c_str());
  std::printf("courses     : %zu\n", r.song.courses.size());

  for (const ot::tja::CourseChart& c : r.song.courses) {
    const int hittable = c.don + c.ka + c.big_don + c.big_ka + c.kadon;
    std::printf(
        "  [%-6s] level=%-5g notes=%-4d (don=%d ka=%d bigDon=%d bigKa=%d) roll=%d "
        "balloon=%d kusudama=%d balloons=%d dur=%.1fms\n",
        ot::tja::course_name(c.course), c.level, (int)c.notes.size(), c.don, c.ka, c.big_don,
        c.big_ka, c.roll, c.balloon, c.kusudama, c.balloon_total, c.duration_ms);
    (void)hittable;
  }

  if (argc > 2 && std::strcmp(argv[2], "--notes") == 0) {
    for (const ot::tja::CourseChart& c : r.song.courses) {
      std::printf("\n== %s ==\n", ot::tja::course_name(c.course));
      int i = 0;
      for (const ot::tja::Note& n : c.notes) {
        std::printf("  #%3d %-9s t=%9.2f ms  beat=%8.3f  bpm=%6.2f%s%s\n", ++i, kind_name(n.kind),
                    n.time_ms, n.beat, n.bpm, n.gogo ? "  GOGO" : "",
                    n.end_ms > n.time_ms + 0.001 ? "  (long)" : "");
      }
    }
  }

  for (const std::string& w : r.warnings) std::printf("warn: %s\n", w.c_str());
  return r.ok ? 0 : 1;
}
