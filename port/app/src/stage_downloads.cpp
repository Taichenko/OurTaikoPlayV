#include "stage_downloads.h"

#include <pthread.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

#include "json.h"
#include "net.h"
#include "pictures.h"
#include "stage_pack.h"
#include "threads_vita.h"

namespace stage {

namespace {

const char CATALOG[] = "stage/bundle/2/catalog.json", FILES[] = "stage/otanim/";
constexpr int INDEX_VERSION = 1, PARALLEL = 4;

struct Entry {
  std::string name, file, sha256;
  long long size = 0;
  long long kept = 0;  // the bytes it has here, packed
};
typedef std::map<std::string, Entry> Index;

struct State {
  std::mutex mutex;
  bool read = false, known = false;
  Index published, here;
  std::atomic<long long> received{0}, expected{0};
} state;
typedef std::lock_guard<std::mutex> Lock;

void say(const std::string& line) { net_log(("stage: " + line).c_str()); }

// Distribution.ValidPath
bool valid_path(const std::string& path) {
  if (path.empty() || path.size() > 1024 || path[0] == '/') return false;
  for (unsigned char c : path)
    if (c <= ' ' || c == 0x7f || strchr("?#\\%:", c)) return false;
  for (size_t at = 0; at <= path.size();) {
    const size_t end = std::min(path.find('/', at), path.size());
    const std::string part = path.substr(at, end - at);
    if (part.empty() || part == "." || part == "..") return false;
    at = end + 1;
  }
  return true;
}

// StageDownloads.Read: false for one with an entry that cannot be used.
bool read_index(const std::string& text, bool published, Index* out) {
  Json root;
  if (!json_parse(text, &root) || root["files"].type != Json::ARRAY || root["version"].number < 1 || root["version"].number > INDEX_VERSION) return false;
  for (const Json& v : root["files"].items) {
    Entry e;
    e.name = v["name"].text;
    e.file = v["file"].text;
    e.sha256 = v["sha256"].text;
    e.size = static_cast<long long>(v["size"].number);
    e.kept = static_cast<long long>(v["kept"].number);
    const bool named = valid_path(e.name) && std::count(e.name.begin(), e.name.end(), '/') == 1;
    const bool hash = e.sha256.size() == 64 && e.sha256.find_first_not_of("0123456789abcdef") == std::string::npos;
    if (!named || !hash || e.size <= 0 || e.size > (64LL << 20) || (published && !valid_path(FILES + e.file))) return false;
    (*out)[e.name] = std::move(e);
  }
  return true;
}

std::string here_file() { return fetched_folder() + "/files.json"; }

bool write_whole(const std::string& path, const std::string& text) {
  const std::string next = path + ".part";
  FILE* f = fopen(next.c_str(), "wb");
  if (!f) return false;
  const bool written = fwrite(text.data(), 1, text.size(), f) == text.size();
  if ((fclose(f) == 0) & written) return replace_with(next, path);
  remove(next.c_str());
  return false;
}

// With the lock held.
Index& here() {
  if (state.known) return state.here;
  state.known = true;
  state.here.clear();
  std::string text;
  if (file_size(here_file()) >= 0 && (!read_file(here_file(), &text, 4u << 20) || !read_index(text, false, &state.here))) {
    say("the record of the fetched backdrops cannot be read, so they are fetched again");
    state.here.clear();
  }
  return state.here;
}

void remember(const Entry& entry) {
  Lock lock(state.mutex);
  Index& known = here();
  known[entry.name] = entry;
  std::string text = "{\"version\":1,\"files\":[";
  bool first = true;
  for (const auto& [name, e] : known) {
    text += (first ? "\n{\"name\":" : ",\n{\"name\":") + json_quote(name) + ",\"file\":" + json_quote(e.file) + ",\"size\":" + std::to_string(e.size) + ",\"sha256\":\"" +
            e.sha256 + "\",\"kept\":" + std::to_string(e.kept) + "}";
    first = false;
  }
  if (!write_whole(here_file(), text + "\n]}\n")) say("could not record a fetched backdrop");
}

std::string hex(const std::string& bytes) {
  std::string out;
  for (unsigned char c : bytes) {
    char two[3];
    snprintf(two, sizeof two, "%02x", c);
    out += two;
  }
  return out;
}

// Distribution.FetchAsync: from the root in use, then from the canonical one. `begin` makes a request's sink.
template <typename Try>
bool from_either(NetClient& net, const std::atomic<bool>& cancel, const std::string& path, Try attempt) {
  const std::string root = online_distribution_root(net, cancel);
  if (cancel) return false;
  if (attempt(root + path)) return true;
  return root != ONLINE_DISTRIBUTION && !cancel && attempt(ONLINE_DISTRIBUTION + path);
}

bool fetch_text(NetClient& net, const std::atomic<bool>& cancel, const std::string& path, std::string* out) {
  return from_either(net, cancel, path, [&](const std::string& url) {
    NetRequest request;
    request.url = url;
    request.timeout_sec = 30;
    NetReply reply = net.send(request, cancel);
    if (reply.status != 200) return false;
    *out = std::move(reply.body);
    return true;
  });
}

int write_on(void* file, const void* data, size_t n) { return fwrite(data, 1, n, static_cast<FILE*>(file)) == n; }

struct Wanted {
  Part part;
  std::string name;
  bool optional = false;
  Entry entry;
  bool done = false;
};

// One file: checked as it comes for its size and hash, and packed.
bool fetch(NetClient& net, const std::atomic<bool>& cancel, Wanted* w) {
  const std::string path = fetched_file(w->part, w->name), next = path + ".part";
  if (path.empty() || !make_folders(path.substr(0, path.rfind('/')))) return false;
  return from_either(net, cancel, FILES + w->entry.file, [&](const std::string& url) {
    FILE* file = fopen(next.c_str(), "wb");
    if (!file) return false;
    setvbuf(file, nullptr, _IOFBF, 65536);
    StagePacker* packer = stage_packer_new(write_on, file);
    NetHash hash;
    long long got = 0;
    NetRequest request;
    request.url = url;
    request.timeout_sec = 120;
    request.sink = [&](const char* data, size_t n) {
      if (!packer || got + static_cast<long long>(n) > w->entry.size) return false;
      got += static_cast<long long>(n);
      state.received += static_cast<long long>(n);
      hash.add(data, n);
      return stage_packer_feed(packer, data, n) != 0;
    };
    const NetReply reply = net.send(request, cancel);
    bool good = reply.status == 200 && got == w->entry.size && hex(hash.digest()) == w->entry.sha256 && packer && stage_packer_end(packer);
    stage_packer_free(packer);
    good = (fclose(file) == 0) & good;
    if (good && !cancel) {
      w->entry.kept = file_size(next);
      if (w->entry.kept > 0 && replace_with(next, path)) {
        remember(w->entry);
        return true;
      }
    }
    remove(next.c_str());
    state.received -= got;  // counted again from nothing when the canonical root is tried
    return false;
  });
}

struct Lanes {
  std::vector<Wanted> wanted;
  std::atomic<size_t> next{0};
  const std::atomic<bool>* cancel = nullptr;
};

void* lane_main(void* user) {
  Lanes& lanes = *static_cast<Lanes*>(user);
  thread_be(PRIORITY_COVERS, CORE_HELPERS);
  NetClient net;
  for (size_t i; (i = lanes.next++) < lanes.wanted.size() && !*lanes.cancel;) {
    Wanted& w = lanes.wanted[i];
    w.done = fetch(net, *lanes.cancel, &w);
    if (!w.done && !*lanes.cancel) say("the backdrop file " + w.entry.name + " could not be downloaded");
  }
  return nullptr;
}

bool start_thread(pthread_t* thread, void* (*run)(void*), void* user) {
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);  // TLS wants more than the default
  const bool started = pthread_create(thread, &attr, run, user) == 0;
  pthread_attr_destroy(&attr);
  return started;
}

// StageDownloads.EnsureAsync: every file of the choice is here to draw, the ones that were not, or are of an older
// version, downloaded now. False when one the choice cannot do without cannot be had.
bool ensure(const Catalog& catalog, const Choice& choice, const std::atomic<bool>& cancel) {
  Lanes lanes;
  lanes.cancel = &cancel;
  const Pack* pack = catalog.pack(choice.preset);
  for (const auto& [part, name] : catalog.files(choice)) {
    const std::string set = part == CHIBI ? pack->chibi : choice.parts[part];
    if (carries(part, set)) continue;
    const bool optional = name != catalog.main_file(part, set);
    Wanted w{part, name, optional, {}};
    bool listed = false, current = false;
    {
      Lock lock(state.mutex);
      const auto found = state.published.find(std::string(PART_NAMES[part]) + "/" + name);
      if ((listed = found != state.published.end())) {
        w.entry = found->second;
        const auto had = here().find(w.entry.name);
        if (had != here().end() && had->second.sha256 == w.entry.sha256) current = (w.entry.kept = had->second.kept) > 0;
      }
    }
    if (!listed) {  // not published, or that is not known: what is here is what there is
      if (has_outside(part, name) || optional) continue;
      return false;
    }
    if (current && file_size(fetched_file(part, name)) == w.entry.kept) continue;
    lanes.wanted.push_back(std::move(w));
  }
  if (lanes.wanted.empty()) return true;
  long long total = 0;
  for (const Wanted& w : lanes.wanted) total += w.entry.size;
  state.received = 0;
  state.expected = total;
  pthread_t threads[PARALLEL];
  int running = 0;
  while (running < PARALLEL && running < static_cast<int>(lanes.wanted.size()) && start_thread(&threads[running], lane_main, &lanes)) ++running;
  while (running) pthread_join(threads[--running], nullptr);
  state.received = state.expected = 0;
  for (const Wanted& w : lanes.wanted)
    if (!w.done && !w.optional && !has_outside(w.part, w.name)) return false;  // an older copy still draws
  return true;
}

}  // namespace

