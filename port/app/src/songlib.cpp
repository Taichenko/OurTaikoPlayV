#include "songlib.h"

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "lines.hpp"
#include "tja.hpp"
#include "asset_io.h"
#include "charset.h"
#include "threads_vita.h"
#include "work.h"

#ifdef __vita__
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#else
#include <filesystem>
#endif

namespace {

// ---------------------------------------------------------------- built-in fallback charts
// Host-only: these made-up test/preview songs are used by the host tests and preview scripts, but must never ship in
// the Vita release. A Vita starts with the player's own Songs folder (and the online library), not demo charts.
#ifndef __vita__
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
#endif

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

bool ends_with(const std::string& name, const char* suffix) {
  const size_t n = strlen(suffix);
  return name.size() >= n && lower(name.substr(name.size() - n)) == suffix;
}

std::string trimmed(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// OnlineManager.GenreFrame: the board and backdrop a genre wears.
int genre_frame(const std::string& genre) {
  static const struct { const char* name; int frame; } known[] = {
      {"j-pop", 1}, {"pop", 1}, {"ポップス", 1}, {"anime", 2}, {"アニメ", 2},  // lang: keep
      {"game", 3}, {"game music", 3}, {"ゲームミュージック", 3},  // lang: keep
      {"namco", 4}, {"namco original", 4}, {"ナムコオリジナル", 4},  // lang: keep
      {"classical", 5}, {"classic", 5}, {"クラシック", 5},  // lang: keep
      {"variety", 6}, {"バラエティー", 6}, {"バラエティ", 6},  // lang: keep
      {"children", 7}, {"どうよう", 7}, {"vocaloid", 8}, {"ボーカロイド", 8},  // lang: keep
  };
  const std::string g = lower(trimmed(genre));
  for (const auto& k : known)
    if (g == k.name) return k.frame;
  return 0;
}

uint64_t fnv1a_64(const std::string& s) {
  uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

std::string read_text(const char* path) {
  std::string out;
  FILE* f = asset_open(path);
  if (!f) return out;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return text_as_utf8(out);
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

// As copy_str, without half a character at the end.
void copy_text(char* dst, size_t cap, const std::string& src) {
  size_t n = std::min(cap - 1, src.size());
  while (n < src.size() && n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) --n;
  std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

// SongInfo.TitleLanguage: a header's ending as a language of the interface, -1 for another one.
int title_language(const std::string& ending) {
  static const struct { const char* ending; Lang lang; } known[] = {
      {"en", LANG_EN}, {"ja", LANG_JA}, {"jp", LANG_JA}, {"zh", LANG_ZH}, {"cn", LANG_ZH}, {"zh_cn", LANG_ZH}, {"zh-cn", LANG_ZH},
  };
  for (const auto& k : known)
    if (ending == k.ending) return k.lang;
  return -1;
}

const char* kept_text(const std::string& text) {
  char* kept = (char*)std::malloc(text.size() + 1);
  if (kept) std::memcpy(kept, text.c_str(), text.size() + 1);
  return kept;
}

// SongSearchQuery.MatchesLocal: the values of the TITLE*, SUBTITLE* and MAKER headers. For
// songlib_free_search. SongInfo.Read has the song's names from the same headers.
void read_names(const std::string& text, const std::string& title, const std::string& subtitle, OtpvSongEntry* e) {
  std::string found, names[2][LANGUAGES];
  ot::tja::Lines lines(text.data(), text.size());
  for (ot::tja::Line line; lines.next(&line);) {
    if (line.kind != ot::tja::LineKind::Header) continue;
    const std::string key = lower(line.key), &value = line.value;
    if (key.compare(0, 5, "title") != 0 && key.compare(0, 8, "subtitle") != 0 && key != "maker") continue;
    songlib_search_line(&found, value);
    const int which = key[0] == 's', lang = key == "maker" ? -1 : title_language(key.substr(which ? 8 : 5));
    if (lang >= 0) names[which][lang] = value;
  }
  songlib_set_names(e, &found, 0, title, names[0]);
  songlib_set_names(e, &found, 1, subtitle, names[1]);
  e->search = kept_text(found);
}

// The title the records of a chart have always been kept under: TITLE as it was read before the charts were read as
// upstream reads them (lines.hpp), with its comments, and with the wide spaces at its ends.
std::string title_of_records(const std::string& text, const std::string& now) {
  const auto trim = [](const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
  };
  if (text.find('\n') == std::string::npos) return now;  // of lone CRs, which were no lines
  std::string title;
  bool in_block = false;
  for (size_t at = text.compare(0, 3, "\xEF\xBB\xBF") ? 0 : 3; at < text.size();) {
    const size_t end = std::min(text.find('\n', at), text.size());
    std::string line = text.substr(at, end - at);
    at = end + 1;
    line = trim(line.substr(0, line.find("//")));
    if (!line.empty() && line[0] == '#') {
      const std::string command = ot::tja::upper(line.substr(0, line.find_first_of(" \t")));
      if (command == "#START") in_block = true;
      if (command == "#END") in_block = false;
      continue;
    }
    const size_t colon = line.find(':');
    if (!in_block && colon != std::string::npos && ot::tja::upper(trim(line.substr(0, colon))) == "TITLE") title = trim(line.substr(colon + 1));
  }
  return title.empty() ? "Untitled" : title.substr(0, sizeof OtpvSongEntry().title - 1);
}

bool fill_entry_from_text(const std::string& text, const char* tja_path, int builtin_idx,
                          OtpvSongEntry* e) {
  ot::tja::ParseResult r = ot::tja::parse(text);
  if (!r.ok || r.song.courses.empty()) return false;
  std::memset(e, 0, sizeof *e);
  copy_str(e->title, sizeof e->title, r.song.title.empty() ? "Untitled" : r.song.title);
  copy_str(e->subtitle, sizeof e->subtitle, r.song.subtitle);
  copy_str(e->maker, sizeof e->maker, r.song.maker);
  copy_str(e->genre, sizeof e->genre, r.song.genre);
  e->genre_frame = genre_frame(r.song.genre);
  e->demo_start = r.song.demo_start_sec;
  e->bpm = r.song.bpm;
  e->offset_sec = r.song.offset_sec;
  e->builtin_idx = builtin_idx;
  read_names(text, r.song.title, r.song.subtitle, e);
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
  const std::string records = title_of_records(text, e->title);
  for (const auto* c : sorted) {
    if (nc >= OTPV_MAX_COURSES) break;
    OtpvCourseInfo& ci = e->courses[nc++];
    const std::string key = records + "|" + ot::tja::course_name(c->records);
    songlib_set_course(&ci, (int)c->course, c->level, key.c_str());
    ci.total_hittable = c->don + c->ka + c->big_don + c->big_ka + c->kadon;
    ci.has_branch = c->has_branch ? 1 : 0;
    ci.balloon_total = c->balloon_total;
    ci.duration_ms = c->duration_ms;
  }
  e->num_courses = nc;
  return nc > 0;
}

// A directory's sub-directories and the files with that ending, each in ordinal order
// (LocalSongScanner.Files, Directories).
void list_dir(const std::string& dir, std::vector<std::string>* dirs, std::vector<std::string>* files, const char* suffix = ".tja") {
#ifdef __vita__
  SceUID dfd = sceIoDopen(dir.c_str());
  if (dfd < 0) return;
  SceIoDirent ent;
  for (;;) {
    std::memset(&ent, 0, sizeof ent);
    if (sceIoDread(dfd, &ent) <= 0) break;
    const std::string name = ent.d_name;
    if (name == "." || name == "..") continue;
    if (SCE_S_ISDIR(ent.d_stat.st_mode)) dirs->push_back(name);
    else if (ends_with(name, suffix)) files->push_back(name);
  }
  sceIoDclose(dfd);
#else
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::directory_iterator it(fs::u8path(dir), fs::directory_options::skip_permission_denied, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    std::error_code e2;
    const std::string name = it->path().filename().u8string();
    if (it->is_directory(e2)) dirs->push_back(name);
    else if (ends_with(name, suffix)) files->push_back(name);
  }
#endif
  std::sort(dirs->begin(), dirs->end());
  std::sort(files->begin(), files->end());
}

// LocalSongScanner.ReadBoxDef: "#KEY:value" lines, the last of a key winning. Its title in a language is in
// #TITLEEN, #TITLEJA or #TITLEZH; the port has always read #TITLEZHHANS too.
OtpvFolder read_box_def(const std::string& path, const std::string& dir_name) {
  std::string title, names[LANGUAGES], zh_hans, genre, collection, preset;
  bool has_genre = false, named[LANGUAGES] = {};
  std::string text = read_text(path.c_str());
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = trimmed(text.substr(at, end - at));
    at = end + 1;
    const size_t colon = line.find(':');
    if (line.empty() || line[0] != '#' || colon == std::string::npos) continue;
    const std::string key = trimmed(line.substr(0, colon)), value = trimmed(line.substr(colon + 1));
    if (key == "#TITLE") title = value;
    else if (key == "#TITLEEN") { names[LANG_EN] = value; named[LANG_EN] = true; }
    else if (key == "#TITLEJA") { names[LANG_JA] = value; named[LANG_JA] = true; }
    else if (key == "#TITLEZH") { names[LANG_ZH] = value; named[LANG_ZH] = true; }
    else if (key == "#TITLEZHHANS") zh_hans = value;
    else if (key == "#GENRE") { genre = value; has_genre = true; }
    else if (key == "#COLLECTION") collection = value;
    else if (key == "#SCENEPRESET") preset = value;
  }
  OtpvFolder f = {};
  if (!named[LANG_ZH] && !zh_hans.empty()) { names[LANG_ZH] = zh_hans; named[LANG_ZH] = true; }
  for (int lang = 0; lang < LANGUAGES; ++lang) {
    const std::string& name = named[lang] ? names[lang] : title;
    copy_text(f.names[lang], sizeof f.names[lang], name.empty() ? dir_name : name);
  }
  songlib_name_folders(&f, 1);
  f.genre = genre_frame(has_genre ? genre : collection);
  copy_str(f.preset, sizeof f.preset, preset);
  return f;
}

// ---------------------------------------------------------------- what the last scan read
// Reading and parsing every chart takes the console tens of milliseconds each, at every start. What was made
// of one is kept, for as long as its file has the same size and time.
struct Remembered {
  OtpvSongEntry entry;
  std::string search;
  uint64_t size, time;
  bool seen;
};
std::string g_memory_path;
std::unordered_map<std::string, Remembered> g_memory;
bool g_memory_changed;
constexpr uint32_t MEMORY_MAGIC = 0x3353544Fu;  // "OTS3"; to be raised when fill_entry_from_text makes other entries

bool stamp_of(const std::string& path, uint64_t* size, uint64_t* time) {
#ifdef __vita__
  SceIoStat st;
  if (sceIoGetstat(path.c_str(), &st) < 0) return false;
  const SceDateTime& t = st.st_mtime;
  *size = (uint64_t)st.st_size;
  *time = ((((((uint64_t)t.year * 13 + t.month) * 32 + t.day) * 24 + t.hour) * 60 + t.minute) * 60 + t.second) * 1000000 + t.microsecond;
#else
  std::error_code ec;
  const auto at = std::filesystem::u8path(path);
  *size = (uint64_t)std::filesystem::file_size(at, ec);
  if (ec) return false;
  *time = (uint64_t)std::filesystem::last_write_time(at, ec).time_since_epoch().count();
  if (ec) return false;
#endif
  return true;
}

// Each: the search text's length, size, time, the search text, the entry (its path is the key).
void recall() {
  g_memory.clear();
  g_memory_changed = false;
  FILE* f = g_memory_path.empty() ? nullptr : asset_open(g_memory_path.c_str());
  if (!f) return;
  uint32_t head[2];
  if (std::fread(head, sizeof head, 1, f) == 1 && head[0] == MEMORY_MAGIC && head[1] == sizeof(OtpvSongEntry)) {
    uint64_t about[3];
    Remembered r;
    r.seen = false;
    while (std::fread(about, sizeof about, 1, f) == 1 && about[0] < 65536) {
      r.search.resize((size_t)about[0]);
      if (about[0] && std::fread(&r.search[0], 1, r.search.size(), f) != r.search.size()) break;
      if (std::fread(&r.entry, sizeof r.entry, 1, f) != 1) break;
      OtpvSongEntry& e = r.entry;
      if (e.num_courses < 1 || e.num_courses > OTPV_MAX_COURSES || !std::memchr(e.tja_path, 0, sizeof e.tja_path)) break;
      r.size = about[1];
      r.time = about[2];
      g_memory[e.tja_path] = r;
    }
  }
  std::fclose(f);
}

void remember() {
  bool gone = false;
  for (const auto& m : g_memory) gone = gone || !m.second.seen;
  if (!g_memory_path.empty() && (g_memory_changed || gone)) {
    const std::string next = g_memory_path + ".tmp";
    if (FILE* f = std::fopen(next.c_str(), "wb")) {
      std::setvbuf(f, nullptr, _IOFBF, 32 * 1024);
      const uint32_t head[2] = {MEMORY_MAGIC, (uint32_t)sizeof(OtpvSongEntry)};
      bool written = std::fwrite(head, sizeof head, 1, f) == 1;
      for (const auto& m : g_memory) {
        const Remembered& r = m.second;
        if (!r.seen) continue;
        const uint64_t about[3] = {r.search.size(), r.size, r.time};
        written = written && std::fwrite(about, sizeof about, 1, f) == 1 &&
                  std::fwrite(r.search.data(), 1, r.search.size(), f) == r.search.size() && std::fwrite(&r.entry, sizeof r.entry, 1, f) == 1;
      }
      written = std::fclose(f) == 0 && written;
      std::remove(g_memory_path.c_str());
      if (!written || std::rename(next.c_str(), g_memory_path.c_str())) std::remove(next.c_str());
    }
  }
  g_memory.clear();
}

// The chart's entry, out of the memory or its file.
bool read_entry(const std::string& path, OtpvSongEntry* e) {
  uint64_t size = 0, time = 0, some;
  const bool stamped = !g_memory_path.empty() && path.size() < sizeof e->tja_path && stamp_of(path, &size, &time);
  if (stamped) {
    const auto known = g_memory.find(path);
    // Music that was missing may have come, or gone.
    if (known != g_memory.end() && known->second.size == size && known->second.time == time && known->second.entry.ogg_path[0] &&
        stamp_of(known->second.entry.ogg_path, &some, &some)) {
      *e = known->second.entry;
      e->search = kept_text(known->second.search);
      known->second.seen = true;
      return true;
    }
  }
  const std::string text = read_text(path.c_str());
  if (text.empty() || !fill_entry_from_text(text, path.c_str(), -1, e)) return false;
  if (stamped && e->ogg_path[0]) {
    Remembered& r = g_memory[path];
    r = Remembered{*e, e->search ? e->search : "", size, time, true};
    r.entry.search = nullptr;
    g_memory_changed = true;
  }
  return true;
}

std::atomic<int> g_scanned{0};  // songs, by the scan at hand

struct Library {
  OtpvSongEntry* songs;
  int count, max;
  std::vector<OtpvFolder> folders;
  std::vector<std::string> tops;  // each song's first directory under the root
};

// LocalSongScanner.Collect: a directory with a box.def is a folder read on its own; one without
// lists its charts and folders where it is itself.
void collect(Library* lib, const std::string& dir, int folder, const std::string& top, int depth) {
  std::vector<std::string> dirs, files;
  list_dir(dir, &dirs, &files);
  std::string base = dir;
  if (!base.empty() && base.back() != '/' && base.back() != ':') base.push_back('/');
  for (const std::string& name : files) {
    if (lib->count >= lib->max) return;
    if (!read_entry(base + name, &lib->songs[lib->count])) continue;
    lib->songs[lib->count++].folder = folder;
    g_scanned = lib->count;
    lib->tops.push_back(top);
  }
  if (depth >= 8) return;
  for (const std::string& name : dirs) {
    const std::string child = base + name, box = child + "/box.def";
    int inside = folder;
    if (file_exists(box.c_str()) && (int)lib->folders.size() < OTPV_MAX_FOLDERS) {
      inside = (int)lib->folders.size();
      lib->folders.push_back(read_box_def(box, name));
      lib->folders.back().parent = folder;
    }
    collect(lib, child, inside, depth == 0 ? name : top, depth + 1);
  }
}

// A library with no box.def at all keeps its first directories as folders. Upstream would list it
// flat; the port's own libraries have always been read this way.
void folders_from_directories(Library* lib) {
  if (lib->folders.size() > 1) return;
  for (int i = 0; i < lib->count; ++i) {
    const std::string& top = lib->tops[i];
    if (top.empty()) continue;
    size_t f = 1;
    for (; f < lib->folders.size(); ++f)
      if (top == lib->folders[f].title) break;
    if (f == lib->folders.size()) {
      if (f >= OTPV_MAX_FOLDERS) continue;
      OtpvFolder made = {};
      copy_str(made.title, sizeof made.title, top);
      const size_t name = top.find_first_not_of("0123456789 ._-");
      made.genre = genre_frame(name == std::string::npos ? top : top.substr(name));
      made.parent = 0;
      lib->folders.push_back(made);
    }
    lib->songs[i].folder = (int)f;
  }
}

// A folder with no chart anywhere beneath it is left out.
void drop_empty_folders(Library* lib) {
  const int n = (int)lib->folders.size();
  std::vector<int> songs(n, 0), index(n, 0);
  for (int i = 0; i < lib->count; ++i)
    for (int f = lib->songs[i].folder; f >= 0; f = lib->folders[f].parent) ++songs[f];
  std::vector<OtpvFolder> kept;
  for (int f = 0; f < n; ++f) {
    if (f && !songs[f]) continue;
    index[f] = (int)kept.size();
    kept.push_back(lib->folders[f]);
    if (f) kept.back().parent = index[lib->folders[f].parent];
  }
  for (int i = 0; i < lib->count; ++i) lib->songs[i].folder = index[lib->songs[i].folder];
  lib->folders = kept;
}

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

struct CountRec {
  uint64_t key;
  int32_t counts[4];
};
std::string counts_path(const char* scores) { return std::string(scores) + ".counts"; }

std::vector<CountRec> read_counts(const char* scores) {
  std::vector<CountRec> recs;
  if (FILE* f = std::fopen(counts_path(scores).c_str(), "rb")) {
    CountRec r;
    while (std::fread(&r, sizeof r, 1, f) == 1) recs.push_back(r);
    std::fclose(f);
  }
  return recs;
}

struct Saved {
  std::string path;
  ScoreRec score;
  bool counted;
  CountRec counts;
};
std::vector<Saved> g_saved;  // in memory, not yet in the files
struct Kept {
  int score, crown, rank, has_counts, counts[4];
};
std::unordered_map<uint64_t, Kept> g_kept;  // all the bests there are, so that nobody reads them from the card again
pthread_mutex_t g_saved_lock = PTHREAD_MUTEX_INITIALIZER;    // over both, for a moment only: the game takes it
pthread_mutex_t g_writing_lock = PTHREAD_MUTEX_INITIALIZER;  // over the files

void show(const Kept& k, OtpvCourseInfo* c) {
  c->best_score = k.score;
  c->best_crown = k.crown;
  c->best_rank = k.rank;
  c->has_counts = k.has_counts;
  std::memcpy(c->best_counts, k.counts, sizeof c->best_counts);
}

void keep(const Saved& made, std::unordered_map<uint64_t, Kept>* kept) {
  Kept& k = (*kept)[made.score.key];
  k.score = made.score.score;
  k.crown = made.score.crown;
  k.rank = made.score.rank;
  if (!made.counted) return;
  std::memcpy(k.counts, made.counts.counts, sizeof k.counts);
  k.has_counts = 1;
}

// Reads the records there are and writes them again with this one, under another name first.
void write_saved(const Saved& made) {
  const char* const path = made.path.c_str();
  std::vector<ScoreRec> recs;
  if (FILE* f = std::fopen(path, "rb")) {
    uint32_t magic = 0;
    if (std::fread(&magic, 4, 1, f) == 1 && magic == 0x5650544Fu) {
      ScoreRec r;
      while (std::fread(&r, sizeof r, 1, f) == 1) recs.push_back(r);
    }
    std::fclose(f);
  }
  bool updated = false;
  for (ScoreRec& r : recs)
    if (!updated && r.key == made.score.key) { r = made.score; updated = true; }
  if (!updated) recs.push_back(made.score);
  const std::string tmp = made.path + ".tmp";
  FILE* wf = std::fopen(tmp.c_str(), "wb");
  if (!wf) return;
  const uint32_t magic = 0x5650544Fu;
  std::fwrite(&magic, 4, 1, wf);
  for (const ScoreRec& r : recs) std::fwrite(&r, sizeof r, 1, wf);
  std::fclose(wf);
  std::remove(path);
  std::rename(tmp.c_str(), path);
  if (!made.counted) return;
  std::vector<CountRec> kept = read_counts(path);
  bool found = false;
  for (CountRec& r : kept)
    if (r.key == made.counts.key) { r = made.counts; found = true; }
  if (!found) kept.push_back(made.counts);
  if (FILE* cf = std::fopen(counts_path(path).c_str(), "wb")) {
    std::fwrite(kept.data(), sizeof(CountRec), kept.size(), cf);
    std::fclose(cf);
  }
}

void files_under(const std::string& dir, const char* suffix, int depth, std::vector<std::string>* out) {
  std::vector<std::string> dirs, files;
  list_dir(dir, &dirs, &files, suffix);
  for (const std::string& name : files) out->push_back(dir + "/" + name);
  for (const std::string& name : dirs)
    if (depth < 8) files_under(dir + "/" + name, suffix, depth + 1, out);
}

}  // namespace

std::vector<std::string> songlib_files(const std::string& dir, const char* suffix) {
  std::vector<std::string> out;
  files_under(dir, suffix, 0, &out);
  std::sort(out.begin(), out.end());
  return out;
}
std::string songlib_text(const std::string& path) { return read_text(path.c_str()); }
uint64_t songlib_hash(const std::string& text) { return fnv1a_64(text); }

bool songlib_blank(const std::string& text) {
  for (size_t i = 0; i < text.size(); ++i) {
    if (text.compare(i, 3, "\u3000") == 0) i += 2;
    else if (!std::strchr(" \t\r\n\v\f", text[i])) return false;
  }
  return true;
}

uint16_t songlib_search_line(std::string* search, std::string line) {
  for (char& c : line) if (c == '\n' || c == '\r') c = ' ';
  if (line.empty()) return 1;
  for (size_t at = 0; at < search->size();) {
    const size_t end = std::min(search->find('\n', at), search->size());
    if (end - at == line.size() && search->compare(at, end - at, line) == 0) return at < 65000 ? (uint16_t)(at + 2) : 0;
    at = end + 1;
  }
  if (!search->empty()) *search += '\n';
  const size_t at = search->size();
  *search += line;
  return at < 65000 ? (uint16_t)(at + 2) : 0;
}

void songlib_set_names(OtpvSongEntry* song, std::string* search, int which, const std::string& own, const std::string (&translated)[LANGUAGES]) {
  song->names[which][0] = songlib_search_line(search, own);
  for (int lang = 0; lang < LANGUAGES; ++lang)
    song->names[which][1 + lang] = songlib_blank(translated[lang]) ? song->names[which][0] : songlib_search_line(search, translated[lang]);
}

extern "C" {

int songlib_scanned(void) { return g_scanned; }

static void name_of(const OtpvSongEntry* s, int which, int column, char (&out)[96]) {
  const int place = s->names[which][column];
  if (!place || !s->search) return;
  const char* from = place > 1 ? s->search + place - 2 : "";
  copy_text(out, sizeof out, std::string(from, std::strcspn(from, "\n")));
  if (!which && !s->server && !out[0]) copy_text(out, sizeof out, "Untitled");
}

void songlib_name_songs(OtpvSongEntry* songs, int count) {
  const int column = 1 + lang_now();
  for (int i = 0; i < count; ++i) {
    name_of(&songs[i], 0, column, songs[i].title);
    name_of(&songs[i], 1, column, songs[i].subtitle);
  }
}

void songlib_own_names(const OtpvSongEntry* song, char title[96], char subtitle[96]) {
  char names[2][96];
  std::memcpy(names[0], song->title, sizeof names[0]);
  std::memcpy(names[1], song->subtitle, sizeof names[1]);
  for (int which = 0; which < 2; ++which) name_of(song, which, 0, names[which]);
  std::memcpy(title, names[0], sizeof names[0]);
  std::memcpy(subtitle, names[1], sizeof names[1]);
}

void songlib_name_folders(OtpvFolder* folders, int count) {
  const Lang lang = lang_now();
  for (int i = 0; i < count; ++i) {
    OtpvFolder& f = folders[i];
    if (f.text) copy_text(f.title, sizeof f.title, tr(f.text));
    else if (f.names[lang][0]) std::memcpy(f.title, f.names[lang], sizeof f.title);
  }
}

void songlib_keep_scan(const char* path) { g_memory_path = path ? path : ""; }

int songlib_genre_frame(const char* genre) { return genre_frame(genre ? genre : ""); }

void songlib_set_course(OtpvCourseInfo* c, int course_id, double level, const char* key) {
  c->course_id = course_id;
  copy_str(c->course_name, sizeof c->course_name, ot::tja::course_name((ot::tja::Course)course_id));
  c->level = level;
  c->score_key = fnv1a_64(key);
}

int* songlib_link_folders(const OtpvSongEntry* songs, int count, OtpvFolder* folders, int folder_count) {
  int* all = (int*)std::malloc(sizeof(int) * (size_t)(count + 1));
  if (!all) return nullptr;
  int at = 0;
  for (int f = 0; f < folder_count; ++f) {
    folders[f].songs = all + at;
    for (int i = 0; i < count; ++i)
      if (songs[i].folder == f) all[at++] = i;
    folders[f].song_count = (int)(all + at - folders[f].songs);
  }
  return all;
}

int songlib_scan(const char* songs_dir, OtpvSongEntry* out, int max_songs, OtpvFolder* folders,
                 int* folder_count) {
  Library lib = {out, 0, max_songs, {}, {}};
  g_scanned = 0;
  OtpvFolder local = {};
  local.text = N_("本地谱面");
  local.parent = -1;
  lib.folders.push_back(local);
  recall();
  if (songs_dir && *songs_dir) collect(&lib, songs_dir, 0, "", 0);
  remember();
  folders_from_directories(&lib);
#ifdef __vita__
  // Also check single-file fallback ux0:data/ourtaiko/chart.tja
  if (lib.count < max_songs && file_exists("ux0:data/ourtaiko/chart.tja")) {
    std::string text = read_text("ux0:data/ourtaiko/chart.tja");
    if (!text.empty() && fill_entry_from_text(text, "ux0:data/ourtaiko/chart.tja", -1, &out[lib.count]))
      ++lib.count;
  }
#endif
#ifndef __vita__
  // Host tests and previews only; the Vita release does not carry these test songs.
  for (int i = 0; i < NUM_BUILTINS && lib.count < max_songs; ++i)
    if (fill_entry_from_text(BUILTINS[i], "", i, &out[lib.count])) ++lib.count;
#endif
  drop_empty_folders(&lib);
  // A song wears its folder's genre when the folder has one, else its own.
  for (int i = 0; i < lib.count; ++i)
    if (lib.folders[out[i].folder].genre) out[i].genre_frame = lib.folders[out[i].folder].genre;
  *folder_count = (int)lib.folders.size();
  for (int f = 0; f < *folder_count; ++f) folders[f] = lib.folders[f];
  songlib_name_songs(out, lib.count);
  songlib_name_folders(folders, *folder_count);
  return lib.count;
}

static std::string chart_text(const OtpvSongEntry* entry) {
#ifndef __vita__
  if (entry->builtin_idx >= 0 && entry->builtin_idx < NUM_BUILTINS) return BUILTINS[entry->builtin_idx];
#endif
  return entry->tja_path[0] ? read_text(entry->tja_path) : std::string();
}

// TjaNoteTimes.OfSong
int songlib_note_times(const OtpvSongEntry* entry, double** out) {
  *out = nullptr;
  const std::string text = chart_text(entry);
  if (text.empty()) return 0;
  const ot::tja::ParseResult r = ot::tja::parse(text);
  if (!r.ok) return 0;
  const double offset_sec = entry->server ? entry->offset_sec : r.song.offset_sec;
  std::vector<double> times;
  const auto add = [&](const ot::tja::CourseChart& c) {
    for (const ot::tja::Note& n : c.notes)
      if (n.kind != ot::tja::NoteKind::Mine && n.kind != ot::tja::NoteKind::LongEnd && n.kind != ot::tja::NoteKind::None)
        times.push_back(n.time_ms / 1000.0 - offset_sec);
  };
  for (const auto& c : r.song.courses) if (!c.side) add(c);
  if (times.empty() && !r.song.courses.empty()) add(r.song.courses[0]);
  int count = 0;
  copy_all(times, out, &count, [](double t, double& d) { d = t; });
  return count;
}

// `side` -1: the block that is played alone.
static int load_chart(const OtpvSongEntry* entry, int course_slot, int side, OtpvLoadedChart* out) {
  const struct Work { int was = work_on(WORK_CHART); ~Work() { work_on(was); } } work;
  if (!entry || !out || course_slot < 0 || course_slot >= entry->num_courses) return 0;
  const std::string text = chart_text(entry);
  if (text.empty()) return 0;

  ot::tja::ParseOptions options;
  options.sides = side >= 0;
  const ot::tja::ParseResult r = ot::tja::parse(text, options);
  if (!r.ok) return 0;

  const int want_course = entry->courses[course_slot].course_id;
  const ot::tja::CourseChart* found = nullptr;
  for (const auto& c : r.song.courses) {
    if ((int)c.course == want_course && (side < 0 || c.side == side)) { found = &c; break; }
  }
  if (!found && (entry->server || side >= 0)) return 0;  // TJA_BLOCK_MISMATCH
  if (!found) found = &r.song.courses[0];

  std::memset(out, 0, sizeof *out);
  auto beside = [&](std::string name) {
    for (char& ch : name) if (ch == '\\') ch = '/';
    name = dir_of(entry->tja_path) + name;
    return file_exists(name.c_str()) ? name : std::string();
  };
  copy_str(out->preset, sizeof out->preset, r.song.scene_preset);
  if (entry->tja_path[0] && !r.song.bgimage.empty()) copy_str(out->background, sizeof out->background, beside(r.song.bgimage));
  if (entry->tja_path[0] && !entry->server) {
    std::string lyrics;
    for (const std::string& name : r.song.lyrics) {
      const std::string path = beside(name);
      if (!path.empty()) lyrics += path + "\n";
    }
    if (!lyrics.empty()) out->lyrics = strdup(lyrics.c_str());
  }
  out->bpm = found->bpm;
  // PlayableTja.Build: an online chart's OFFSET is the one the server lists.
  out->offset_ms = (entry->server ? entry->offset_sec : r.song.offset_sec) * 1000.0;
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
    d.number = s.number;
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

int songlib_load_chart(const OtpvSongEntry* entry, int course_slot, OtpvLoadedChart* out) {
  return load_chart(entry, course_slot, -1, out);
}

int songlib_load_side(const OtpvSongEntry* entry, int course_slot, int side, OtpvLoadedChart* out) {
  return side >= 0 && load_chart(entry, course_slot, side, out);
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

void songlib_free_search(OtpvSongEntry* songs, int count) {
  for (int i = 0; i < count; ++i) {
    std::free(const_cast<char*>(songs[i].search));
    songs[i].search = nullptr;
  }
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
  std::free(c->lyrics);
  std::memset(c, 0, sizeof *c);
}

void songlib_prepare(void) {
  static bool made;
  if (!made) {
    sync_make(&g_saved_lock, nullptr);
    sync_make(&g_writing_lock, nullptr);
  }
  made = true;
}

void songlib_load_scores(const char* path, OtpvSongEntry* songs, int count) {
  songlib_write_scores(nullptr);
  std::unordered_map<uint64_t, Kept> kept;
  if (FILE* f = path && *path ? std::fopen(path, "rb") : nullptr) {
    uint32_t magic = 0;
    if (std::fread(&magic, 4, 1, f) == 1 && magic == 0x5650544Fu) {
      ScoreRec rec;
      while (std::fread(&rec, sizeof rec, 1, f) == 1) kept[rec.key] = {rec.score, rec.crown, rec.rank, 0, {}};
      for (const CountRec& r : read_counts(path)) {
        Kept& k = kept[r.key];
        std::memcpy(k.counts, r.counts, sizeof k.counts);
        k.has_counts = 1;
      }
    }
    std::fclose(f);
  }
  if (!kept.empty())
    for (int i = 0; i < count; ++i)
      for (int c = 0; c < songs[i].num_courses; ++c) {
        const auto k = kept.find(songs[i].courses[c].score_key);
        if (k != kept.end()) show(k->second, &songs[i].courses[c]);
      }
  pthread_mutex_lock(&g_saved_lock);
  for (const Saved& s : g_saved) keep(s, &kept);  // what came after the files were written
  g_kept.swap(kept);
  pthread_mutex_unlock(&g_saved_lock);
}

int songlib_index_scores(const OtpvSongEntry* songs, int count, OtpvScoreIndex* out) {
  std::memset(out, 0, sizeof *out);
  int courses = 0;
  for (int i = 0; i < count; ++i) courses += songs[i].num_courses;
  out->places = (OtpvScorePlace*)std::malloc(sizeof(OtpvScorePlace) * (size_t)(courses + 1));
  out->scored = (uint8_t*)std::calloc((size_t)count + 1, 1);
  if (!out->places || !out->scored) {
    songlib_free_index(out);
    return 0;
  }
  out->songs = count;
  for (int i = 0; i < count; ++i)
    for (int c = 0; c < songs[i].num_courses; ++c) out->places[out->count++] = {songs[i].courses[c].score_key, i, c};
  std::sort(out->places, out->places + out->count, [](const OtpvScorePlace& a, const OtpvScorePlace& b) {
    return a.key != b.key ? a.key < b.key : a.song != b.song ? a.song < b.song : a.course < b.course;
  });
  return 1;
}

void songlib_free_index(OtpvScoreIndex* index) {
  std::free(index->places);
  std::free(index->scored);
  std::memset(index, 0, sizeof *index);
}

const OtpvScorePlace* songlib_place(const OtpvScoreIndex* index, uint64_t key) {
  const OtpvScorePlace* const end = index->places + index->count;
  const OtpvScorePlace* const at = std::lower_bound((const OtpvScorePlace*)index->places, end, key, [](const OtpvScorePlace& p, uint64_t k) { return p.key < k; });
  return at != end && at->key == key ? at : nullptr;
}

void songlib_clear_bests(OtpvSongEntry* songs, int count, OtpvScoreIndex* index) {
  for (int i = 0; i < index->songs && i < count; ++i) {
    if (!index->scored[i]) continue;
    index->scored[i] = 0;
    for (int c = 0; c < songs[i].num_courses; ++c) show(Kept(), &songs[i].courses[c]);
  }
}

void songlib_show_scores(OtpvSongEntry* songs, int count, OtpvScoreIndex* index) {
  songlib_clear_bests(songs, count, index);
  pthread_mutex_lock(&g_saved_lock);
  for (const auto& k : g_kept)
    for (const OtpvScorePlace* p = songlib_place(index, k.first); p && p < index->places + index->count && p->key == k.first; ++p) {
      if (p->song >= count) continue;
      show(k.second, &songs[p->song].courses[p->course]);
      index->scored[p->song] = 1;
    }
  pthread_mutex_unlock(&g_saved_lock);
}

void songlib_save_score(const char* path, OtpvSongEntry* entry, int course_slot,
                        int score, int crown, int rank, const int counts[4]) {
  if (!entry || course_slot < 0 || course_slot >= entry->num_courses) return;
  OtpvCourseInfo& ci = entry->courses[course_slot];
  // ScoreStore: the counts are the best score's own.
  const bool higher = score > ci.best_score || (!ci.has_counts && score == ci.best_score);
  if (higher && counts) {
    std::memcpy(ci.best_counts, counts, sizeof ci.best_counts);
    ci.has_counts = 1;
  }
  if (score > ci.best_score) ci.best_score = score;
  if (crown > ci.best_crown) ci.best_crown = crown;
  if (rank > ci.best_rank) ci.best_rank = rank;
  if (!path || !*path) return;
  Saved made = {path, {ci.score_key, ci.best_score, ci.best_crown, ci.best_rank, 0}, higher && counts, {ci.score_key, {}}};
  if (made.counted) std::memcpy(made.counts.counts, counts, sizeof made.counts.counts);
  pthread_mutex_lock(&g_saved_lock);
  keep(made, &g_kept);
  g_saved.push_back(made);
  pthread_mutex_unlock(&g_saved_lock);
}

void songlib_write_scores(void*) {
  const struct Work { int was = work_on(WORK_FILES); ~Work() { work_on(was); } } work;
  pthread_mutex_lock(&g_writing_lock);  // who reads them next waits for it, and has all
  std::vector<Saved> now;
  pthread_mutex_lock(&g_saved_lock);
  now.swap(g_saved);
  pthread_mutex_unlock(&g_saved_lock);
  for (const Saved& s : now) write_saved(s);
  pthread_mutex_unlock(&g_writing_lock);
}

}  // extern "C"
