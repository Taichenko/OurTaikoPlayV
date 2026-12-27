// The backdrops the game does not carry (stage_downloads.cpp), from a site that lives in this file, by what upstream's
// StageDownloadsTests expects; and how a fetched file is packed (stage_pack.c).
//   stage_downloads_test <empty folder> <stage dir>
#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../src/net.h"
#include "../src/otanim.h"
#include "../src/stage.h"
#include "../src/stage_downloads.h"
#include "../src/stage_pack.h"

using namespace stage;

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static std::string root, game, fetched;

// ---------------------------------------------------------------- the site

static std::mutex site;
static std::string header, scene, newer, index_text, catalog_text;
static std::atomic<int> served{0}, hold_ms{0}, mirror_asked{0};
static std::atomic<bool> down{false}, corrupt{false}, mirrored{false};
static std::string said;

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char* line) {
  std::lock_guard<std::mutex> lock(site);
  said += std::string(line) + "\n";
}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() { (void)handle_; }

static std::string sha(const std::string& data) {
  NetHash hash;
  hash.add(data.data(), data.size());
  std::string out;
  for (unsigned char c : hash.digest()) { char two[3]; snprintf(two, sizeof two, "%02x", c); out += two; }
  return out;
}

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  NetReply out;
  if (r.url.find("/distribution/source") != std::string::npos) {
    if (!mirrored) return out;
    out.status = 200;
    out.body = "{\"baseUrl\":\"https://mirror.example/\",\"mirror\":true}";
    return out;
  }
  if (r.url.compare(0, 23, "https://mirror.example/") == 0) {  // it has nothing
    ++mirror_asked;
    out.status = 404;
    return out;
  }
  const std::string base = "https://distrib.ourtaiko.org/stage/";
  if (down || cancel || r.url.compare(0, base.size(), base) != 0) return out;
  const std::string path = r.url.substr(base.size());
  std::string body;
  out.status = 200;
  {
    std::lock_guard<std::mutex> lock(site);
    if (path == "bundle/2/catalog.json") body = catalog_text;
    else if (path == "otanim/index.json") body = index_text;
    else if (path.compare(0, 18, "otanim/header/far.") == 0) ++served, body = corrupt ? "\1\2\3" : path.find(sha(header).substr(0, 16)) != std::string::npos ? header : newer;
    else if (path.compare(0, 17, "otanim/scene/far.") == 0) ++served, body = scene;
    else out.status = 404;
  }
  if (out.status != 200 || !r.sink) {
    if (out.status == 200) out.body = body;
    return out;
  }
  for (size_t at = 0; at < body.size(); at += 1000) {
    for (int waited = 0; waited < hold_ms && !cancel; ++waited) usleep(1000);
    if (cancel || !r.sink(body.data() + at, std::min<size_t>(1000, body.size() - at))) return NetReply();
  }
  return out;
}

static std::string index_of(const std::string& header_bytes) {
  const auto entry = [](const std::string& name, const std::string& bytes) {
    return "{\"name\":\"" + name + "\",\"file\":\"" + name + "." + sha(bytes).substr(0, 16) + ".otanim\",\"size\":" + std::to_string(bytes.size()) + ",\"sha256\":\"" + sha(bytes) + "\"}";
  };
  return "{\"version\":1,\"files\":[" + entry("header/far", header_bytes) + "," + entry("scene/far", scene) + "]}";
}

// ---------------------------------------------------------------- what is here

static std::string file_text(const std::string& path) {
  std::string text;
  CHECK(read_file(path, &text, 64u << 20));
  return text;
}
static std::string clips_of(const char* path) {
  std::string clips;
  Otanim* a = otanim_open_all(path, OTANIM_HALVED, 1);
  for (int i = 0; i < otanim_clip_count(a); ++i) clips += std::string(otanim_clip_name(a, i)) + " ";
  otanim_free(a);
  return clips;
}
static std::string clips(Part part, const char* name) {
  char path[600];
  return stage_file(part, name, 0, path, sizeof path) >= 0 ? clips_of(path) : "";
}
static void relaunch() {
  stage_library_start(root.c_str());
  forget();
}
static void refresh_now() {
  NetClient net;
  std::atomic<bool> cancel{false};
  refresh(net, cancel);
}
static Choice ask(const std::vector<std::string>& presets) {
  std::atomic<bool> cancel{false};
  return resolve(presets, Mode::SINGLE, [] { return Catalog::Random([](unsigned) { return 0u; }); }, cancel);
}

