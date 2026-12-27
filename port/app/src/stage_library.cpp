#include "stage_library.h"

#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#endif

#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>

#include "net.h"
#include "stage.h"
#include "threads_vita.h"

namespace stage {

namespace {

const char CATALOG_FILE[] = "catalog.json";

struct Stamp {
  long long time = 0, size = -1;
  bool operator==(const Stamp& o) const { return time == o.time && size == o.size; }
};

struct State {
  std::mutex mutex;
  std::string player, fetched;
  bool prepared = false;             // the player's folder
  std::shared_ptr<const Catalog> catalog, common;  // `common`: without what the player added
  std::string root;                  // the game's folder, when `catalog` was read
  Stamp player_stamp, fetched_stamp;
  std::set<std::pair<int, std::string>> carried;
} state;
typedef std::lock_guard<std::mutex> Lock;

// StageLibrary.ReadMe
const char READ_ME[] =
    "Play backdrops of your own.\n\n"
    "Files go in a folder per part, as <part>/<name>.otanim:\n"
    "  header   the band above the lane (<name>_2p is 2P's)\n"
    "  scene    the scene below the lane\n"
    "  clear    the scene past the clear line\n"
    "  dancers  <name>_0 to <name>_4, or one file <name> for a whole troupe\n"
    "  footer   the stand in front of the dancers\n"
    "  crowd    the crowd of a full gauge\n"
    "  renda    what a drumroll hit throws, 1920x1080 (the whole screen; hits start in the lower half)\n"
    "  chibi    the characters hits bring out\n\n"
    "A file with the name of one the game has is drawn in its place.\n\n"
    "To add sets and presets of your own, write a catalog.json here. The game adds it to its own;\n"
    "an entry with a name the game already has replaces the game's. Example:\n\n"
    "{\n"
    "  \"version\": 1,\n"
    "  \"presets\": {\n"
    "    \"MYSTAGE\": { \"header\": \"mine\", \"scene\": \"mine\", \"clear\": \"-\", \"dancers\": \"-\" }\n"
    "  },\n"
    "  \"sets\": {\n"
    "    \"header\": { \"mine\": { \"random\": false } },\n"
    "    \"scene\":  { \"mine\": { \"random\": false } }\n"
    "  }\n"
    "}\n\n"
    "A chart asks for a preset with SCENEPRESET:MYSTAGE, a folder with #SCENEPRESET:MYSTAGE in its box.def.\n"
    "In a preset, a part left out is drawn at random and \"-\" leaves it empty. A set is drawn at random for\n"
    "charts that name no preset unless it says \"random\": false.\n";

Stamp stamp_of(const std::string& path) {
  Stamp stamp;
  struct stat there;
  if (!path.empty() && stat(path.c_str(), &there) == 0) {
    stamp.time = static_cast<long long>(there.st_mtime);
    stamp.size = static_cast<long long>(there.st_size);
  }
  return stamp;
}

void say(const std::string& line) { net_log(("stage: " + line).c_str()); }

// A name comes from a catalog: it stays in its folder.
std::string file_in(const std::string& folder, Part part, const std::string& name) {
  if (folder.empty() || name.empty() || name.size() >= STAGE_NAME || name[0] == '.' || name.find_first_of("/\\:") != std::string::npos) return "";
  return folder + "/" + PART_NAMES[part] + "/" + name + ".otanim";
}

bool outside(const std::string& path, const char* whose, Catalog* out) {
  std::string text;
  if (!read_file(path, &text, 4u << 20)) {
    say(std::string("the ") + whose + " catalog cannot be read");
    return false;
  }
  try {
    *out = Catalog::read(text, [&](const std::string& warning) { say(path + ": " + warning); });
    return true;
  } catch (const Wrong& wrong) {
    say(std::string("the ") + whose + " catalog " + path + " is not used: " + wrong.what());
    return false;
  }
}

// StageLibrary.Prepare, with the lock held
void prepare_folder() {
  if (state.prepared || state.player.empty()) return;
  state.prepared = true;
  const std::string note = state.player + "/README.txt";
  if (file_size(note) >= 0 || !make_folders(state.player)) return;
  if (FILE* f = fopen(note.c_str(), "wb")) {
    fwrite(READ_ME, 1, sizeof READ_ME - 1, f);
    fclose(f);
  }
}

}  // namespace

long long file_size(const std::string& path) { return stamp_of(path).size; }

bool read_file(const std::string& path, std::string* out, size_t most) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  out->clear();
  char some[4096];
  size_t n;
  while (out->size() <= most && (n = fread(some, 1, sizeof some, f)) > 0) out->append(some, n);
  const bool good = !ferror(f) && out->size() <= most;
  fclose(f);
  return good;
}

