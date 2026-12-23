#include "songlib.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "tja.hpp"
#include "asset_io.h"

#ifdef __vita__
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#else
#include <filesystem>
#endif

namespace {

// ---------------------------------------------------------------- built-in fallback charts
const char* BUILTIN_1 =
    "TITLE:TEST PULSE\n"
    "SUBTITLE:--OurTaikoPlayV Built-in\n"
    "GENRE:Namco Original\n"
    "BPM:160\n"
    "OFFSET:0\n"
    "COURSE:Easy\nLEVEL:2\nBALLOON:3\n#START\n"
    "1000,\n1000,\n1010,\n1000,\n1010,\n1010,\n5008,\n1010,\n"
    "#GOGOSTART\n1020,\n1020,\n7008,\n#GOGOEND\n3000,\n#END\n"
    "COURSE:Normal\nLEVEL:4\nBALLOON:4\n#START\n"
    "1001,\n1001,\n1010,\n1001,\n10101020,\n10101020,\n5008,\n1111,\n"
    "#GOGOSTART\n10201020,\n10201020,\n7008,\n#GOGOEND\n3003,\n#END\n"
    "COURSE:Hard\nLEVEL:6\nBALLOON:6\n#START\n"
    "10010010,\n10010011,\n10101020,\n10010010,\n1020102010201020,\n1011102010201020,\n"
    "5000000000000008,\n1111,\n#GOGOSTART\n1020102010201120,\n1020102010201120,\n7000000000000008,\n"
    "#GOGOEND\n3003,\n#END\n"
    "COURSE:Oni\nLEVEL:9\nBALLOON:10,12\n#START\n"
    "#MEASURE 4/4\n"
    "10010012,\n10010011,\n10120120,\n10010010,\n"
    "1022102010201020,\n1022102010201120,\n1011201020112010,\n2011225080100200,\n"
    "1111,\n12121212,\n1020102010201120,\n"
    "#SCROLL 1.5\n5000\n#SCROLL 1\n0008,\n"
    "#GOGOSTART\n1010102011201020,\n1020112010201120,\n"
    "3000400070000800,\n1122112211221120,\n1020102010201020,\n1011201120112011,\n"
    "6000000000000008,\n#GOGOEND\n3004,\n#END\n"
    "COURSE:Edit\nLEVEL:10\nBALLOON:20\n#START\n"
    "10010012,\n10010011,\n1022102210201120,\n1022102011201120,\n"
    "10001010202010101100110011001010,\n2211225080201120,\n"
    "#SCROLL 0.65\n1111100010000000,\n#SCROLL 1\n7008,\n"
    "#GOGOSTART\n1120112011201120,\n1121112111211121,\n3040304030403040,\n1111222211112222,\n"
    "#GOGOEND\n3004,\n#END\n";

const char* BUILTIN_2 =
    "TITLE:Matsuri Groove\n"
    "SUBTITLE:--Vita 1000 Arcade Demo\n"
    "GENRE:Pop\n"
    "BPM:145\n"
    "OFFSET:0\n"
    "COURSE:Easy\nLEVEL:3\n#START\n"
    "1010,\n1020,\n1010,\n2020,\n1010,\n1020,\n3000,\n5008,\n"
    "#GOGOSTART\n1020,\n1020,\n1120,\n3004,\n#GOGOEND\n#END\n"
    "COURSE:Normal\nLEVEL:5\n#START\n"
    "10102010,\n10112010,\n10201020,\n30004000,\n"
    "10121020,\n11201120,\n50000008,\n10203000,\n"
    "#GOGOSTART\n10112011,\n10201022,\n11201120,\n30403000,\n#GOGOEND\n#END\n"
    "COURSE:Hard\nLEVEL:7\nBALLOON:8\n#START\n"
    "10112012,\n10121120,\n10221011,\n30004000,\n"
    "11201120,\n12121020,\n50000008,\n70000008,\n"
    "#GOGOSTART\n11201022,\n10112012,\n11122021,\n12121212,\n"
    "30004000,\n11201120,\n60000008,\n3004,\n#GOGOEND\n#END\n"
    "COURSE:Oni\nLEVEL:8\nBALLOON:12\n#START\n"
    "1011201211201020,\n1120121120121020,\n1022101120221010,\n3000400011221120,\n"
    "1121112011211120,\n1212121210201020,\n5000000000000008,\n7000000000000008,\n"
    "#GOGOSTART\n1120112210112012,\n1011221011221012,\n1112111220212021,\n1212121221212121,\n"
    "3020401030204010,\n1120112011201120,\n6000000000000008,\n3004,\n#GOGOEND\n"
    "10112012,\n11223000,\n#END\n";

const char* BUILTIN_3 =
    "TITLE:Sakura Run\n"
    "SUBTITLE:--Anime Style Rhythm\n"
    "GENRE:Anime\n"
    "BPM:178\n"
    "OFFSET:0\n"
    "COURSE:Normal\nLEVEL:5\n#START\n"
    "10102010,\n10201010,\n11201020,\n30004000,\n"
    "#GOGOSTART\n10112010,\n10221020,\n50000008,\n3003,\n#GOGOEND\n#END\n"
    "COURSE:Hard\nLEVEL:7\n#START\n"
    "10112012,\n11201022,\n10112010,\n30004000,\n"
    "#GOGOSTART\n11201120,\n12121120,\n50000008,\n30403000,\n#GOGOEND\n#END\n"
    "COURSE:Oni\nLEVEL:9\nBALLOON:15\n#START\n"
    "1011201120121120,\n1122101122101210,\n1211201211201020,\n3000400011201120,\n"
    "5000000000000008,\n7000000000000008,\n"
    "#GOGOSTART\n1121112011211210,\n1221122112121020,\n1112221112221010,\n3040304011221120,\n"
    "1120121120121120,\n6000000000000008,\n3004,\n#GOGOEND\n#END\n";

const char* BUILTIN_4 =
    "TITLE:Vocal Sprint\n"
    "SUBTITLE:--Fast 16th Training\n"
    "GENRE:Vocaloid\n"
    "BPM:192\n"
    "OFFSET:0\n"
    "COURSE:Hard\nLEVEL:8\n#START\n"
    "10112011,\n11201120,\n10221022,\n30004000,\n"
    "#GOGOSTART\n11201122,\n12121210,\n50000008,\n3004,\n#GOGOEND\n#END\n"
    "COURSE:Oni\nLEVEL:10\nBALLOON:16\n#START\n"
    "1120112011201120,\n1212121211201120,\n1112211122112020,\n3000400030004000,\n"
    "#GOGOSTART\n1121112111211121,\n1212121221212121,\n1122112211221122,\n7000000000000008,\n"
    "1011201211201020,\n6000000000000008,\n3004,\n#GOGOEND\n#END\n";

const char* BUILTIN_5 =
    "TITLE:Input Calibration\n"
    "SUBTITLE:--Timing Check 150 BPM\n"
    "GENRE:Classic\n"
    "BPM:150\n"
    "OFFSET:0\n"
    "COURSE:Hard\nLEVEL:1\n#START\n"
    "1111,\n1110,\n1111,\n1110,\n1111,\n1110,\n1111,\n1110,\n"
    "1111,\n1110,\n1111,\n1110,\n1111,\n1110,\n1111,\n1110,\n"
    "#END\n";

const char* BUILTINS[] = {BUILTIN_1, BUILTIN_2, BUILTIN_3, BUILTIN_4, BUILTIN_5};
constexpr int NUM_BUILTINS = (int)(sizeof(BUILTINS) / sizeof(BUILTINS[0]));

// ---------------------------------------------------------------- helpers
void copy_str(char* dst, size_t cap, const std::string& src) {
  if (cap == 0) return;
  size_t n = std::min(cap - 1, src.size());
  std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
  return s;
}

bool ends_with_tja(const std::string& name) {
  if (name.size() < 4) return false;
  return lower(name.substr(name.size() - 4)) == ".tja";
}

// Map genre string to Nijiiro palette index 0..7
int genre_idx_of(const std::string& g) {
  std::string l = lower(g);
  if (l.find("pop") != std::string::npos || l.find("j-pop") != std::string::npos) return 0;      // teal/cyan
  if (l.find("anime") != std::string::npos) return 1;                                              // coral/pink
  if (l.find("vocal") != std::string::npos) return 2;                                              // sky blue
  if (l.find("variety") != std::string::npos) return 3;                                            // lime green
  if (l.find("classic") != std::string::npos) return 4;                                            // gold/amber
  if (l.find("game") != std::string::npos) return 5;                                               // purple
  if (l.find("kid") != std::string::npos) return 6;                                                // warm yellow
  return 7;                                                                                        // Namco red/orange
}

uint64_t fnv1a_64(const std::string& s) {
  uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

std::string read_file_all(const char* path) {
  std::string out;
  FILE* f = asset_open(path);
  if (!f) return out;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return out;
}

std::string dir_of(const std::string& path) {
  size_t p = path.find_last_of("/\\");
  if (p == std::string::npos) return "";
  return path.substr(0, p + 1);
}

bool file_exists(const char* path) {
  FILE* f = asset_open(path);
  if (!f) return false;
  std::fclose(f);
  return true;
}

bool fill_entry_from_text(const std::string& text, const char* tja_path, int builtin_idx,
                          OtpvSongEntry* e, const char* default_genre) {
  ot::tja::ParseResult r = ot::tja::parse(text);
  if (!r.ok || r.song.courses.empty()) return false;
  std::memset(e, 0, sizeof *e);
  copy_str(e->title, sizeof e->title, r.song.title.empty() ? "Untitled" : r.song.title);
  copy_str(e->subtitle, sizeof e->subtitle, r.song.subtitle);
  copy_str(e->maker, sizeof e->maker, r.song.maker);
  const char* genre = !r.song.genre.empty()
                          ? r.song.genre.c_str()
                          : ((default_genre && *default_genre) ? default_genre : "Namco Original");
  copy_str(e->genre, sizeof e->genre, genre);
  e->genre_color_idx = genre_idx_of(e->genre);
  e->bpm = r.song.bpm;
  e->offset_sec = r.song.offset_sec;
  e->builtin_idx = builtin_idx;
  if (tja_path && *tja_path) {
    copy_str(e->tja_path, sizeof e->tja_path, tja_path);
    if (!r.song.wave.empty()) {
      std::string ogg = dir_of(tja_path) + r.song.wave;
      if (file_exists(ogg.c_str())) copy_str(e->ogg_path, sizeof e->ogg_path, ogg);
    }
    // OurTaikoPlay LocalSongScanner.cs: the jacket is the chart's PREIMAGE beside the TJA;
    // it shows no jacket when PREIMAGE is absent. Older OpenTaiko libraries instead keep a
    // same-name .png, which we accept as a fallback.
    std::string jacket;
    if (!r.song.preimage.empty()) {
      std::string rel = r.song.preimage;
      for (char& ch : rel) if (ch == '\\') ch = '/';
      jacket = dir_of(tja_path) + rel;
    } else {
      std::string base = tja_path;
      const size_t slash = base.find_last_of("/\\");
      const size_t dot = base.find_last_of('.');
      if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        base = base.substr(0, dot);
      jacket = base + ".png";
    }
#ifdef __vita__
    for (char& ch : jacket) if (ch == '\\') ch = '/';
#endif
    copy_str(e->jacket, sizeof e->jacket, jacket);
  }

  // Sort courses Easy -> Normal -> Hard -> Oni -> Edit
  std::vector<const ot::tja::CourseChart*> sorted;
  for (const auto& c : r.song.courses) sorted.push_back(&c);
  std::sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) {
    return (int)a->course < (int)b->course;
  });