static void downloads() {
  // ThePublishedCatalogIsKeptForALaunchOffline
  CHECK(!catalog()->pack("FAR"));
  refresh_now();
  CHECK(has_index() && file_size(fetched + "/catalog.json") > 0);
  CHECK(catalog()->packs.size() == 3 && catalog()->packs[0].preset == "FAR" && catalog()->packs[1].preset == "GONE");
  relaunch();
  down = true;
  refresh_now();
  CHECK(!has_index() && catalog()->pack("FAR"));
  Choice choice = ask({"FAR"});
  CHECK(choice.preset.empty() && choice.parts[HEADER] == "common_0" && !served);
  down = false;

  // APresetsFilesAreDownloadedOnceAndANewerVersionAgain; a mirror that has not got them is passed over
  refresh_now();
  CHECK(!has(HEADER, "far"));
  choice = ask({"FAR"});
  CHECK(choice.preset == "FAR" && choice.parts[HEADER] == "far" && choice.parts[SCENE] == "far" && served == 2);
  long long received = 1, expected = 1;
  stage_choose_progress(&received, &expected);
  CHECK(!received && !expected);
  CHECK(has(HEADER, "far") && clips(HEADER, "far") == clips_of((game + "/header/practice.otanim").c_str()));
  CHECK(file_size(fetched + "/header/far.otanim.part") < 0);
  ask({"FAR"});
  relaunch();
  refresh_now();
  ask({"FAR"});
  CHECK(served == 2);
  relaunch();
  down = true;
  refresh_now();
  CHECK(ask({"FAR"}).preset == "FAR" && served == 2);
  down = false;
  index_text = index_of(newer);
  relaunch();
  refresh_now();
  ask({"FAR"});
  CHECK(served == 3 && clips(HEADER, "far") == clips_of((game + "/header/dojo.otanim").c_str()));
  // One that was cut short on the card is not what files.json says: fetched again.
  CHECK(truncate((fetched + "/header/far.otanim").c_str(), 100) == 0);
  ask({"FAR"});
  CHECK(served == 4 && clips(HEADER, "far") == clips_of((game + "/header/dojo.otanim").c_str()));

  // ABackdropThatCannotBeHadIsPassedOver
  CHECK(ask({"GONE", "nothing", "FAR"}).preset == "FAR");
  choice = ask({"GONE"});
  CHECK(choice.preset.empty() && choice.parts[HEADER] == "common_0" && choice.parts[SCENE] == "common_0");
  const auto nothing_here = [] {
    remove((fetched + "/header/far.otanim").c_str());
    remove((fetched + "/scene/far.otanim").c_str());
    remove((fetched + "/files.json").c_str());
    relaunch();
    refresh_now();
  };
  nothing_here();
  corrupt = true;
  choice = ask({"FAR"});
  CHECK(choice.preset.empty() && choice.parts[HEADER] == "common_0" && file_size(fetched + "/header/far.otanim") < 0 && file_size(fetched + "/header/far.otanim.part") < 0);
  corrupt = false;
  // A card that takes nothing more.
  nothing_here();
  CHECK(chmod((fetched + "/header").c_str(), 0500) == 0 && chmod((fetched + "/scene").c_str(), 0500) == 0);
  if (geteuid() != 0) CHECK(ask({"FAR"}).preset.empty());
  chmod((fetched + "/header").c_str(), 0700);
  chmod((fetched + "/scene").c_str(), 0700);
  // Broken records are of no use, and none of harm.
  FILE* f = fopen((fetched + "/files.json").c_str(), "wb");
  fputs("{\"version\":1,\"files\":[{\"name\":\"../x/y\"}]}", f);
  fclose(f);
  relaunch();
  refresh_now();
  CHECK(ask({"FAR"}).preset == "FAR");
  mirrored = false;
  CHECK(mirror_asked > 0);
}