bool make_folders(const std::string& path) {
  struct stat there;
  if (stat(path.c_str(), &there) == 0) return true;
  const auto cut = path.rfind('/');
  if (cut != std::string::npos && cut > 0 && path[cut - 1] != ':' && !make_folders(path.substr(0, cut))) return false;
  mkdir(path.c_str(), 0777);
  return stat(path.c_str(), &there) == 0;
}

bool replace_with(const std::string& next, const std::string& path) {
  if (rename(next.c_str(), path.c_str()) == 0) return true;
  remove(path.c_str());  // the console does not rename onto a file
  if (rename(next.c_str(), path.c_str()) == 0) return true;
  remove(next.c_str());
  return false;
}

void use_folders(const std::string& player, const std::string& fetched) {
  sync_make(state.mutex.native_handle(), nullptr);
  Lock lock(state.mutex);
  state.player = player;
  state.fetched = fetched;
  state.prepared = false;
  state.catalog = nullptr;
}

std::string fetched_folder() { return state.fetched; }
std::string player_file(Part part, const std::string& name) { return file_in(state.player, part, name); }
std::string fetched_file(Part part, const std::string& name) { return file_in(state.fetched, part, name); }

std::shared_ptr<const Catalog> catalog() {
  Lock lock(state.mutex);
  prepare_folder();
  const std::string mine = state.player.empty() ? "" : state.player + "/" + CATALOG_FILE;
  const std::string published = state.fetched.empty() ? "" : state.fetched + "/" + CATALOG_FILE;
  const Stamp player_stamp = stamp_of(mine), fetched_stamp = stamp_of(published);
  if (state.catalog && state.root == stage_root() && player_stamp == state.player_stamp && fetched_stamp == state.fetched_stamp) return state.catalog;
  state.root = stage_root();
  state.player_stamp = player_stamp;
  state.fetched_stamp = fetched_stamp;
  Catalog all;
  outside(state.root + "/" + CATALOG_FILE, "game's", &all);
  state.carried.clear();
  // The tutorial's are in upstream's own, and the console has no use for them.
  for (const auto& [part, set] : all.all())
    if (file_size(file_in(state.root, part, all.main_file(part, set))) >= 0) state.carried.emplace(part, set);
  Catalog other;
  if (fetched_stamp.size >= 0 && outside(published, "published", &other)) all = other;
  state.common = nullptr;
  if (player_stamp.size >= 0 && outside(mine, "player's", &other)) {
    state.common = std::make_shared<const Catalog>(all);
    all.merge(other);
  }
  state.catalog = std::make_shared<const Catalog>(std::move(all));
  if (!state.common) state.common = state.catalog;
  return state.catalog;
}

bool carries(Part part, const std::string& set) {
  catalog();
  Lock lock(state.mutex);
  return state.carried.count({part, set}) != 0;
}

bool has_outside(Part part, const std::string& name) { return file_size(player_file(part, name)) >= 0 || file_size(fetched_file(part, name)) >= 0; }

bool has(Part part, const std::string& set) { return carries(part, set) || has_outside(part, catalog()->main_file(part, set)); }

unsigned random_below(unsigned n) {
  unsigned value = 0;
  const std::string some = net_random(sizeof value);
  if (some.size() == sizeof value) memcpy(&value, some.data(), sizeof value);
  return value % n;
}

namespace {
// System.Random with a seed, as .NET has had it from the start and keeps it.
class SeededRandom {
 public:
  explicit SeededRandom(uint32_t seed) {
    const int32_t given = static_cast<int32_t>(seed);
    int32_t last = 161803398 - (given == INT32_MIN ? INT32_MAX : std::abs(given)), next = 1;
    all_[55] = last;
    for (int i = 1; i < 55; ++i) {
      const int at = 21 * i % 55;
      all_[at] = next;
      next = fitted(static_cast<int64_t>(last) - next);
      last = all_[at];
    }
    for (int round = 0; round < 4; ++round)
      for (int i = 1; i < 56; ++i) all_[i] = fitted(static_cast<int64_t>(all_[i]) - all_[1 + (i + 30) % 55]);
  }
  unsigned below(unsigned n) {
    if (++first_ == 56) first_ = 1;
    if (++second_ == 56) second_ = 1;
    int64_t one = static_cast<int64_t>(all_[first_]) - all_[second_];
    if (one == INT32_MAX) --one;
    all_[first_] = fitted(one);
    return static_cast<unsigned>(all_[first_] * (1.0 / INT32_MAX) * n);
  }

 private:
  static int32_t fitted(int64_t v) { return static_cast<int32_t>(v < 0 ? v + INT32_MAX : v); }
  int32_t all_[56] = {};
  int first_ = 0, second_ = 21;
};
}  // namespace

Catalog::Random draw_of(uint32_t seed) {
  if (!seed) return random_below;
  const auto random = std::make_shared<SeededRandom>(seed);
  return [random](unsigned n) { return random->below(n); };
}