  int nc = 0;
  for (const auto* c : sorted) {
    if (nc >= OTPV_MAX_COURSES) break;
    OtpvCourseInfo& ci = e->courses[nc++];
    ci.course_id = (int)c->course;
    copy_str(ci.course_name, sizeof ci.course_name, ot::tja::course_name(c->course));
    ci.level = c->level;
    ci.total_hittable = c->don + c->ka + c->big_don + c->big_ka + c->kadon;
    ci.has_branch = c->has_branch ? 1 : 0;
    ci.balloon_total = c->balloon_total;
    ci.duration_ms = c->duration_ms;
    std::string key = std::string(e->title) + "|" + ci.course_name;
    ci.score_key = fnv1a_64(key);
  }
  e->num_courses = nc;
  return nc > 0;
}

#ifdef __vita__
void scan_dir_vita(const std::string& dir, int depth, const char* genre, OtpvSongEntry* out,
                   int& count, int max_songs) {
  if (depth > 4 || count >= max_songs) return;
  SceUID dfd = sceIoDopen(dir.c_str());
  if (dfd < 0) return;
  SceIoDirent ent;
  while (count < max_songs) {
    std::memset(&ent, 0, sizeof ent);
    int r = sceIoDread(dfd, &ent);
    if (r <= 0) break;
    std::string name = ent.d_name;
    if (name == "." || name == "..") continue;
    std::string full = dir;
    if (!full.empty() && full.back() != '/' && full.back() != ':') full.push_back('/');
    full += name;
    if (SCE_S_ISDIR(ent.d_stat.st_mode)) {
      const char* g = (depth == 0) ? name.c_str() : genre;
      scan_dir_vita(full, depth + 1, g, out, count, max_songs);
    } else if (ends_with_tja(name)) {
      std::string text = read_file_all(full.c_str());
      if (!text.empty() && fill_entry_from_text(text, full.c_str(), -1, &out[count], genre)) {
        ++count;
      }
    }
  }
  sceIoDclose(dfd);
}
#else
void scan_dir_host(const std::string& dir, int depth, const char* genre, OtpvSongEntry* out,
                   int& count, int max_songs) {
  if (depth > 4 || count >= max_songs) return;
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::directory_iterator it(fs::u8path(dir), fs::directory_options::skip_permission_denied, ec), end;
  if (ec) return;
  for (; it != end && count < max_songs; it.increment(ec)) {
    if (ec) break;
    const fs::directory_entry& ent = *it;
    std::error_code e2;
    const bool isdir = ent.is_directory(e2);
    const std::string name = ent.path().filename().u8string();
    const std::string path = ent.path().u8string();
    if (name == "." || name == "..") continue;
    if (isdir) {
      const char* g = (depth == 0) ? name.c_str() : genre;
      scan_dir_host(path, depth + 1, g, out, count, max_songs);
    } else if (ends_with_tja(name)) {
      std::string text = read_file_all(path.c_str());
      if (!text.empty() && fill_entry_from_text(text, path.c_str(), -1, &out[count], genre)) {
        ++count;
      }
    }
  }
}
#endif