static void on_a_thread() {
  remove((fetched + "/header/far.otanim").c_str());
  StageAsk wanted = {};
  snprintf(wanted.presets[0], sizeof wanted.presets[0], "FAR");
  wanted.count = 1;
  wanted.mode = STAGE_SINGLE;
  StagePlan plan;
  long long received, expected, most = 0;
  hold_ms = 1;
  stage_choose_begin(&wanted);
  while (!stage_choose_done(&plan)) {
    stage_choose_progress(&received, &expected);
    CHECK(received >= 0 && received <= expected);
    if (expected > most) most = expected;
    usleep(500);
  }
  CHECK(!strcmp(plan.sets[STAGE_HEADER], "far") && most == (long long)newer.size() && !stage_choosing());
  // The log says by which rule it is this one.
  const auto told = [&](int mode, const char* own, const char* folder) {
    StageAsk ask = {};
    snprintf(ask.presets[0], sizeof ask.presets[0], "%s", own);
    snprintf(ask.presets[1], sizeof ask.presets[1], "%s", folder);
    ask.count = *folder ? 2 : 1;
    ask.mode = mode;
    { std::lock_guard<std::mutex> lock(site); said.clear(); }
    stage_choose_begin(&ask);
    while (!stage_choose_done(&plan)) usleep(500);
    std::lock_guard<std::mutex> lock(site);
    return said;
  };
  CHECK(told(STAGE_SINGLE, "far", "GONE").find("stage: backdrop FAR (single, the chart's; asked far GONE): far far") == 0);
  CHECK(told(STAGE_SINGLE, "", "FAR").find("stage: backdrop FAR (single, its folder's; asked - FAR): far far") == 0);
  CHECK(told(STAGE_SINGLE, "nothing", "").find("stage: backdrop (single, drawn; asked nothing): common_0 common_0") == 0);
  CHECK(told(STAGE_SINGLE, "GONE", "FAR").find("stage: backdrop FAR (single, its folder's; asked GONE FAR): far far") != std::string::npos);
  CHECK(told(STAGE_PRACTICE, "FAR", "").find("stage: backdrop PRACTICE (practice, the mode's): common_0") == 0);
  // Chosen out of what is here, without the network: a preset that is not here gives way too (StageLibrary.ChooseHere).
  const char* const asked[] = {"GONE", "FAR"};
  stage_choose_here(asked, 2, STAGE_SINGLE, 0, &plan);
  CHECK(!strcmp(plan.sets[STAGE_HEADER], "far") && !strcmp(plan.sets[STAGE_SCENE], "far"));
  stage_choose_here(asked, 1, STAGE_SINGLE, 0, &plan);
  CHECK(!strcmp(plan.sets[STAGE_HEADER], "common_0") && !strcmp(plan.sets[STAGE_SCENE], "common_0"));
  // Given up, it is made out of what is here, at once.
  remove((fetched + "/header/far.otanim").c_str());
  hold_ms = 10000;
  stage_choose_begin(&wanted);
  usleep(20000);
  CHECK(!stage_choose_done(&plan));
  stage_choose_give_up();
  int waited = 0;
  while (!stage_choose_done(&plan) && waited++ < 2000) usleep(1000);
  CHECK(waited < 500 && !strcmp(plan.sets[STAGE_HEADER], "common_0") && plan.sync_clear == 0 && plan.members == 0);
  stage_choose_begin(&wanted);
  usleep(5000);
  stage_choose_stop();
  CHECK(!stage_choosing());
  hold_ms = 0;
}

// ---------------------------------------------------------------- packing

static int append(void* to, const void* data, size_t n) {
  static_cast<std::string*>(to)->append(static_cast<const char*>(data), n);
  return 1;
}
static bool packed(const std::string& raw, size_t step, std::string* out) {
  StagePacker* p = stage_packer_new(append, out);
  bool good = true;
  for (size_t at = 0; at < raw.size() && good; at += step) good = stage_packer_feed(p, raw.data() + at, std::min(step, raw.size() - at));
  good = stage_packer_end(p) && good;
  stage_packer_free(p);
  return good;
}