std::shared_ptr<const Catalog> pool_of(uint32_t seed) {
  const auto all = catalog();
  Lock lock(state.mutex);
  return seed ? state.common : all;
}

Mode mode_of(int stage_mode) { return stage_mode == STAGE_DAN ? Mode::DAN : stage_mode == STAGE_PRACTICE ? Mode::PRACTICE : stage_mode == STAGE_DOUBLE ? Mode::DOUBLE : Mode::SINGLE; }

void plan_of(const Catalog& catalog, const Choice& choice, StagePlan* out) {
  memset(out, 0, sizeof *out);
  const auto name = [&](int part, const std::string& set) {
    if (set.size() < STAGE_NAME && set != "-") snprintf(out->sets[part], STAGE_NAME, "%s", set.c_str());
  };
  for (int part = 0; part < PARTS; ++part) name(part, choice.parts[part]);
  if (const Pack* pack = catalog.pack(choice.preset)) name(STAGE_CHIBI, pack->chibi);
  out->two = choice.two;
  out->clear_none = choice.parts[CLEAR] == "-";
  if (const Set* header = catalog.set(HEADER, choice.parts[HEADER])) out->sync_clear = header->sync_clear;
  if (const Set* renda = catalog.set(RENDA, choice.parts[RENDA]))
    for (const auto& [x, y] : renda->spread) {
      if (out->spreads == STAGE_SPREADS) break;
      out->spread[out->spreads][0] = x;
      out->spread[out->spreads++][1] = y;
    }
  if (const Set* troupe = catalog.set(DANCERS, choice.parts[DANCERS])) {
    out->members = troupe->movie ? 1 : troupe->members;
    out->dance = troupe->dance;
    for (int i = 0; i < STAGE_DANCERS_MOST; ++i) out->leave[i] = troupe->leave_at(i);
    out->lead_first = troupe->lead_first;
    out->movie = troupe->movie;
  }
}

void say_choice(const Catalog& catalog, const std::vector<std::string>& presets, int stage_mode, const Choice& choice, const StagePlan& plan) {
  static const char* const MODES[] = {"single", "dan", "practice", "double"};
  const Pack* pack = catalog.pack(choice.preset);
  const bool own = pack && ((stage_mode == STAGE_DAN && pack == catalog.pack("DAN")) || (stage_mode == STAGE_PRACTICE && pack == catalog.pack("PRACTICE")));
  std::string line = "backdrop" + (pack ? " " + choice.preset : "") + " (" + MODES[stage_mode] + ", ";
  line += own ? "the mode's" : !pack ? "drawn" : !presets.empty() && catalog.pack(presets[0]) == pack ? "the chart's" : "its folder's";
  if (!own) {
    line += "; asked";
    for (const auto& preset : presets) line += " " + (preset.empty() ? "-" : preset);
  }
  line += "):";
  for (const auto& set : plan.sets) line += *set ? std::string(" ") + set : " -";
  say(line);
}

}  // namespace stage

extern "C" {

void stage_library_start(const char* data_dir) {
  const std::string root = data_dir;
  stage::make_locks();
  stage::use_folders(root + "/Stage", root + "/Resources/Stage");
}

int stage_file(int part, const char* name, int place, char* path, size_t size) {
  const stage::Part at = static_cast<stage::Part>(part);
  for (; place < 3; ++place) {
    const std::string file = place == 0 ? stage::player_file(at, name) : place == 1 ? stage::fetched_file(at, name) : stage::file_in(stage_root(), at, name);
    if (file.empty() || file.size() >= size || stage::file_size(file) < 0) continue;
    memcpy(path, file.c_str(), file.size() + 1);
    return place;
  }
  return -1;
}

void stage_choose_here(const char* const* presets, int count, int mode, uint32_t seed, StagePlan* out) {
  const std::vector<std::string> asked(presets, presets + count);
  const auto catalog = stage::catalog();
  const auto choose = [&](const std::vector<std::string>& of) { return catalog->choose(of, stage::mode_of(mode), stage::draw_of(seed), stage::has, stage::pool_of(seed).get()); };
  // StageLibrary.ChooseHere: a preset whose files are not all here would leave parts of the screen empty.
  stage::Choice choice;
  bool here = false;
  for (size_t i = 0; i < asked.size() && !here; ++i) {
    if (!catalog->asked({asked[i]}, stage::mode_of(mode))) continue;
    choice = choose({asked[i]});
    here = true;
    for (const auto& [part, name] : catalog->files(choice)) {
      const std::string set = part == stage::CHIBI ? catalog->pack(choice.preset)->chibi : choice.parts[part];
      here = here && (name != catalog->main_file(part, set) || stage::has(part, set));
    }
  }
  if (!here) choice = choose({});
  stage::plan_of(*catalog, choice, out);
  stage::say_choice(*catalog, asked, mode, choice, *out);
}

}  // extern "C"
