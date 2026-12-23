// Host-side dump tool for the portable TJA core (port/src/tja).
// Build:  g++ -std=c++17 -O2 tools/tja_dump.cpp src/tja/tja.cpp -o tja_dump
// Usage:  tja_dump <chart.tja> [--notes]

#include <cstdio>
#include <cstring>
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
    default: return "?";
  }
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <chart.tja> [--notes]\n", argv[0]);
    return 2;
  }
  bool ok = false;
  const std::string text = read_file(argv[1], &ok);
  if (!ok) {
    std::fprintf(stderr, "cannot open %s\n", argv[1]);
    return 1;
  }

  const ot::tja::ParseResult r = ot::tja::parse(text);
  std::printf("file        : %s\n", argv[1]);
  std::printf("ok          : %s%s%s\n", r.ok ? "yes" : "no", r.error.empty() ? "" : "  err=",
              r.error.c_str());
  std::printf("title       : %s\n", r.song.title.c_str());
  std::printf("subtitle    : %s\n", r.song.subtitle.c_str());
  std::printf("bpm/offset  : %g / %g\n", r.song.bpm, r.song.offset_sec);
  std::printf("wave/movie  : %s / %s\n", r.song.wave.c_str(), r.song.bgmovie.c_str());
  std::printf("courses     : %zu\n", r.song.courses.size());

  for (const ot::tja::CourseChart& c : r.song.courses) {
    const int hittable = c.don + c.ka + c.big_don + c.big_ka;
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