static std::string kept(const std::string& bytes) {
  const std::string path = root + "/one.otanim";
  FILE* f = fopen(path.c_str(), "wb");
  fwrite(bytes.data(), 1, bytes.size(), f);
  fclose(f);
  return path;
}

static void packing() {
  for (const char* name : {"/header/dojo.otanim", "/scene/common_0.otanim", "/crowd/common_0.otanim"}) {
    const std::string raw = file_text(game + name);
    std::string whole, pieces;
    CHECK(packed(raw, raw.size(), &whole) && packed(raw, 7, &pieces) && whole == pieces);
    // The same whether it is packed or read as a player's own.
    const uint32_t as_raw = otanim_picture_bytes(kept(raw).c_str(), OTANIM_WHOLE);
    CHECK(as_raw > 0 && as_raw == otanim_picture_bytes(kept(whole).c_str(), OTANIM_HALVED));
    CHECK(clips_of(kept(whole).c_str()) == clips_of((game + name).c_str()));
    // Cut short or damaged it is refused, or read; it never does harm.
    unsigned seed = 1;
    for (int i = 0; i < 60; ++i) {
      std::string bad = raw, out;
      if (i % 3 == 0) bad.resize(raw.size() * static_cast<size_t>(i) / 60);
      else for (int k = 0; k < 4; ++k) bad[(seed = seed * 1103515245u + 12345u) / 3u % (i % 3 == 1 ? 600 : bad.size())] = static_cast<char>(seed >> 16);
      if (i % 3 == 0) CHECK(!packed(bad, 4096, &out));
      else packed(bad, 4096, &out);
      otanim_free(otanim_open_all(kept(bad).c_str(), OTANIM_WHOLE, 1));
      out = whole;
      if (i % 3 == 0) out.resize(out.size() * static_cast<size_t>(i) / 60);
      else for (int k = 0; k < 4; ++k) out[(seed = seed * 1103515245u + 12345u) / 3u % (i % 3 == 1 ? 600 : out.size())] = static_cast<char>(seed >> 16);
      otanim_free(otanim_open_all(kept(out).c_str(), OTANIM_HALVED, 0.8f));
      otanim_picture_bytes(kept(out).c_str(), OTANIM_HALVED);
    }
  }
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  root = argv[1];
  game = argv[2];
  fetched = root + "/Resources/Stage";
  // Published as the header and the scene of the set "far"; the dojo's header is a newer "far". "GONE" has a header
  // that is published nowhere.
  header = file_text(game + "/header/practice.otanim");
  scene = file_text(game + "/scene/practice.otanim");
  newer = file_text(game + "/header/dojo.otanim");
  index_text = index_of(header);
  catalog_text =
      "{\"version\": 1, \"presets\": {"
      "\"FAR\": {\"header\": \"far\", \"scene\": \"far\", \"clear\": \"-\", \"dancers\": \"-\", \"footer\": \"-\", \"crowd\": \"-\", \"renda\": \"-\"},"
      "\"GONE\": {\"header\": \"gone\", \"scene\": \"far\", \"clear\": \"-\", \"dancers\": \"-\", \"footer\": \"-\", \"crowd\": \"-\", \"renda\": \"-\"},"
      "\"PRACTICE\": {\"header\": \"common_0\", \"scene\": \"common_0\"}},"
      "\"sets\": {\"header\": {\"common_0\": {}, \"far\": {\"random\": false}, \"gone\": {\"random\": false}}, \"scene\": {\"common_0\": {}, \"far\": {\"random\": false}}}}";
  stage_set_root(argv[2]);
  stage_library_start(argv[1]);
  mirrored = true;
  downloads();
  on_a_thread();
  packing();
  printf("%d checks, %d failed\n", checks, failures);
  if (failures) printf("%s", said.c_str());
  return failures != 0;
}