void make_locks() { sync_make(state.mutex.native_handle(), nullptr); }

bool has_index() {
  Lock lock(state.mutex);
  return state.read;
}

void forget() {
  Lock lock(state.mutex);
  state.read = state.known = false;
  state.published.clear();
  state.here.clear();
}

void refresh(NetClient& net, const std::atomic<bool>& cancel) {
  if (has_index() || fetched_folder().empty()) return;
  std::string catalog, index;
  Index files;
  if (!fetch_text(net, cancel, CATALOG, &catalog) || !fetch_text(net, cancel, std::string(FILES) + "index.json", &index)) {
    if (!cancel) say("the published backdrops could not be read");
    return;
  }
  // Both or neither: a catalog whose files cannot be found names sets nobody can draw.
  try {
    Catalog::read(catalog);
  } catch (const Wrong& wrong) {
    return say(std::string("the published catalog is not used: ") + wrong.what());
  }
  if (!read_index(index, true, &files)) return say("the backdrops' index cannot be used");
  // Written only when it is another: its time says whether it is read again.
  const std::string kept = fetched_folder() + "/catalog.json";
  std::string had;
  if ((!read_file(kept, &had, 4u << 20) || had != catalog) && (!make_folders(fetched_folder()) || !write_whole(kept, catalog)))
    return say("the published catalog could not be kept");
  Lock lock(state.mutex);
  state.published = std::move(files);
  state.read = true;
}

