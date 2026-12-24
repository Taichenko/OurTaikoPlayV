#include "dan.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include "json.h"
#include "net.h"

namespace {

typedef std::runtime_error Broken;  // the FormatException a course is listed with

template <size_t N>
void put(char (&out)[N], const std::string& text) {
  size_t n = std::min(text.size(), N - 1);
  while (n < text.size() && n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) --n;  // no half character
  memcpy(out, text.data(), n);
  out[n] = 0;
}

std::string trimmed(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string cased(std::string s, bool upper) {
  for (char& c : s) {
    if (upper && c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (!upper && c >= 'A' && c <= 'Z') c = (char)(c + 32);
  }
  return s;
}

bool is_whole(const Json& v) { return v.is_number() && v.number == std::floor(v.number) && std::fabs(v.number) <= 2147483647.0; }

// A string value, trimmed; with `numbers` an integer is read as its digits (ids, course 0-4).
std::string text_of(const Json& v, bool numbers = false) {
  if (v.type == Json::STRING) return trimmed(v.text);
  if (!numbers || !is_whole(v)) return "";
  return std::to_string((long long)v.number);
}

// JObject.Value<int?> and Value<bool?>, which convert what they can.
int whole_or(const Json& v, int none) {
  if (v.type == Json::NONE) return none;
  if (v.type == Json::NUMBER || v.type == Json::BOOL) return (int)std::nearbyint(v.number);
  char* end = nullptr;
  const long n = v.type == Json::STRING ? strtol(v.text.c_str(), &end, 10) : 0;
  if (!end || end == v.text.c_str() || *end) throw Broken("A value has the wrong type.");
  return (int)n;
}
bool flag_or(const Json& v, bool none) {
  if (v.type == Json::NONE) return none;
  if (v.type == Json::NUMBER || v.type == Json::BOOL) return v.number != 0;
  const std::string t = cased(trimmed(v.text), false);
  if (v.type != Json::STRING || (t != "true" && t != "false")) throw Broken("A value has the wrong type.");
  return t == "true";
}

const char* const COURSES[5] = {"Easy", "Normal", "Hard", "Oni", "Edit"};
const char* const DIFFICULTIES[5] = {N_("简单"), N_("普通"), N_("困难"), N_("魔王"), N_("魔王（里）")};  // Common difficulty.*

// A translated text with its %s filled in, whatever their length.
std::string filled(const char* text, std::initializer_list<std::string> parts) {
  std::string out;
  auto part = parts.begin();
  for (const char* c = text; *c; ++c)
    if (c[0] == '%' && c[1] == 's' && part != parts.end()) out += *part++, ++c;
    else out += *c;
  return out;
}

// SongInfo.DifficultyOf; a course has no Tower or Dan among its songs.
int difficulty_of(const std::string& name) {
  const std::string value = cased(name.substr(0, name.find('_')), false);
  if (value.size() == 1 && value[0] >= '0' && value[0] <= '4') return value[0] - '0';
  if (value == "ura") return 4;
  for (int i = 0; i < 5; ++i)
    if (value == cased(COURSES[i], false)) return i;
  return -1;
}

// DanExam.Sane: a gold on the wrong side of its red is none.
DanBorder read_pair(const DanExam& exam, const Json& pair, const std::string& type) {
  bool right = pair.type == Json::ARRAY && !pair.items.empty() && pair.items.size() <= 2;
  for (const Json& v : pair.items) right = right && is_whole(v);
  if (!right) throw Broken("Exam '" + type + "' borders must be [red] or [red, gold] integers.");
  const int red = (int)pair.items[0].number, gold = (int)pair.items.back().number;
  if (red < 0) throw Broken("Exam '" + type + "' has a negative border.");
  if (red == 0 && exam.less) throw Broken("Exam '" + type + "' (less) needs a border of at least 1.");
  return DanBorder{red, (exam.less ? gold > red : gold < red) ? DAN_GOLD_FULL : gold};
}

DanExam read_exam(const Json& entry, int songs) {
  static const char* const TYPES[] = {"gauge", "good", "ok", "bad", "hits", "score", "combo", "rolls"};
  if (entry.type != Json::OBJECT) throw Broken("An exam must be an object.");
  DanExam exam = {};
  const std::string type = cased(text_of(entry["type"]), false), range = cased(text_of(entry["range"]), false);
  for (exam.type = 0; exam.type < 8 && type != TYPES[exam.type];) ++exam.type;
  if (exam.type == 8) throw Broken("Unknown exam type '" + type + "'.");
  if (range != "more" && range != "less") throw Broken("Exam range must be 'more' or 'less', not '" + range + "'.");
  exam.less = range == "less";
  const Json& value = entry["value"];
  if (value.type != Json::ARRAY || value.items.empty()) throw Broken("Exam '" + type + "' needs a value.");
  for (const Json& v : value.items) exam.per_song |= v.type == Json::ARRAY || v.type == Json::NONE;
  if (!exam.per_song) {
    exam.course = read_pair(exam, value, type);
    return exam;
  }
  if ((int)value.items.size() != songs)
    throw Broken("Exam '" + type + "' has " + std::to_string(value.items.size()) + " per-song values for " + std::to_string(songs) + " songs.");
  if (exam.type == DAN_GAUGE) throw Broken("A gauge exam takes one [red, gold] for the course.");
  int first = -1;
  for (int i = 0; i < songs; ++i) {
    if (value.items[(size_t)i].type == Json::NONE) continue;
    exam.song[i] = read_pair(exam, value.items[(size_t)i], type);
    exam.has[i] = 1;
    if (first < 0) first = i;
  }
  if (first < 0) throw Broken("Exam '" + type + "' has no border for any song.");
  exam.course = exam.song[first];
  return exam;
}

// DanCourse.From, DanCourse.Title: in the interface's language, in English, or as it can be had.
void read_course(const Json& root, DanCourse* c) {
  if (root.type != Json::OBJECT) throw Broken("Not a JSON object.");
  if (whole_or(root["format"], 1) != 1) throw Broken("Unsupported format " + std::to_string(whole_or(root["format"], 1)) + ".");
  const std::string id = text_of(root["id"]);
  if (id.empty()) throw Broken("Missing id.");
  put(c->id, id);

  const Json& title = root["title"];
  std::string shown = title.type == Json::STRING ? title.text : "";
  if (title.type == Json::OBJECT) {
    for (const char* language : {lang_code(), "en"})
      if (shown.empty() && title[language].type == Json::STRING) shown = title[language].text;
    for (const auto& t : title.fields)
      if (shown.empty() && t.second.type == Json::STRING) shown = t.second.text;
  }
  if (shown.empty()) throw Broken("Missing title.");
  put(c->title, shown);
  c->color = whole_or(root["color"], 0);
  c->official = flag_or(root["official"], false);
  put(c->code, cased(text_of(root["code"]), true));

  const Json& songs = root["songs"];
  if (songs.type != Json::ARRAY || songs.items.empty()) throw Broken("A course needs songs.");
  if (songs.items.size() > DAN_SONGS)
    throw Broken("A course has at most 3 songs, not " + std::to_string(songs.items.size()) + ".");
  for (const Json& song : songs.items) {
    const Json& chart = song["chart"];
    if (song.type != Json::OBJECT || chart.type != Json::OBJECT) throw Broken("A song needs a chart.");
    DanSong* s = &c->songs[c->song_count++];
    put(s->sha256, cased(text_of(chart["sha256"]), false));
    put(s->id, text_of(chart["id"], true));
    const std::string side = cased(text_of(chart["side"]), false);
    s->side = side.empty() ? 0 : side == "p1" ? 1 : side == "p2" ? 2 : 3;
    put(s->title, text_of(song["title"]));
    put(s->subtitle, text_of(song["subtitle"]));
    s->hidden = flag_or(song["hidden"], false);
    s->available = flag_or(song["available"], true);
    const std::string name = text_of(chart["course"], true);
    s->course = name.empty() ? 3 : difficulty_of(name);
    if (s->course < 0) throw Broken("Unknown course '" + name + "'.");
    if (c->server ? !s->id[0] : !s->sha256[0] && !s->title[0])
      throw Broken(c->server ? "A server's song needs an id." : "A local song needs a sha256 or a title.");
  }

  for (const Json& exam : root["exams"].type == Json::ARRAY ? root["exams"].items : std::vector<Json>()) {
    if (c->exam_count == DAN_EXAMS) throw Broken("A course has at most " + std::to_string(DAN_EXAMS) + " exams.");
    c->exams[c->exam_count++] = read_exam(exam, c->song_count);
  }
  const Json& dan = root["rewards"]["dan"];
  c->rank = c->server && is_whole(dan) && dan.number >= 6 && dan.number < 25 ? (int)dan.number : -1;  // PlayerInfo.DanFirst, DanCount
}

// ---------------------------------------------------------------- its songs (DanCourseResolver)

class Resolver {
 public:
  Resolver(const OtpvSongEntry* songs, int count) : songs_(songs), count_(count), hashes_((size_t)count) {}

  void resolve(DanCourse* c) {
    for (int i = 0; i < c->song_count; ++i) {
      DanSong* s = &c->songs[i];
      const std::string label = s->title[0] ? s->title : s->sha256[0] ? s->sha256 : s->id;
      const OtpvSongEntry* found = c->server ? on_server(c->server, *s) : local(*s);
      std::string error;
      if (!found) error = filled(tr("找不到歌曲：%s"), {label});
      else if (c->server && !s->available) error = filled(tr("歌曲已变更：%s"), {label});
      else if ((s->slot = slot_of(*found, *s)) < 0) error = filled(tr("没有%s谱面：%s"), {tr(DIFFICULTIES[s->course]), label});
      if (!error.empty()) {
        put(c->error, error);
        return;
      }
      s->song = *found;
      s->song.search = nullptr;  // it belongs to the library the song came from
    }
    set_key(c);
  }

 private:
  static bool has_course(const OtpvSongEntry& song, int course) {
    for (int i = 0; i < song.num_courses; ++i)
      if (song.courses[i].course_id == course) return true;
    return false;
  }

  static int slot_of(const OtpvSongEntry& song, const DanSong& wanted) {
    for (int i = 0; i < song.num_courses; ++i)
      if (song.courses[i].course_id == wanted.course)
        return wanted.side && song.courses[i].side != wanted.side % 3 ? -1 : i;
    return -1;
  }

  const OtpvSongEntry* on_server(int server, const DanSong& wanted) const {
    for (int i = 0; i < count_; ++i)
      if (songs_[i].server == server && !strcmp(songs_[i].online_id, wanted.id)) return &songs_[i];
    return nullptr;
  }

  // By the file's SHA-256, else by the title the chart itself has. Hashing them all takes a while, so the ones with the right title come first.
  const OtpvSongEntry* local(const DanSong& wanted) {
    const OtpvSongEntry* titled = nullptr;
    for (int pass = 0; pass < 2; ++pass)
      for (int i = 0; i < count_; ++i) {
        const OtpvSongEntry& s = songs_[i];
        if (s.server) continue;
        char title[96], subtitle[96];
        songlib_own_names(&s, title, subtitle);
        const bool fits = wanted.title[0] && !strcmp(title, wanted.title);
        if (fits != (pass == 0)) continue;
        if (wanted.sha256[0] && hash_of(i) == wanted.sha256) return &s;
        if (fits && !titled && (!wanted.subtitle[0] || !strcmp(subtitle, wanted.subtitle)) && has_course(s, wanted.course))
          titled = &s;
      }
    return titled;
  }

  const std::string& hash_of(int i) {
    if (hashes_[(size_t)i].empty()) {
      hashes_[(size_t)i] = "-";
      if (FILE* f = songs_[i].tja_path[0] ? fopen(songs_[i].tja_path, "rb") : nullptr) {
        NetHash hash;
        char buffer[4096];
        for (size_t n; (n = fread(buffer, 1, sizeof buffer, f)) > 0;) hash.add(buffer, n);
        fclose(f);
        std::string hex;
        for (unsigned char b : hash.digest()) { char two[3]; snprintf(two, sizeof two, "%02x", b); hex += two; }
        hashes_[(size_t)i] = hex;
      }
    }
    return hashes_[(size_t)i];
  }

  // DanRecordStore.Key: whatever a course is known by, so that changing any of it starts a new record.
  static void set_key(DanCourse* c) {
    std::string text = std::string(c->id) + "\n" + std::to_string(c->server) + "\n";
    char part[64];
    for (int i = 0; i < c->song_count; ++i) {
      const DanSong& s = c->songs[i];
      snprintf(part, sizeof part, "%016llx/%016llx\n", (unsigned long long)s.song.courses[s.slot].score_key,
               (unsigned long long)s.song.courses[s.slot].block);
      text += part;
    }
    for (int i = 0; i < c->exam_count; ++i) {
      const DanExam& e = c->exams[i];
      snprintf(part, sizeof part, "%d,%d,%d,%d", e.type, e.less, e.course.red, e.course.gold);
      text += part;
      for (int j = 0; e.per_song && j < c->song_count; ++j) {
        snprintf(part, sizeof part, ";%d/%d", e.song[j].red, e.song[j].gold);
        text += e.has[j] ? part : ";-";
      }
      text += "\n";
    }
    unsigned long long h = 14695981039346656037ULL;
    for (unsigned char b : text) h = (h ^ b) * 1099511628211ULL;
    snprintf(c->key, sizeof c->key, "%016llx", h);
  }

  const OtpvSongEntry* songs_;
  int count_;
  std::vector<std::string> hashes_;
};

DanCourse* new_course(int server) {
  DanCourse* c = (DanCourse*)calloc(1, sizeof *c);
  c->server = server;
  c->rank = -1;
  return c;
}

// A course that cannot be read is listed by its name, with what is wrong with it.
DanCourse* course_from(const Json& root, int server, const std::string& name, Resolver* resolver) {
  DanCourse* c = new_course(server);
  try {
    read_course(root, c);
    resolver->resolve(c);
  } catch (const Broken& broken) {
    *c = DanCourse{};
    c->server = server;
    c->rank = -1;
    put(c->id, name);
    put(c->title, name);
    put(c->error, broken.what());
  }
  return c;
}

void add(DanPage* page, int at, DanCourse* c) {
  page->courses = (DanCourse**)realloc(page->courses, sizeof(DanCourse*) * (size_t)(page->count + 1));
  memmove(page->courses + at + 1, page->courses + at, sizeof(DanCourse*) * (size_t)(page->count - at));
  page->courses[at] = c;
  ++page->count;
}

// ---------------------------------------------------------------- the records

struct Attempt {
  int verdict = 0, score = 0, arrival = 0, gauge = 0;
  std::vector<DanStats> songs;
};

void for_attempts(const char* path, const char* key, const std::function<void(const Attempt&)>& use) {
  FILE* f = path && key[0] ? fopen(path, "rb") : nullptr;
  if (!f) return;
  std::string line;
  for (int c; (c = fgetc(f)) != EOF;) {
    if (c != '\n') { line += (char)c; continue; }
    Json v;
    // The key stands in a line as it is written, which spares reading the others.
    if (line.find(key) != std::string::npos && json_parse(line, &v) && v["key"].text == key) {
      Attempt a;
      a.verdict = (int)v["verdict"].number;
      a.score = (int)v["score"].number;
      a.arrival = (int)v["arrival"].number;
      a.gauge = (int)v["gauge"].number;
      for (const Json& s : v["songs"].items) {
        DanStats stats = {};
        int* const to[9] = {&stats.good, &stats.ok, &stats.bad, &stats.rolls, &stats.score, &stats.max_combo, &stats.adlib_good, &stats.adlib_ok, &stats.mines};
        for (size_t i = 0; i < 9 && i < s.items.size(); ++i) *to[i] = (int)s.items[i].number;
        a.songs.push_back(stats);
      }
      use(a);
    }
    line.clear();
  }
  fclose(f);
}

DanStats operator+(const DanStats& a, const DanStats& b) {
  return DanStats{a.good + b.good, a.ok + b.ok, a.bad + b.bad, a.rolls + b.rolls, a.score + b.score, std::max(a.max_combo, b.max_combo),
                  a.adlib_good + b.adlib_good, a.adlib_ok + b.adlib_ok, a.mines + b.mines};
}

int counted(int type, const DanStats& s, int gauge) {
  switch (type) {
    case DAN_GAUGE: return gauge;
    case DAN_GOOD: return s.good;
    case DAN_OK: return s.ok;
    case DAN_BAD: return s.bad;
    case DAN_HITS: return s.good + s.ok + s.rolls;
    case DAN_SCORE: return s.score;
    case DAN_COMBO: return s.max_combo;
    default: return s.rolls;
  }
}

}  // namespace

extern "C" {

// ---------------------------------------------------------------- the pages (DanSelectPages)

const char* dan_page_title(int page) {
  static const char* const TITLES[DAN_PAGES] = {N_("本地"), "Fanmade", "Database"};
  return tr(TITLES[page]);
}

const char* dan_rank_name(int rank) {
  static const char* const NAMES[25] = {
      N_("初级"), N_("十级"), N_("九级"), N_("八级"), N_("七级"), N_("六级"), N_("五级"), N_("四级"), N_("三级"),
      N_("二级"), N_("一级"), N_("初段"), N_("二段"), N_("三段"), N_("四段"), N_("五段"), N_("六段"), N_("七段"),
      N_("八段"), N_("九段"), N_("十段"), N_("玄人"), N_("名人"), N_("超人"), N_("达人")};
  return rank >= 0 && rank < 25 ? tr(NAMES[rank]) : "";
}

void dan_build_pages(DanPages* out, const char* songs_dir, const char* const server_json[3], const OtpvSongEntry* songs, int song_count) {
  memset(out, 0, sizeof *out);
  Resolver resolver(songs, song_count);
  static const char SUFFIX[] = ".otdan.json";
  if (songs_dir && *songs_dir)
    for (const std::string& path : songlib_files(std::string(songs_dir) + "/Dan", SUFFIX)) {
      Json root;
      const size_t slash = path.find_last_of('/') + 1;
      std::string text = songlib_text(path);
      if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
      if (!json_parse(text, &root)) root = Json();
      add(&out->pages[0], out->pages[0].count, course_from(root, 0, path.substr(slash, path.size() - slash - (sizeof SUFFIX - 1)), &resolver));
    }
  for (int server = 1; server < DAN_PAGES; ++server) {
    DanPage* page = &out->pages[server];
    Json list;
    if (server_json[server]) json_parse(server_json[server], &list);
    for (const Json& root : list["dans"].items) {
      // Only official courses are listed; the rest are reached by their code.
      DanCourse* c = course_from(root, server, "", &resolver);
      if (c->official && !c->error[0]) add(page, page->count, c);
      else dan_free_course(c);
    }
    std::stable_sort(page->courses, page->courses + page->count, [](const DanCourse* a, const DanCourse* b) {
      return (unsigned)a->rank < (unsigned)b->rank;  // -1 goes last
    });
    DanCourse* gaiden = new_course(server);
    put(gaiden->id, "gaiden");
    put(gaiden->title, tr("外传"));
    gaiden->color = 6;
    gaiden->gaiden = 1;
    add(page, page->count, gaiden);
  }
  out->rank_max = -1;
  for (const DanPage& page : out->pages)
    for (int i = 0; i < page.count; ++i) out->rank_max = std::max(out->rank_max, page.courses[i]->rank);
}

void dan_free_course(DanCourse* course) { free(course); }

DanCourse* dan_copy_course(const DanCourse* course) {
  DanCourse* c = (DanCourse*)malloc(sizeof *c);
  if (c) *c = *course;
  return c;
}

void dan_free_pages(DanPages* pages) {
  for (DanPage& page : pages->pages) {
    for (int i = 0; i < page.count; ++i) dan_free_course(page.courses[i]);
    free(page.courses);
  }
  memset(pages, 0, sizeof *pages);
}

int dan_insert(DanPages* pages, int server, const char* json, const OtpvSongEntry* songs, int song_count) {
  Json root;
  if (!json_parse(json, &root)) return -1;
  Resolver resolver(songs, song_count);
  DanCourse* c = new_course(server);
  try {
    read_course(root, c);
  } catch (const Broken&) {
    dan_free_course(c);
    return -1;
  }
  resolver.resolve(c);
  DanPage* page = &pages->pages[server];
  int at = 0;
  for (; at < page->count; ++at)
    if (!page->courses[at]->gaiden && !strcmp(page->courses[at]->id, c->id)) {
      dan_free_course(page->courses[at]);
      page->courses[at] = c;
      return at;
    }
  for (at = 0; at < page->count && !page->courses[at]->gaiden;) ++at;
  add(page, at, c);
  return at;
}

int dan_clean_code(const char* typed, char out[7]) {
  int n = 0;
  for (; *typed; ++typed) {
    const unsigned char c = (unsigned char)*typed;
    if (c >= 0x80) return 0;
    if (!isalnum(c)) continue;
    if (n == 6) return 0;
    out[n++] = (char)toupper(c);
  }
  out[n] = 0;
  return n == 6;
}

// ---------------------------------------------------------------- exams (DanExam)

int dan_border(const DanExam* exam, int song, DanBorder* out) {
  *out = exam->course;
  if (!exam->per_song || song < 0) return 1;
  if (song >= DAN_SONGS || !exam->has[song]) return 0;
  *out = exam->song[song];
  return 1;
}

DanBorder dan_resolve(const DanExam* exam, DanBorder border, int notes) {
  if (border.gold != DAN_GOLD_FULL) return border;
  if (exam->less) border.gold = 1;
  else if (exam->type == DAN_GAUGE) border.gold = 100;
  else if (exam->type == DAN_GOOD || exam->type == DAN_HITS || exam->type == DAN_COMBO) border.gold = std::max(border.red, notes);
  else border.gold = border.red;
  return border;
}

int dan_tier(const DanExam* exam, DanBorder border, int value) {
  if (exam->less) return value >= border.red ? 0 : value < border.gold ? 2 : 1;
  return value < border.red ? 0 : value >= border.gold ? 2 : 1;
}

DanBar dan_bar(const DanExam* exam, DanBorder border, int value, int live, int near_end, int just_before_end) {
  const int down = exam->less;
  if (border.gold > 0 && (down ? value < border.gold : value >= border.gold)) {
    if (!live || !down) return DAN_BAR_MAX;
    if (just_before_end) return DAN_BAR_MAX_SOON2;
    if (near_end) return DAN_BAR_MAX_SOON;
  }
  int gauge = border.red > 0 ? (int)std::floor(100.0 * value / border.red) : 100;
  gauge = std::max(0, std::min(100, gauge));
  if (down) gauge = 100 - gauge;
  if (gauge <= 0) return DAN_BAR_EMPTY;
  if (!down) return gauge <= 49 ? DAN_BAR_UP_50 : gauge <= 99 ? DAN_BAR_UP_80 : DAN_BAR_UP_100;
  const int good = border.red > 0 && border.gold > 0 ? 100 - (int)std::floor(100.0 * border.gold / border.red) : 100;
  return gauge < 30 ? DAN_BAR_DOWN_80 : gauge <= good ? DAN_BAR_UP_80 : DAN_BAR_DOWN_100;
}

void dan_caption(const DanExam* exam, int red, char* out, int size) {
  snprintf(out, (size_t)size, exam->type == DAN_GAUGE ? (exam->less ? tr("少于 %d ％") : tr("%d ％以上")) : exam->less ? tr("少于 %d") : tr("%d 以上"), red);
}

// ---------------------------------------------------------------- a run (DanProgress)

void dan_progress_start(DanProgress* p, const DanCourse* course, const int* notes) {
  memset(p, 0, sizeof *p);
  p->course = course;
  for (int i = 0; i < course->song_count; ++i) p->total_notes += p->notes[i] = notes[i];
  p->total_notes = std::max(1, p->total_notes);
}

DanStats dan_total(const DanProgress* p) {
  DanStats sum = p->current;
  for (int i = 0; i < p->song; ++i) sum = sum + p->finished[i];
  return sum;
}

int dan_value(const DanProgress* p, const DanExam* exam, int song) {
  static const DanStats NONE = {};
  return counted(exam->type, song < 0 ? dan_total(p) : song < p->song ? p->finished[song] : song == p->song ? p->current : NONE, p->gauge);
}

static int notes_of(const DanProgress* p, int song) { return song < 0 ? p->total_notes : p->notes[song]; }

static int check(DanProgress* p, int song_ended, int course_ended) {
  int now = 0;
  for (int i = 0; i < p->course->exam_count; ++i) {
    const DanExam* exam = &p->course->exams[i];
    const int song = exam->per_song ? p->song : -1;
    DanBorder border;
    if (p->failed[i] || !dan_border(exam, song, &border)) continue;
    border = dan_resolve(exam, border, notes_of(p, song));
    const int value = dan_value(p, exam, song);
    p->failed[i] = exam->less ? value >= border.red : (exam->per_song ? song_ended : course_ended) && value < border.red;
    now += p->failed[i];
  }
  return now;
}

int dan_progress_update(DanProgress* p, const DanStats* song, int gauge) {
  p->current = *song;
  p->gauge = gauge;
  return check(p, 0, 0);
}

int dan_progress_end_song(DanProgress* p) {
  const int last = p->song >= p->course->song_count - 1, now = check(p, 1, last);
  p->ended = last;
  for (int i = 0; i < p->course->exam_count; ++i) p->ended |= p->failed[i];
  return now;
}

void dan_progress_next(DanProgress* p) {
  if (p->ended) return;
  p->finished[p->song++] = p->current;
  memset(&p->current, 0, sizeof p->current);
}

void dan_view(const DanProgress* p, int index, int live, DanView* out) {
  const DanExam* exam = &p->course->exams[index];
  const DanStats total = dan_total(p);
  const int left = std::max(0, p->total_notes - total.good - total.ok - total.bad);
  const int near_end = p->total_notes * 0.10 > left, just_before_end = p->total_notes * 0.05 > left;
  memset(out, 0, sizeof *out);
  out->failed = p->failed[index];
  const auto fill = [&](int song, int* counter, float* progress, DanBar* bar) {
    DanBorder b;
    if (!dan_border(exam, song, &b)) return 0;
    b = dan_resolve(exam, b, notes_of(p, song));
    const int value = dan_value(p, exam, song);
    out->red = b.red;
    out->gold = b.gold;
    float part = b.red > 0 ? (float)value / (float)b.red : 0;
    if (exam->less) part = 1 - part;
    *counter = std::max(0, exam->less ? b.red - value : value);
    *progress = std::max(0.0f, std::min(1.0f, part));
    *bar = dan_bar(exam, b, value, live && (song < 0 || song == p->song), near_end, just_before_end);
    return 1;
  };
  if (exam->per_song)
    for (int j = 0; j <= p->song; ++j) fill(j, &out->song_counter[j], &out->song_progress[j], &out->song_bar[j]);
  out->red = out->gold = 0;
  out->has_border = fill(exam->per_song ? p->song : -1, &out->counter, &out->progress, &out->bar);
}

int dan_verdict(const DanProgress* p) {
  const DanCourse* c = p->course;
  if (!c->exam_count || !p->ended || p->song != c->song_count - 1) return 0;
  int least = 2;
  for (int i = 0; i < c->exam_count; ++i) {
    const DanExam* exam = &c->exams[i];
    for (int j = exam->per_song ? 0 : -1; j < (exam->per_song ? c->song_count : 0); ++j) {
      DanBorder b;
      if (dan_border(exam, j, &b)) least = std::min(least, dan_tier(exam, dan_resolve(exam, b, notes_of(p, j)), dan_value(p, exam, j)));
    }
  }
  if (!least) return 0;
  const DanStats total = dan_total(p);
  return (least == 2 ? 4 : 1) + (total.bad > 0 || total.mines > 0 ? 0 : total.ok > 0 ? 1 : 2);
}

// ---------------------------------------------------------------- records (DanRecordStore)

DanBest dan_best(const char* path, const DanCourse* course) {
  DanBest best = {};
  for_attempts(path, course->key, [&](const Attempt& a) {
    ++best.attempts;
    best.verdict = std::max(best.verdict, a.verdict);
    best.score = std::max(best.score, a.score);
    best.arrival = std::max(best.arrival, a.arrival);
  });
  return best;
}

void dan_exam_bests(const char* path, const DanCourse* course, DanExamBests* out) {
  memset(out, 0, sizeof *out);
  for_attempts(path, course->key, [&](const Attempt& a) {
    DanStats total = {};
    for (const DanStats& s : a.songs) total = total + s;
    for (int i = 0; i < course->exam_count; ++i) {
      const DanExam& exam = course->exams[i];
      for (int k = 0; k < (exam.per_song ? course->song_count : 1); ++k) {
        if (exam.per_song && k >= (int)a.songs.size()) continue;
        const int value = counted(exam.type, exam.per_song ? a.songs[(size_t)k] : total, a.gauge);
        int* best = &out->value[i][k];
        *best = !out->has[i][k] ? value : exam.less ? std::min(*best, value) : std::max(*best, value);
        out->has[i][k] = 1;
      }
    }
  });
}

DanBest dan_save(const char* path, const DanProgress* p, int verdict, double gauge_points) {
  const DanBest before = dan_best(path, p->course);
  const DanStats total = dan_total(p);
  std::string songs;
  for (int i = 0; i <= p->song; ++i) {
    const DanStats& s = i < p->song ? p->finished[i] : p->current;
    char part[160];
    snprintf(part, sizeof part, "%s[%d,%d,%d,%d,%d,%d,%d,%d,%d]", i ? "," : "", s.good, s.ok, s.bad, s.rolls, s.score, s.max_combo, s.adlib_good, s.adlib_ok, s.mines);
    songs += part;
  }
  char head[256];
  snprintf(head, sizeof head, "{\"key\":\"%s\",\"verdict\":%d,\"score\":%d,\"combo\":%d,\"points\":%.3f,\"gauge\":%d,\"arrival\":%d,\"title\":", p->course->key, verdict,
           total.score, total.max_combo, gauge_points, p->gauge, p->song + 1);
  const std::string line = head + json_quote(p->course->title) + ",\"songs\":[" + songs + "]}\n";
  if (FILE* f = path && p->course->key[0] ? fopen(path, "ab") : nullptr) {
    fwrite(line.data(), 1, line.size(), f);
    fclose(f);
  }
  return before;
}

// ---------------------------------------------------------------- the select (DanSelectFlow)

void dan_select_start(DanSelect* f, int count, int selected) {
  memset(f, 0, sizeof *f);
  f->count = count;
  f->selected = count ? ((selected % count) + count) % count : 0;
  f->cursor = DAN_CHOICE_NO;
  f->moved_at = f->confirm_at = -1e12;
}

int dan_select_move(DanSelect* f, int delta, double now) {
  if (f->phase != DAN_BROWSING || f->count < 2 || !delta) return 0;
  f->selected = ((f->selected + delta) % f->count + f->count) % f->count;
  f->moved_at = now;
  f->last_move = delta < 0 ? -1 : 1;
  return 1;
}

int dan_select_open(DanSelect* f, double now) {
  if (f->phase != DAN_BROWSING) return 0;
  f->phase = DAN_CONFIRM;
  f->cursor = DAN_CHOICE_NO;
  f->confirm_at = now;
  return 1;
}

int dan_select_ready(const DanSelect* f, double now) { return f->phase == DAN_CONFIRM && now - f->confirm_at >= 500; }

int dan_select_choice(DanSelect* f, int delta, double now) {
  const int next = (int)f->cursor + (delta < 0 ? -1 : 1);
  if (!dan_select_ready(f, now) || next < DAN_CHOICE_OPTION || next > DAN_CHOICE_NO) return 0;
  f->cursor = (DanChoice)next;
  return 1;
}

int dan_select_decide(DanSelect* f, double now) {
  if (!dan_select_ready(f, now)) return -1;
  f->phase = f->cursor == DAN_CHOICE_OPTION ? DAN_OPTIONS : f->cursor == DAN_CHOICE_YES ? DAN_STARTED : DAN_BROWSING;
  return f->cursor;
}

int dan_select_back(DanSelect* f) {
  if (f->phase != DAN_CONFIRM && f->phase != DAN_BROWSING) return 0;
  f->phase = f->phase == DAN_CONFIRM ? DAN_BROWSING : DAN_LEFT;
  return 1;
}

// ---------------------------------------------------------------- the result (DanResultFlow)

static const double SLIDE_MS = 22 * DAN_FRAME_MS, TOTAL_SLIDE_MS = 94 * DAN_FRAME_MS, ROW_SLIDE_MS = 29 * DAN_FRAME_MS, WAIT_MS = 500;
static const double GAUGE_UNIT_MS = 3 * DAN_LUA_FRAME_MS, GAUGE_NUMBER_MS = 10 * DAN_FRAME_MS + 500;
static const double CONGRATS_MS = 899 * DAN_FRAME_MS + 180 * DAN_LUA_FRAME_MS;

void dan_result_start(DanResult* f, double now) {
  f->phase = DAN_RESULT_SONGS;
  f->started_at = f->changed_at = now;
  f->songs_shown_at = f->totals_at = f->celebrated_at = f->congrats_at = -1;
  f->skipped = 0;
  f->congratulates = f->congratulates && f->celebrates;
  f->totals_start = TOTAL_SLIDE_MS;
  double totals = f->digits * 500.0;
  if (f->gauge_row >= 0) totals = std::max(totals, f->gauge_value * GAUGE_UNIT_MS + GAUGE_NUMBER_MS);
  f->totals_end = f->totals_start + totals;
  double t = f->totals_end + 200;
  for (int i = 0; i < f->rows; ++i) {
    auto& row = f->row[i];
    if (i == f->gauge_row) {
      row.land = 0;
      row.fill = f->totals_start;
      row.fill_ms = f->gauge_value * GAUGE_UNIT_MS;
      row.number = f->totals_start + row.fill_ms + GAUGE_NUMBER_MS - 500;
      continue;
    }
    row.land = t;
    row.fill = t + ROW_SLIDE_MS;
    row.fill_ms = std::floor(std::min(1.0, std::max(0.0, f->travel[i])) * 100 + 0.5) * 2 * DAN_LUA_FRAME_MS;
    row.number = row.fill + row.fill_ms + 15 * DAN_FRAME_MS;
    t = row.number + 60 * DAN_LUA_FRAME_MS;
  }
  f->stamp_at = t + WAIT_MS;
  f->voice_at = f->stamp_at + DAN_STAMP_MS;
}

double dan_result_land(int song) { return (40 + 25 * song) * DAN_FRAME_MS; }

double dan_result_slide(double t) {
  const double at = 5.0 / 22;
  if (t <= 0) return 1600;
  if (t >= SLIDE_MS) return 0;
  const double p = t / SLIDE_MS;
  return p <= at ? 1600 + (35 - 1600) * (p / at) : 35 * (1 - (p - at) / (1 - at));
}

double dan_result_songs_time(const DanResult* f, double now) { return std::max(now - f->started_at, f->songs_shown_at); }
double dan_result_page_time(const DanResult* f, double now) { return f->totals_at < 0 ? -1 : now - f->totals_at; }

static void skip(DanResult* f, double on) {
  f->skipped = 1;
  f->totals_start = std::min(f->totals_start, on);
  f->totals_end = on;
  for (int i = 0; i < f->rows; ++i) {
    f->row[i].land = std::min(f->row[i].land, on);
    f->row[i].fill = std::min(f->row[i].fill, on);
    f->row[i].fill_ms = 0;
    f->row[i].number = on;
  }
  f->stamp_at = on + WAIT_MS;
  f->voice_at = f->stamp_at + DAN_STAMP_MS;
}

int dan_result_hit(DanResult* f, double now) {
  if (now - f->changed_at < 500) return 0;
  if (f->phase == DAN_RESULT_SONGS) {
    const double end = f->songs > 0 ? dan_result_land(f->songs - 1) + SLIDE_MS : 0;
    f->changed_at = now;
    if (now - f->started_at < end && f->songs_shown_at < 0) {
      f->songs_shown_at = end;
      return 1;
    }
    f->phase = DAN_RESULT_TOTALS;
    f->totals_at = now;
    return 1;
  }
  if (f->phase == DAN_RESULT_TOTALS) {
    const double on = now - f->totals_at;
    if (!f->skipped && on < f->stamp_at) {
      skip(f, on);
      f->changed_at = now;
      return 1;
    }
    if (on < f->stamp_at + WAIT_MS) return 0;
    f->changed_at = now;
    f->phase = f->celebrates ? DAN_RESULT_CELEBRATING : DAN_RESULT_LEFT;
    if (f->celebrates) f->celebrated_at = now;
    return 1;
  }
  if (f->phase == DAN_RESULT_CELEBRATING) {
    if (now - f->celebrated_at < 3500) return 0;
    f->changed_at = now;
    f->phase = f->congratulates ? DAN_RESULT_CONGRATS : DAN_RESULT_LEFT;
    if (f->congratulates) f->congrats_at = now;
    return 1;
  }
  return 0;
}

int dan_result_update(DanResult* f, double now) {
  if (f->phase != DAN_RESULT_CONGRATS || now - f->congrats_at < CONGRATS_MS) return 0;
  f->phase = DAN_RESULT_LEFT;
  return 1;
}

int dan_result_leave(DanResult* f) {
  if (f->phase == DAN_RESULT_LEFT) return 0;
  f->phase = DAN_RESULT_LEFT;
  return 1;
}

double dan_result_share(const DanResult* f, int row, double on) {
  if (f->skipped || f->row[row].fill_ms <= 0) return 1;
  return std::min(1.0, std::max(0.0, (on - f->row[row].fill) / f->row[row].fill_ms));
}

int dan_result_gauge(const DanResult* f, double on, int* landed) {
  *landed = f->skipped || on >= f->totals_start + f->gauge_value * GAUGE_UNIT_MS;
  return *landed ? f->gauge_value : (int)std::min((double)f->gauge_value, std::max(0.0, (on - f->totals_start) / GAUGE_UNIT_MS));
}

double dan_result_roll(const DanResult* f, double on) { return f->skipped || on >= f->totals_end ? -1 : on - f->totals_start; }

int dan_roll_digit(int digit, int place, double roll) {
  if (roll < 0) return digit;
  if (roll < place * 500.0) return -1;
  if (roll < (place + 1) * 500.0) return (int)fmod(std::floor(roll / 83.0 + place), 10);
  return digit;
}

double dan_travel(const DanExam* exam, const DanView* view, int songs) {
  const auto of = [&](double p) { return exam->less ? 1 - p : p; };
  if (!exam->per_song) return of(view->progress);
  double travel = 0;
  for (int i = 0; i < songs; ++i) travel = std::max(travel, of(view->song_progress[i]));
  return travel;
}

double dan_fill_progress(const DanExam* exam, double progress, double share) {
  return exam->less ? 1 - (1 - progress) * share : progress * share;
}

DanBar dan_fill_bar(double progress) {
  const int g = (int)std::floor(progress * 100);
  return g <= 0 ? DAN_BAR_EMPTY : g <= 49 ? DAN_BAR_UP_50 : g <= 99 ? DAN_BAR_UP_80 : DAN_BAR_UP_100;
}

void dan_best_pill(double f, float* y, float* alpha) {
  static const double KEYS[][3] = {{5, 24, 0},       {6, 7.45, 0.36},  {7, -5.4, 0.64},  {8, -14.6, 0.84}, {9, -20.1, 0.96}, {10, -21.95, 1},
                                   {11, -20.55, 1},  {12, -16.4, 1},   {13, -9.5, 1},    {14, 0, 1},       {18, 7, 1},       {19, 4.5, 1},
                                   {20, 2.5, 1},     {21, 1.1, 1},     {22, 0.3, 1},     {23, 0, 1},       {52, 0, 1}};
  *y = 0;
  *alpha = 1;
  for (size_t i = 0; i + 1 < sizeof KEYS / sizeof *KEYS; ++i) {
    if (f < KEYS[i][0] || f > KEYS[i + 1][0]) continue;
    const double u = (f - KEYS[i][0]) / (KEYS[i + 1][0] - KEYS[i][0]);
    *y = (float)(KEYS[i][1] + (KEYS[i + 1][1] - KEYS[i][1]) * u);
    *alpha = (float)(KEYS[i][2] + (KEYS[i + 1][2] - KEYS[i][2]) * u);
    return;
  }
}

int dan_rank_glyphs(int rank, int out[2]) {
  if (rank < 0 || rank > 24) return 0;
  out[0] = rank == 0 || rank == 11 ? 10 : rank <= 10 ? 10 - rank : rank <= 20 ? rank - 11 : rank - 8;
  out[1] = rank <= 10 ? 11 : rank <= 20 ? 12 : 17;
  return 1;
}

const char* dan_verdict_name(int verdict) {
  static const char* const NAMES[7] = {"不合格", "赤合格", "赤合格・フルコンボ", "赤合格・全良", "金合格", "金合格・フルコンボ", "金合格・全良"};  // lang: keep
  return NAMES[verdict >= 0 && verdict <= 6 ? verdict : 0];
}

}  // extern "C"