// A parsed list as a C array.
template <class S, class D, class F>
void copy_all(const std::vector<S>& from, D** to, int* count, F fill) {
  *count = 0;
  if (from.empty()) return;
  *to = (D*)std::calloc(from.size(), sizeof(D));
  if (!*to) return;
  for (const S& s : from) fill(s, (*to)[(*count)++]);
}

struct ScoreRec {
  uint64_t key;
  int32_t score;
  int32_t crown;
  int32_t rank;
  int32_t pad;
};

}  // namespace

extern "C" {

int songlib_scan(const char* songs_dir, OtpvSongEntry* out, int max_songs) {
  int count = 0;
#ifdef __vita__
  if (songs_dir && *songs_dir) {
    scan_dir_vita(songs_dir, 0, NULL, out, count, max_songs);
  }
  // Also check single-file fallback ux0:data/ourtaiko/chart.tja
  if (count < max_songs && file_exists("ux0:data/ourtaiko/chart.tja")) {
    std::string text = read_file_all("ux0:data/ourtaiko/chart.tja");
    if (!text.empty() && fill_entry_from_text(text, "ux0:data/ourtaiko/chart.tja", -1, &out[count], NULL)) {
      ++count;
    }
  }
#else
  if (songs_dir && *songs_dir) scan_dir_host(songs_dir, 0, NULL, out, count, max_songs);
#endif

  // Always add built-in charts so the app is immediately playable out of the box.
  for (int i = 0; i < NUM_BUILTINS && count < max_songs; ++i) {
    if (fill_entry_from_text(BUILTINS[i], "", i, &out[count], "Namco Original")) {
      ++count;
    }
  }
  return count;
}

int songlib_load_chart(const OtpvSongEntry* entry, int course_slot, OtpvLoadedChart* out) {
  if (!entry || !out || course_slot < 0 || course_slot >= entry->num_courses) return 0;
  std::string text;
  if (entry->builtin_idx >= 0 && entry->builtin_idx < NUM_BUILTINS) {
    text = BUILTINS[entry->builtin_idx];
  } else if (entry->tja_path[0]) {
    text = read_file_all(entry->tja_path);
  }
  if (text.empty()) return 0;

  ot::tja::ParseResult r = ot::tja::parse(text);
  if (!r.ok) return 0;

  const int want_course = entry->courses[course_slot].course_id;
  const ot::tja::CourseChart* found = nullptr;
  for (const auto& c : r.song.courses) {
    if ((int)c.course == want_course) { found = &c; break; }
  }
  if (!found) found = &r.song.courses[0];

  std::memset(out, 0, sizeof *out);
  if (entry->tja_path[0] && !r.song.bgimage.empty()) {
    std::string picture = r.song.bgimage;
    for (char& ch : picture) if (ch == '\\') ch = '/';
    picture = dir_of(entry->tja_path) + picture;
    if (file_exists(picture.c_str())) copy_str(out->background, sizeof out->background, picture);
  }
  out->bpm = found->bpm;
  out->offset_ms = r.song.offset_sec * 1000.0;
  out->duration_ms = found->duration_ms;
  out->level = found->level;
  out->course_id = (int)found->course;
  out->total_hittable = found->don + found->ka + found->big_don + found->big_ka + found->kadon;
  out->balloon_total = found->balloon_total;
  out->has_branch = found->has_branch ? 1 : 0;

  copy_all(found->notes, &out->notes, &out->note_count, [](const ot::tja::Note& s, OtpvNote& d) {
    d.kind = (int)s.kind;
    d.time_ms = s.time_ms;
    d.end_ms = s.end_ms;
    d.bpm = s.bpm;
    d.scroll = s.scroll;
    d.scroll_y = s.scroll_y;
    d.scroll_mode = (int)s.scroll_mode;
    d.clock16 = s.scroll_clock16;
    d.end_clock16 = s.end_scroll_clock16;
    d.sudden_show = s.sudden_show;
    d.sudden_move = s.sudden_move;
    d.balloon_hits = s.balloon_hits;
    d.gogo = s.gogo ? 1 : 0;
    d.beat = s.beat;
    d.moji = s.moji;
    d.branch = s.branch;
    d.route = s.route;
  });
  copy_all(found->bars, &out->bars, &out->bar_count, [](const ot::tja::BarLine& s, OtpvBar& d) {
    d.time_ms = s.time_ms;
    d.bpm = s.bpm;
    d.scroll = s.scroll;
    d.scroll_y = s.scroll_y;
    d.scroll_mode = (int)s.scroll_mode;
    d.clock16 = s.scroll_clock16;
    d.visible = s.visible ? 1 : 0;
    d.branch = s.branch;
    d.route = s.route;
    d.branch_start = s.branch_start ? 1 : 0;
  });
  copy_all(found->gogos, &out->gogos, &out->gogo_count, [](const ot::tja::GogoEvent& s, OtpvGogo& d) {
    d.time_ms = s.time_ms;
    d.on = s.on ? 1 : 0;
    d.branch = s.branch;
    d.route = s.route;
  });
  copy_all(found->tempos, &out->tempos, &out->tempo_count, [](const ot::tja::Tempo& s, OtpvTempo& d) {
    d.time_ms = s.time_ms;
    d.resume_ms = s.resume_ms;
    d.beat = s.beat;
    d.bpm = s.bpm;
    d.branch = s.branch;
    d.route = s.route;
  });
  copy_all(found->clocks, &out->clocks, &out->clock_count, [](const ot::tja::ClockPoint& s, OtpvClockPoint& d) {
    d.time_ms = s.time_ms;
    d.raw_ms = s.raw_ms;
    d.clock16 = s.clock16;
    d.bpm = s.bpm;
    d.branch = s.branch;
    d.route = s.route;
  });
  copy_all(found->lane_alphas, &out->lane_alphas, &out->lane_alpha_count,
           [](const ot::tja::LaneAlpha& s, OtpvLaneAlpha& d) {
    d.start_ms = s.start_ms;
    d.end_ms = s.end_ms;
    d.alpha = s.alpha;
    d.branch = s.branch;
    d.route = s.route;
  });
  copy_all(found->branches, &out->branches, &out->branch_count, [](const ot::tja::Branch& s, OtpvBranch& d) {
    d.time_ms = s.time_ms;
    d.end_ms = s.end_ms;
    d.condition = (int)s.condition;
    d.big_only = s.big_only ? 1 : 0;
    d.less = s.less ? 1 : 0;
    d.expert = s.expert;
    d.master = s.master;
    for (int r = 0; r < 3; ++r) {
      d.hold[r] = s.hold[r] ? 1 : 0;
      d.routes[r] = s.routes[r];
    }
    d.selected = -1;
  });
  copy_all(found->judge_moves, &out->judge_moves, &out->judge_move_count,
           [](const ot::tja::JudgeMove& s, OtpvJudgeMove& d) {
    d.time_ms = s.time_ms;
    d.duration_ms = s.duration_ms;
    d.move_x = s.move_x;
    d.move_y = s.move_y;
  });

  // PlaySession's timeline: by time, then #LEVELHOLD, the decision, #SECTION.
  std::vector<OtpvChartEvent> events;
  for (std::size_t i = 0; i < found->branches.size(); ++i)
    events.push_back({found->branches[i].decision_ms, OTPV_EVENT_BRANCH, (int)i});
  for (double t : found->sections) events.push_back({t, OTPV_EVENT_SECTION, -1});
  for (double t : found->level_holds) events.push_back({t, OTPV_EVENT_LEVEL_HOLD, -1});
  std::stable_sort(events.begin(), events.end(), [](const OtpvChartEvent& a, const OtpvChartEvent& b) {
    return a.time_ms != b.time_ms ? a.time_ms < b.time_ms : a.kind < b.kind;
  });
  copy_all(events, &out->events, &out->event_count, [](const OtpvChartEvent& s, OtpvChartEvent& d) { d = s; });
  return 1;
}

void songlib_assign_moji(OtpvLoadedChart* c) {
  std::vector<ot::tja::Note> notes((std::size_t)c->note_count);
  for (std::size_t i = 0; i < notes.size(); ++i) {
    notes[i].kind = (ot::tja::NoteKind)c->notes[i].kind;
    notes[i].beat = c->notes[i].beat;
    notes[i].branch = c->notes[i].branch;
    notes[i].route = c->notes[i].route;
  }
  ot::tja::assign_moji(notes, (std::size_t)c->branch_count);
  for (std::size_t i = 0; i < notes.size(); ++i) c->notes[i].moji = notes[i].moji;
}

void songlib_free_chart(OtpvLoadedChart* c) {
  if (!c) return;
  std::free(c->notes);
  std::free(c->bars);
  std::free(c->gogos);
  std::free(c->judge_moves);
  std::free(c->tempos);
  std::free(c->clocks);
  std::free(c->lane_alphas);
  std::free(c->branches);
  std::free(c->events);
  std::memset(c, 0, sizeof *c);
}

void songlib_load_scores(const char* path, OtpvSongEntry* songs, int count) {
  if (!path || !*path) return;
  FILE* f = std::fopen(path, "rb");
  if (!f) return;
  uint32_t magic = 0;
  if (std::fread(&magic, 4, 1, f) != 1 || magic != 0x5650544Fu) {
    std::fclose(f);
    return;
  }
  ScoreRec rec;
  while (std::fread(&rec, sizeof rec, 1, f) == 1) {
    for (int i = 0; i < count; ++i) {
      for (int c = 0; c < songs[i].num_courses; ++c) {
        if (songs[i].courses[c].score_key == rec.key) {
          songs[i].courses[c].best_score = rec.score;
          songs[i].courses[c].best_crown = rec.crown;
          songs[i].courses[c].best_rank = rec.rank;
        }
      }
    }
  }
  std::fclose(f);
}

void songlib_save_score(const char* path, OtpvSongEntry* entry, int course_slot,
                        int score, int crown, int rank) {
  if (!entry || course_slot < 0 || course_slot >= entry->num_courses) return;
  OtpvCourseInfo& ci = entry->courses[course_slot];
  if (score > ci.best_score) ci.best_score = score;
  if (crown > ci.best_crown) ci.best_crown = crown;
  if (rank > ci.best_rank) ci.best_rank = rank;
  if (!path || !*path) return;

  // Read existing records, update in memory, rewrite atomically.
  std::vector<ScoreRec> recs;
  FILE* f = std::fopen(path, "rb");
  if (f) {
    uint32_t magic = 0;
    if (std::fread(&magic, 4, 1, f) == 1 && magic == 0x5650544Fu) {
      ScoreRec r;
      while (std::fread(&r, sizeof r, 1, f) == 1) recs.push_back(r);
    }
    std::fclose(f);
  }
  bool updated = false;
  for (auto& r : recs) {
    if (r.key == ci.score_key) {
      r.score = ci.best_score;
      r.crown = ci.best_crown;
      r.rank = ci.best_rank;
      updated = true;
      break;
    }
  }
  if (!updated) {
    recs.push_back(ScoreRec{ci.score_key, ci.best_score, ci.best_crown, ci.best_rank, 0});
  }
  std::string tmp = std::string(path) + ".tmp";
  FILE* wf = std::fopen(tmp.c_str(), "wb");
  if (!wf) return;
  uint32_t magic = 0x5650544Fu;
  std::fwrite(&magic, 4, 1, wf);
  for (const auto& r : recs) std::fwrite(&r, sizeof r, 1, wf);
  std::fclose(wf);
  std::remove(path);
  std::rename(tmp.c_str(), path);
}

}  // extern "C"