Choice resolve(const std::vector<std::string>& presets, Mode mode, const std::function<Catalog::Random()>& draw, const std::atomic<bool>& cancel, const Catalog* pool) {
  const auto all = catalog();
  std::vector<std::string> asked = presets;
  for (;;) {
    const Choice choice = all->choose(asked, mode, draw(), {}, pool);
    if (ensure(*all, choice, cancel)) return choice;
    // A pack the play asked for is dropped and the next one tried; the mode's own, or a draw, has nothing after it.
    const Pack* pack = all->asked(asked, mode);
    if (!pack || all->pack(choice.preset) != pack) break;
    say("the backdrop " + pack->preset + " cannot be had; trying what comes after it");
    while (all->pack(asked.front()) != pack) asked.erase(asked.begin());
    asked.erase(asked.begin());
  }
  return all->choose({}, mode, draw(), has, pool);
}

// ---------------------------------------------------------------- for the game's thread

namespace {

struct Chooser {
  pthread_t thread;
  bool busy = false, running = false;
  std::atomic<bool> cancel{false}, done{false};
  StageAsk ask;
  StagePlan plan;
} chooser;

void* choose_main(void*) {
  thread_be(PRIORITY_PICTURES, CORE_HELPERS);
  const std::vector<std::string> presets(chooser.ask.presets, chooser.ask.presets + chooser.ask.count);
  const uint32_t seed = chooser.ask.seed;
  const Choice choice = resolve(presets, mode_of(chooser.ask.mode), [seed] { return draw_of(seed); }, chooser.cancel, pool_of(seed).get());
  plan_of(*catalog(), choice, &chooser.plan);
  std::string line = "backdrop" + (choice.preset.empty() ? "" : " " + choice.preset) + ":";
  for (const auto& set : chooser.plan.sets) line += *set ? std::string(" ") + set : " -";
  say(line);
  chooser.done = true;
  return nullptr;
}

void join() {
  if (chooser.running) pthread_join(chooser.thread, nullptr);
  chooser.running = false;
}

}  // namespace

}  // namespace stage

extern "C" {

using stage::chooser;

void stage_choose_begin(const StageAsk* ask) {
  stage_choose_stop();
  chooser.ask = *ask;
  chooser.cancel = chooser.done = false;
  chooser.busy = true;
  chooser.running = !pictures_are_at_once() && stage::start_thread(&chooser.thread, stage::choose_main, nullptr);
  if (!chooser.running) {
    if (!pictures_are_at_once()) chooser.cancel = true;  // here only what is there already
    stage::choose_main(nullptr);
  }
}

int stage_choosing(void) { return chooser.busy; }

int stage_choose_done(StagePlan* out) {
  if (!chooser.busy || !chooser.done) return 0;
  stage::join();
  chooser.busy = false;
  *out = chooser.plan;
  return 1;
}

void stage_choose_give_up(void) { chooser.cancel = true; }

void stage_choose_progress(long long* received, long long* expected) {
  *expected = stage::state.expected;
  *received = std::min<long long>(*expected, std::max<long long>(0, stage::state.received));
}

void stage_choose_stop(void) {
  chooser.cancel = true;
  stage::join();
  chooser.busy = false;
}

}  // extern "C"
