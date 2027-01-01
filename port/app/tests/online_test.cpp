// The online side (online.cpp) and the screens that use it, against a site that lives in this file.
//   online_test <empty folder>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../src/curtain.h"
#include "../src/dan.h"
#include "../src/don_looks.h"
#include "../src/game.h"
#include "../src/json.h"
#include "../src/login.h"
#include "../src/net.h"
#include "../src/online.h"
#include "../src/version.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

// The console's steady_clock is its wall clock. So is this one, which a test may set.
static std::atomic<long long> clock_moved_sec{0};
std::chrono::steady_clock::time_point std::chrono::steady_clock::now() noexcept {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return time_point(std::chrono::duration_cast<duration>(std::chrono::seconds(t.tv_sec + clock_moved_sec) + std::chrono::nanoseconds(t.tv_nsec)));
}

// ---------------------------------------------------------------- the site

static std::mutex site_mutex;
static std::map<std::string, std::string> pages, files;
static std::vector<std::string> asked;  // "METHOD url [token] body"
static std::atomic<bool> down{false}, expired{false};
static std::atomic<int> grant_status{200}, hold_ms{0}, break_files{0}, score_status{200}, dan_status{200};
static std::atomic<bool> dan_silent{true};
static std::vector<std::string> dan_keys;
static std::atomic<bool> stars_hang{false};
static std::atomic<int> lines_begun{0};  // how often a line was being asked which files are the player's
static std::string sent_key, begun;  // the last: the url now being asked for
static std::vector<std::string> sent_keys;
static const std::string ACCOUNT(64, 'a'), SESSION(64, 'b'), SECRET(64, '5'), DEVICE = "https://sso.ourtaiko.org/api/v1/game/account/device";
// A sign-in by phone that does not go as usual.
static std::function<void(int n, NetReply* out)> phone;  // what the n-th poll of a code is told, from 1
static std::function<std::string()> grant;               // what who asks for a code is told
static std::atomic<bool> polls_hang{false}, plates_hang{false}, scores_hang{false};  // and stars_hang: until they are given up
static std::atomic<int> hanging{0};
static int codes;                                                 // how many were asked for
static std::vector<std::chrono::steady_clock::time_point> polled;  // when the last of them was given, and each poll of it
static std::string logged;

bool net_start(const std::string&) { return true; }
void net_stop() {}
void net_log(const char* line) {
  std::lock_guard<std::mutex> lock(site_mutex);
  logged += std::string(line) + "\n";
}
NetClient::NetClient() : handle_(nullptr) {}
NetClient::~NetClient() { (void)handle_; }

static bool starts(const std::string& s, const std::string& with) { return s.compare(0, with.size(), with) == 0; }

// The n-th code, and the secret it is asked about with.
static std::string code_of(int n) { return std::string("ABCD234") + (char)('A' + n % 8); }
static std::string secret_of(int n) { return std::string(63, '5') + (char)('0' + n % 10); }
static std::string a_grant(const std::string& secret, const std::string& code, const std::string& expires, const std::string& interval) {
  return "{\"deviceCode\":\"" + secret + "\",\"userCode\":\"" + code + "\",\"expiresIn\":" + expires + ",\"interval\":" + interval + "}";
}

NetReply NetClient::send(const NetRequest& r, const std::atomic<bool>& cancel) {
  if (cancel) return NetReply();
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    begun = r.url;
  }
  lines_begun += r.url.find("/distribution/source") != std::string::npos;
  const auto given_up = [&] { return cancel && !(r.keep_on && r.keep_on(0)); };
  for (int waited = 0; waited < hold_ms && !given_up(); ++waited) usleep(1000);
  for (const auto& site : {std::pair<std::atomic<bool>&, const char*>{stars_hang, "https://api.github.com/"}, {polls_hang, "/account/device/token"},
                           {plates_hang, "/nameplate/"}, {scores_hang, "parts=scores"}, {scores_hang, "?by=id"}}) {
    if (!site.first || r.url.find(site.second) == std::string::npos) continue;
    ++hanging;
    while (site.first && !given_up()) usleep(1000);
    --hanging;
  }
  std::lock_guard<std::mutex> lock(site_mutex);
  asked.push_back(r.method + " " + r.url + (r.bearer.empty() ? "" : " " + r.bearer.substr(0, 1)) + (r.body.empty() ? "" : " " + r.body));
  NetReply out;
  if (down || given_up()) return out;
  const std::string user = "\"user\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"username\":\"tester\",\"nickname\":\"太鼓 \\\"T\\\"\",\"avatarUrl\":\"https://distrib.ourtaiko.org/sso/avatars/t.webp\"}";
  out.status = 200;
  if (r.url == DEVICE) {
    out.status = grant_status;
    out.body = grant_status == 200 ? "{\"deviceCode\":\"" + SECRET + "\",\"userCode\":\"ABCD2345\",\"expiresIn\":300,\"interval\":1}" : "{}";
  } else if (r.url == DEVICE + "/token") {  // the player agrees at once
    out.body = "{\"token\":\"" + ACCOUNT + "\"," + user + "}";
  } else if (r.url == "https://net.ourtaiko.org/api/v2/game/settings") {
    if (expired || r.bearer != SESSION) out.status = 401, out.body = "{}";
    else out.body = "{\"settings\":{\"scoreTableCourses\":\"ura\",\"scoreTableScope\":\"later\",\"timingDisplay\":\"ok\",\"judgeCounter\":false,"
                    "\"playOptions\":{\"speed\":15,\"doron\":true,\"abekobe\":false,\"random\":\"kimagure\",\"neiro\":3}}}";
  } else if (r.url == "https://sso.ourtaiko.org/api/v1/game/tokens") {
    if (expired || r.bearer != ACCOUNT) out.status = 401, out.body = "{}";
    else out.body = "{\"accessToken\":\"" + SESSION + "\"," + user + "}";
  } else if (r.url == "https://net.ourtaiko.org/api/v2/sources/fanmade/game/scores") {
    sent_keys.push_back(sent_key = r.key);
    if (r.bearer != SESSION) out.status = 401, out.body = "{}";
    else if (score_status != 200) out.status = score_status, out.body = "{}";
    else out.body = "{\"id\":\"s9\",\"songId\":\"" + std::string(32, '1') + "\",\"course\":\"Oni\",\"side\":\"p1\",\"score\":777770,\"good\":3,\"ok\":1,\"bad\":0,"
                    "\"drumroll\":0,\"max_combo\":4,\"ClearStatus\":2,\"scoreRank\":4,\"isLatest\":true}";
  } else if (r.url == "https://net.ourtaiko.org/api/v2/sources/fanmade/game/dan-results") {
    dan_keys.push_back(r.key);
    if (r.bearer != SESSION) out.status = 401, out.body = "{}";
    else if (dan_status != 200) out.status = dan_status, out.body = "{}";
    else out.body = "{\"scores\":[{\"id\":\"s10\",\"songId\":\"" + std::string(32, '1') + "\",\"course\":\"Oni\",\"side\":\"p1\",\"score\":888880,\"ClearStatus\":3,\"isLatest\":true},null],"
                    + (dan_silent ? "\"profile\":null,\"profileError\":\"timeout\"}" : "\"profile\":{\"granted\":{\"dan\":12}},\"profileError\":null}");
  } else if (r.url == "https://net.ourtaiko.org/api/v2/game/sources?parts=scores,playlists") {
    if (expired || r.bearer != SESSION) out.status = 401, out.body = "{}";
    else out.body = pages[r.url];
  } else if (starts(r.url, "https://net.ourtaiko.org/api/v2/sources/fanmade/game/charts/")) {
    if (expired || r.bearer != SESSION) out.status = 401, out.body = "{}";
    else out.body = "{\"myVote\":0}";
  } else if (pages.count(r.url)) {
    out.body = pages[r.url];
  } else if (files.count(r.url)) {
    out.body = files[r.url];
    if (break_files) --break_files, out.body[0] ^= 1;
  } else {
    out.status = 404;
    out.body = "{}";
  }
  if (r.url == DEVICE) {
    ++codes;
    polled.assign(1, std::chrono::steady_clock::now());
    if (grant) out.body = grant();
  } else if (r.url == DEVICE + "/token") {
    polled.push_back(std::chrono::steady_clock::now());
    if (phone) phone((int)polled.size() - 1, &out);
  }
  if (r.sink && out.status == 200) {
    for (size_t at = 0; at < out.body.size(); at += 1000)
      if (!r.sink(out.body.data() + at, std::min<size_t>(1000, out.body.size() - at))) return NetReply();
    out.body.clear();
  }
  return out;
}

static int times_asked(const std::string& start) {
  std::lock_guard<std::mutex> lock(site_mutex);
  int n = 0;
  for (const std::string& line : asked) n += starts(line, start);
  return n;
}

static std::string sha(const std::string& data) {
  NetHash h;
  h.add(data.data(), data.size());
  std::string out;
  char two[3];
  for (unsigned char c : h.digest()) { snprintf(two, sizeof two, "%02x", c); out += two; }
  return out;
}

static std::string gzip(const std::string& data) {
  z_stream z = {};
  deflateInit2(&z, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY);
  std::string out(deflateBound(&z, data.size()) + 32, 0);
  z.next_in = (Bytef*)data.data();
  z.avail_in = (uInt)data.size();
  z.next_out = (Bytef*)&out[0];
  z.avail_out = (uInt)out.size();
  deflate(&z, Z_FINISH);
  out.resize(z.total_out);
  deflateEnd(&z);
  return out;
}

static int files_in(const std::string& folder, const std::string& end = "") {
  int n = 0;
  if (DIR* dir = opendir(folder.c_str())) {
    while (const dirent* e = readdir(dir)) {
      const std::string name = e->d_name;
      n += name[0] != '.' && name.size() >= end.size() && name.compare(name.size() - end.size(), end.size(), end) == 0 && (!end.empty() || name.find(".rejected") == std::string::npos);
    }
    closedir(dir);
  }
  return n;
}

static const std::string SITE = "https://net.ourtaiko.org", CATALOG = SITE + "/api/v2/game/sources?parts=catalog,dans";

static std::string resource(const char* extension, const std::string& data, const char* type) {
  const std::string path = "fanmade/" + sha(data) + extension;
  std::lock_guard<std::mutex> lock(site_mutex);
  files["https://mirror.example/" + path] = data;
  return "{\"path\":\"" + path + "\",\"sha256\":\"" + sha(data) + "\",\"size\":" + std::to_string(data.size()) + ",\"contentType\":\"" + type + "\"}";
}

// Another answer while the site is asked.
static void put_page(const std::string& url, const std::string& data) {
  std::lock_guard<std::mutex> lock(site_mutex);
  pages[url] = data;
}

static void put_file(const std::string& url, const std::string& data) {
  std::lock_guard<std::mutex> lock(site_mutex);
  files[url] = data;
}

static std::string chart(const std::string& id, const char* title, const char* category, const std::string& audio, const char* type = "audio/ogg") {
  const std::string tja = std::string("TITLE:") + title + "\nBPM:240\nWAVE:x.ogg\nOFFSET:-9\nCOURSE:Oni\nLEVEL:7\n#START P1\n1010,\n2020,\n#END\n#START P2\n3,\n#END\n"
                          "COURSE:Easy\nLEVEL:2\n#START\n1,\n#END\n";
  const std::string json = "{\"id\":\"" + id + "\",\"numberId\":4321,\"nijiiroId\":null,\"title\":\"" + title + "\",\"subtitle\":\"--Sub\",\"maker\":\"Maker\\u00e9\","
      "\"titleTranslations\":{\"origin\":\"" + title + "\",\"zh\":\"中文 " + title + "\",\"ja\":\"\\ud83e\\udd41\"},\"subtitleTranslations\":{},"
      "\"bpm\":240,\"offset\":-1.5,\"demoStart\":3,\"audioHash\":\"" + sha(audio) + "\",\"categoryIds\":[\"" + category + "\",\"pop\"],\"difficulties\":["
      "{\"id\":2,\"chartHash\":\"v2:" + std::string(64, 'f') + "\",\"course\":\"Oni\",\"side\":\"p2\",\"level\":9,\"maker\":\"\",\"branching\":false},"
      "{\"id\":1,\"chartHash\":\"v2:" + std::string(64, 'e') + "\",\"course\":\"Oni\",\"side\":\"p1\",\"level\":7,\"maker\":\"\",\"branching\":false},"
      "{\"id\":4,\"course\":\"Dan\",\"side\":\"single\",\"level\":7,\"maker\":\"\",\"branching\":false},"
      "{\"id\":3,\"course\":\"Easy\",\"side\":\"single\",\"level\":2,\"maker\":\"Other\",\"branching\":true}]}";
  const std::string at = SITE + "/api/v2/sources/fanmade/charts/" + id;
  pages[at + "?by=id"] = json;
  pages[at + "/resources"] = "{\"chartId\":\"" + id + "\",\"resources\":{\"tja\":" + resource(".tja", tja, "text/plain") + ",\"audio\":" +
                             resource(".ogg", audio, type) + ",\"preview\":" + resource("p.ogg", audio + "excerpt", "audio/ogg") +
                             (*title == 'O' ? ",\"cover\":" + resource(".webp", audio + "cover", "image/webp") : "") + "}}";
  return json;
}

// A nameplate set of three states, whose files say their names.
static std::string plate_file(const char* id) {
  files["https://mirror.example/nameplate/items/" + sha(id) + ".otanim"] = id;
  return std::string("\"") + id + "\":\"" + sha(id) + "\"";
}
static void build_plates() {
  std::string all;
  for (const char* id : {"composition/plates", "composition/badges", "composition/dan-clear", "composition/dan-full", "band/lumen-title-wood",
                         "band/gold", "effect/gold", "icon/star"}) all += (all.empty() ? "" : ",") + plate_file(id);
  pages["https://net.ourtaiko.org/api/v2/nameplate/set"] =
      "{\"version\":1,\"files\":{" + all + "},\"layout\":{\"states\":{\"1p_coin\":[{\"role\":\"base\",\"clip\":\"1p_coin/3\"},{\"role\":\"plate_player_no\"},"
      "{\"role\":\"text_name\",\"x\":226,\"y\":53,\"width\":190,\"size\":30,\"rgba\":[1,1,1,1],\"stroke\":3},{\"role\":\"blank_instance\"}],"
      "\"1p_shougou_dani\":[{\"role\":\"base\",\"clip\":\"x\"},{\"role\":\"title_instance\"},{\"role\":\"dani\"}]}}}";
  pages["https://net.ourtaiko.org/api/v2/title/items"] =
      "{\"presets\":[{\"name\":\"wood\",\"kind\":\"player\",\"layers\":{\"band\":\"band/lumen-title-wood\",\"effect\":null,\"icon\":null}},"
      "{\"name\":\"gold\",\"kind\":\"player\",\"layers\":{\"band\":\"band/gold\",\"effect\":\"effect/gold\",\"icon\":\"icon/star\",\"effectOverflow\":false}}]}";
  pages["https://net.ourtaiko.org/api/v2/users/0123456789abcdef0123456789abcdef/nameplate"] =
      "{\"title\":{\"name\":\"Title\",\"nameTranslations\":{\"zh-Hans\":\"称号\",\"en\":\"An Honour\"},\"style\":\"gold\"},\"dan\":{\"index\":11,\"verdict\":5,\"gold\":false}}";
  files["https://mirror.example/sso/avatars/t.webp"] = "a picture";
  files["https://mirror.example/covers/mine.webp"] = "mine's cover";
}

static const std::string FIRST(32, '1'), SECOND(32, '2'), THIRD(32, '3');

// What the account keeps on Fanmade: one with a chart twice and one nobody has, and one with nothing here.
static const std::string OWN = "{\"id\":\"mine\",\"title\":\"Mine\",\"titleTranslations\":{\"en\":\"My Own\"},\"genre\":\"VOCALOID\",\"kind\":\"owned\",\"songListCoverPath\":\"covers/mine.webp\",\"songListCoverSize\":12,\"songListCoverSha256\":\"" + sha("mine's cover") + "\",\"chartIds\":[\"" +
    std::string(SECOND) + "\",\"gone\",\"" + SECOND + "\",\"" + FIRST + "\"]},{\"id\":\"bare\",\"title\":\"Bare\",\"titleTranslations\":{},\"genre\":\"GAME\",\"chartIds\":[\"gone\"]}";

static std::vector<std::string> keys_of_dans() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return dan_keys;
}

static std::string dan(const char* id, bool official) {
  return std::string("{\"format\":1,\"id\":\"") + id + "\",\"title\":{\"zh\":\"段 \\\"" + id + "\\\"\"},\"official\":" + (official ? "true" : "false") +
         ",\"songs\":[{\"chart\":{\"id\":\"" + FIRST + "\",\"course\":\"Oni\"}}],\"exams\":[{\"type\":\"gauge\",\"range\":\"more\",\"value\":[80,100]}],\"rewards\":{\"dan\":12}}";
}

static std::string catalog_text;  // pages[CATALOG], as it is before gzip

// The Don the account chose, as DonDownloadsTests has it: costume 77 in three colours, from the mirror.
static const std::string DON = SITE + "/api/v2/users/0123456789abcdef0123456789abcdef/don", COSTUME(30000, 'G'), LOOK =
    "{\"costume\":true,\"cos\":77,\"head\":0,\"body\":0,\"puchi\":0,\"colors\":[\"#112233\",\"#445566\",\"#778899\"]}";
static std::string don_answer(const char* where, const std::string& hash) {
  return "{\"look\":" + LOOK + ",\"files\":[{\"kind\":\"cos\",\"id\":77,\"" + where + "\":\"3dchara/cos/77.glb\",\"size\":30000,\"sha256\":\"" + hash + "\"}]}";
}
static void put_don(bool there) {
  if (there) pages[DON] = don_answer("3dCharaPath", sha(COSTUME));
  else pages.erase(DON);
  files["https://mirror.example/3dchara/cos/77.glb"] = COSTUME;
}

static void build_site() {
  std::string charts = chart(FIRST, "One", "vocaloid", "audio one") + "," + chart(SECOND, "Two", "none", "audio two", "audio/mpeg") + "," +
                       chart(THIRD, "Three", "pop", "audio three", "audio/flac");
  const std::string lists = "\"categories\":[{\"id\":\"pop\",\"title\":\"Pop\",\"titleTranslations\":{\"zh\":\"流行\",\"ja\":\"ポップ\",\"en\":\" \"},\"genre\":\"J-POP\",\"scenePreset\":\"MIKU\"},"
      "{\"id\":\"vocaloid\",\"title\":\"Vocaloid\",\"titleTranslations\":{},\"genre\":\"VOCALOID\"},{\"id\":\"empty\",\"title\":\"Empty\",\"titleTranslations\":{},\"genre\":\"GAME\"}]";
  catalog_text = "{\"sources\":[{\"id\":\"fanmade\",\"name\":\"Fanmade\",\"catalog\":{" + lists + ",\"charts\":[" + charts +
                        "],\"playlists\":[{\"id\":\"hot\",\"title\":\"Hot\",\"scenePreset\":\"TOHO\",\"titleTranslations\":{},\"genre\":\"GAME\",\"songListCoverPath\":\"../hot.webp\",\"songListCoverSize\":3,\"songListCoverSha256\":\"" + sha("hot") + "\",\"chartIds\":[\"" + THIRD + "\",\"gone\",\"" +
                        FIRST + "\"]}],\"genreFrame\":10,\"danVersion\":1,\"future\":{\"a\":[1,2.5e3,null,true]}},\"dans\":{\"dans\":[" + dan("course1", true) + "],\"danVersion\":1}}]}";
  pages[CATALOG] = gzip(catalog_text);
  pages[SITE + "/api/v2/sources/fanmade/game/dans/AB12CD"] = dan("course2", false);
  const std::string score = "{\"id\":\"s\",\"songId\":\"" + FIRST + "\",\"course\":\"Oni\",\"side\":\"p1\",\"good\":2,\"ok\":1,\"bad\":1,\"drumroll\":5,\"max_combo\":2,";
  pages[SITE + "/api/v2/game/sources?parts=scores,playlists"] = gzip("{\"sources\":[{\"scores\":{\"scores\":[" + score + "\"score\":900000,\"ClearStatus\":3,\"scoreRank\":6,\"isLatest\":false}," +
      score + "\"score\":500000,\"ClearStatus\":1,\"scoreRank\":2}," + score + "\"score\":400000,\"ClearStatus\":1}]},\"playlists\":{\"playlists\":[" + OWN + "]},\"id\":\"fanmade\"},{\"id\":\"official\",\"playlists\":null,\"scores\":{\"scores\":[]}}]}");
  put_don(true);
  pages[SITE + "/api/v2/distribution/source"] = "{\"baseUrl\":\"https://mirror.example/\"}";
}

// ---------------------------------------------------------------- helpers

template <class F>
static bool wait_until(F done, int ms = 5000) {
  for (int i = 0; i < ms; ++i) {
    if (done()) return true;
    usleep(1000);
  }
  return false;
}
static int login_state(OnlineLogin* out = nullptr) {
  OnlineLogin l;
  online_login_state(&l);
  if (out) *out = l;
  return l.state;
}

// With the account that is kept here, or else a new one by the phone, which takes a second.
static void sign_in(int ms) {
  OnlineAccount kept;
  if (online_accounts(&kept, 1)) {
    online_use_account(kept.id);
  } else {
    online_authorize();
    CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_AUTHORIZED; }, ms));
    online_sign_in(1);
  }
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_DONE; }, ms));
}

// Asks for the lists as the settings do. At the end the thread that reads them rests, also after its first
// attempt of a run: whether the site answers can change without that attempt seeing half of it.
static bool lists_asked() {
  OnlineTask task;
  return online_begin_task(ONLINE_TASK_LIST) && wait_until([&] { online_task(&task); return !task.running; });
}
// The worker takes this question only once it is through with what it was at, like the plays it sends.
static bool worker_through(const OtpvSongEntry* song) {
  online_ask_vote(song);
  return wait_until([] { return online_my_vote() == 0; });
}

static OtpvGame game;
static std::string typed;
static int action(void*, OtpvActionType act, const char* text, double, OtpvSongEntry*, int, int, int, int) {
  if (act == OTPV_ACT_TYPE_KEYWORD) typed = std::string("asked:") + text;
  return 0;
}
static void press(uint32_t button, int frames = 1) {
  for (int i = 0; i < frames; ++i) {
    game.voice_playing = 0;
    game_update(&game, 1.f / 60, 0, 0, i ? 0 : button);
  }
}
static void settle() {
  for (int i = 0; i < 400 && (i < 5 || game.cover || game.entry_selected_at >= 0) && (i < 5 || game.cover || game.screen == OTPV_SCREEN_ENTRY); ++i) press(0);
}

// The card takes its time over the accounts: a pipe nobody reads yet stands in for it. Who asks every frame, as the
// game's thread does, does not wait for that.
static void slow_card(const std::string& dir, const OnlineAccount& who) {
  const std::string kept = dir + "/online/account.dat", next = kept + ".tmp";
  for (int guest = 1; guest >= 0; --guest) {
    CHECK(wait_until([&] { return access(kept.c_str(), F_OK) == 0 && access(next.c_str(), F_OK) != 0; }));  // what was written before
    CHECK(mkfifo(next.c_str(), 0600) == 0);
    const auto from = std::chrono::steady_clock::now();
    long long longest = 0;
    if (guest) online_use_guest();
    else online_use_account(who.id);
    CHECK(wait_until([&] {
      const auto asked_at = std::chrono::steady_clock::now();
      OnlineSettings settings;
      int version = -1;
      online_settings(&settings, &version);
      online_bests_version();
      longest = std::max(longest, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - asked_at).count());
      return (guest ? online_last_was_guest() : login_state() == ONLINE_LOGIN_DONE) && std::chrono::steady_clock::now() - from > std::chrono::milliseconds(300);
    }, 20000));
    CHECK(longest < 250);
    std::string got;  // the card is done
    if (FILE* f = fopen(next.c_str(), "rb")) {
      char data[4096];
      for (size_t n; (n = fread(data, 1, sizeof data, f)) > 0;) got.append(data, n);
      fclose(f);
    }
    CHECK(got.size() > 48);
    CHECK(wait_until([&] { return access(next.c_str(), F_OK) != 0; }));
    remove(kept.c_str());  // the pipe
    FILE* f = fopen(kept.c_str(), "wb");
    CHECK(f && fwrite(got.data(), 1, got.size(), f) == got.size() && !fclose(f));
  }
}

// Lists long enough to be still being made while the player signs in and out, changes the line or the language, gives
// up or leaves the game. Whoever plays in the end has their own lists and nobody else's.
static void lists_race(const std::string& dir, const std::string& seed) {
  mkdir(dir.c_str(), 0777);
  std::string text = catalog_text, more;
  for (int i = 0; i < 1200; ++i) {
    char id[33];
    snprintf(id, sizeof id, "%032x", 0x1000 + i);
    more += std::string("{\"id\":\"") + id + "\",\"title\":\"Song\",\"titleTranslations\":{\"zh\":\"歌\"},\"categoryIds\":[\"pop\"],\"difficulties\":["
            "{\"id\":1,\"course\":\"Oni\",\"side\":\"p1\",\"level\":7},{\"id\":2,\"course\":\"Easy\",\"side\":\"single\",\"level\":2}]},";
  }
  text.insert(text.find("\"charts\":[") + 10, more);
  for (const std::string& page : {CATALOG, "https://otnet.sakura-bot.cn" + CATALOG.substr(SITE.size())}) put_page(page, gzip(text));
  const int songs = 1203;
  expired = down = false;
  hold_ms = 0;
  grant_status = 200;

  // Takes what is there as the game does; the folders it has, 0 for nothing new.
  OnlineLibrary* mine = nullptr;
  int front = 3;
  const auto take = [&]() -> int {
    OnlineLibrary* now = online_take_library();
    if (!now) return 0;
    online_free_library(mine);
    mine = now;
    CHECK(now->song_count == songs && (now->front == 0 || now->front == 3 || now->front == OTPV_MAX_LOCAL_SONGS));
    memset(now->songs - now->front, 0x5a, (size_t)now->front * sizeof *now->songs);  // these places are the taker's
    CHECK(now->index.songs == songs && now->index.count >= songs * 2);
    return now->folder_count;
  };
  const auto show = [&] {
    if (mine && !online_bests(mine->songs, mine->song_count, &mine->index)) songlib_show_scores(mine->songs, mine->song_count, &mine->index);
  };
  const auto in = [&] { sign_in(20000); };

  online_set_line(ONLINE_LINE_ORIGIN);
  online_leave_front(front);
  CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret"));
  in();
  OnlineAccount who;
  CHECK(online_current(&who));
  slow_card(dir, who);
  srand(43);
  for (int i = 0; i < 160; ++i) {
    switch (rand() % 8) {
      case 0: online_use_guest(); break;
      case 1: case 2: online_use_account(who.id); break;
      case 3: online_login_cancel(); break;
      case 4: online_begin_task(ONLINE_TASK_LIST); break;
      case 5: online_forget_task(); break;
      case 6: online_set_line(rand() % 2 ? ONLINE_LINE_ORIGIN : ONLINE_LINE_AUTOMATIC); break;
      case 7: lang_set((Lang)(rand() % 3)); online_language_changed(); online_leave_front(front = rand() % 2 ? 0 : 3); break;
    }
    usleep((useconds_t)(rand() % 6000));
    take();
    show();
  }
  lang_set(LANG_ZH);
  online_set_line(ONLINE_LINE_ORIGIN);
  // what is there once all is quiet
  const auto last = [&] {
    CHECK(wait_until([] { return online_begin_task(ONLINE_TASK_LIST) != 0; }, 20000));
    OnlineTask task;
    CHECK(wait_until([&] { online_task(&task); return !task.running; }, 20000));
    int folders = 0;
    for (int i = 0; i < 300; ++i) {
      if (const int got = take()) folders = got;
      usleep(1000);
    }
    show();
    return folders;
  };
  const auto best = [&] {
    for (int i = 0; mine && i < mine->song_count; ++i)
      if (!strcmp(mine->songs[i].online_id, FIRST.c_str())) return mine->songs[i].courses[1].best_score;
    return -1;
  };
  if (!online_current(&who)) in();
  CHECK(wait_until([] { return online_has_bests() != 0; }, 20000));
  CHECK(last() == 5 && mine->lang == LANG_ZH && mine->front == front && best() == 500000);
  online_use_guest();
  CHECK(last() == 4 && best() == 0);

  // the game is left while they are made: soon, and with nothing left behind
  for (int i = 0; i < 12; ++i) {
    online_begin_task(ONLINE_TASK_LIST);
    if (i % 2) online_use_account(who.id);
    usleep((useconds_t)(rand() % 12000));
    const auto from = std::chrono::steady_clock::now();
    online_stop();
    CHECK(std::chrono::steady_clock::now() - from < std::chrono::seconds(10));
    CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret"));
  }
  online_free_library(mine);
  online_stop();
}

// Other players' pictures: one after the other, never waited for, and a song's files go before them.
static void portraits(const OtpvSongEntry& song) {
  const std::string A = "https://pics.test/a.webp", B = "https://pics.test/b.png", NONE = "https://pics.test/none";
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    files[A] = "picture a", files[B] = "picture b";
  }
  char path[600] = "";
  const auto all = [&](const std::string& url, int want) { return wait_until([&] { return online_picture(url.c_str(), path, sizeof path) == want; }); };
  CHECK(online_picture("", path, sizeof path) == -1);
  hold_ms = 300;
  const auto from = std::chrono::steady_clock::now();
  CHECK(!online_picture(A.c_str(), path, sizeof path) && !online_picture(B.c_str(), path, sizeof path) && !online_picture(A.c_str(), path, sizeof path));
  CHECK(std::chrono::steady_clock::now() - from < std::chrono::milliseconds(100));
  usleep(50000);
  // a song is chosen meanwhile: what is on its way is broken off, and comes after it
  OnlinePrepare p;

  online_preview(&song);
  hold_ms = 0;
  CHECK(all(A, 1) && !access(path, R_OK));
  const std::string first = path;
  CHECK(all(B, 1) && first != path && times_asked("GET " + B) == 1);
  CHECK(all(NONE, -1) && all("http://pics.test/a.webp", -1));
  const int asked = times_asked("GET " + NONE);
  for (int i = 0; i < 20; ++i) CHECK(online_picture(NONE.c_str(), path, sizeof path) == -1);
  usleep(50000);
  CHECK(times_asked("GET " + NONE) == asked && !times_asked("GET http://pics.test"));  // for good, until the game starts again
  // a song that is about to be played breaks them all off; who still wants one asks again
  const std::string late = "https://pics.test/late";
  put_file(late, "picture c");
  hold_ms = 300;
  CHECK(!online_picture(late.c_str(), path, sizeof path));
  usleep(20000);
  online_prepare(&song);
  hold_ms = 0;
  CHECK(wait_until([&] { online_prepare_state(&p); return p.state != 0; }) && all(late, 1));
}

// ---------------------------------------------------------------- the phone

static void phone_says(std::function<void(int, NetReply*)> answers) {
  std::lock_guard<std::mutex> lock(site_mutex);
  phone = std::move(answers);
}
static void grants(std::function<std::string()> answers) {
  std::lock_guard<std::mutex> lock(site_mutex);
  grant = std::move(answers);
}
static void lasts(const char* expires, const char* interval) {
  grants([=] { return a_grant(secret_of(codes), code_of(codes), expires, interval); });
}
static void not_yet(NetReply* out) { out->status = 202, out->body = "{\"pending\":true}"; }
static int polls() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return (int)polled.size() - 1;
}
// Whether the n-th poll came so many seconds after the one before it, or after the code.
static bool came_after(int n, double seconds) {
  std::lock_guard<std::mutex> lock(site_mutex);
  if ((int)polled.size() <= n) return false;
  const double took = std::chrono::duration<double>(polled[n] - polled[n - 1]).count();
  const bool right = took > seconds - 0.01 && took < seconds + 1.8;  // the computer has other tests to run
  if (!right) printf("poll %d came after %.2f s, not %.2f\n", n, took, seconds);
  return right;
}
static bool reaches(int state, int ms = 5000) { return wait_until([&] { return login_state() == state; }, ms); }
static bool says(const std::string& text) {
  OnlineLogin l;
  login_state(&l);
  if (l.message != text) printf("it says \"%s\", not \"%s\"\n", l.message, text.c_str());
  return l.message == text;
}
static bool no_code(const OnlineLogin& l) { return !l.page[0] && !l.user_code[0]; }
static int ended_sign_ins() { return times_asked("POST https://sso.ourtaiko.org/api/v1/game/account/logout a"); }

// The player takes a while, and the console goes on with what else there is.
static void phone_agrees(const std::string&) {
  OnlineLibrary* lib = nullptr;
  CHECK(wait_until([&] { return (lib = online_take_library()) != nullptr; }));
  if (!lib) return;
  OnlineLogin l;
  phone_says([](int n, NetReply* out) { if (n < 3) not_yet(out); });
  int n = 0;
  for (const auto& page : {std::pair<Lang, const char*>{LANG_EN, "&lang=en"}, {LANG_JA, "&lang=ja"}, {LANG_ZH, "&lang=zh-Hans"}}) {
    lang_set(page.first);
    hold_ms = 60000;
    online_authorize();  // each instead of the one before it
    CHECK(login_state(&l) == ONLINE_LOGIN_ASKING && no_code(l));
    hold_ms = 0;
    CHECK(reaches(ONLINE_LOGIN_CODE));
    login_state(&l);
    CHECK(l.user_code == code_of(++n) && l.page == "https://sso.ourtaiko.org/game/authorize/?code=" + code_of(n) + page.second && !l.message[0]);
  }
  const auto tells = [&](const OnlineLogin& login) {
    const std::string bytes((const char*)&login, sizeof login);
    return bytes.find(std::string(63, '5')) != std::string::npos || bytes.find(ACCOUNT) != std::string::npos;
  };
  CHECK(!tells(l));
  CHECK(reaches(ONLINE_LOGIN_AUTHORIZED) && polls() == 3 && came_after(1, 1) && came_after(2, 1) && came_after(3, 1));
  CHECK(wait_until([&] { login_state(&l); return l.picture[0] != 0; }) && no_code(l) && !tells(l) && !strcmp(l.who.username, "tester"));
  OnlineAccount who;
  CHECK(!online_current(&who));
  online_sign_in(1);
  CHECK(reaches(ONLINE_LOGIN_DONE) && online_current(&who) && online_accounts(&who, 1) == 1 && !who.once);

  // somebody else signs in while this account is still there: its vote goes up in between, and its plate comes
  phone_says([](int, NetReply* out) { not_yet(out); });
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_CODE) && wait_until([] { return polls() == 1; }));
  online_vote(&lib->songs[0], 1);
  CHECK(wait_until([] { return times_asked("PUT https://net.ourtaiko.org/api/v2/sources/fanmade/game/charts/" + FIRST + "/vote b {\"value\":1}") == 1; }));
  lang_set(LANG_EN);
  online_language_changed();
  OnlinePlate plate;
  int version = 0;
  CHECK(wait_until([&] { return online_plate(0, &plate, &version) && !strcmp(plate.title, "An Honour"); }));
  const int so_far = polls();
  CHECK(login_state() == ONLINE_LOGIN_CODE && wait_until([&] { return polls() > so_far; }));
  online_login_cancel();
  CHECK(online_current(&who) && !ended_sign_ins());
  online_free_library(lib);

  std::lock_guard<std::mutex> lock(site_mutex);
  for (const std::string& line : asked) {
    CHECK(line.find("assword") == std::string::npos && line.find("account/login") == std::string::npos);
    if (starts(line, "POST " + DEVICE + " ")) CHECK(line == "POST " + DEVICE + " {\"deviceName\":\"OurTaikoPlay 1P · PS Vita\"}");
    const std::string poll = "POST " + DEVICE + "/token {\"deviceCode\":\"" + std::string(63, '5');
    if (starts(line, "POST " + DEVICE + "/token")) CHECK(starts(line, poll) && line.size() == poll.size() + 3);
  }
  CHECK(logged.find(std::string(63, '5')) == std::string::npos);
}

// What ends the wait, a second each.
static void phone_refuses(const std::string&) {
  const std::string user = "\"user\":{\"id\":\"0123456789abcdef0123456789abcdef\",\"username\":\"tester\"}";
  const struct { int status; std::string body; const char* said; } ENDS[] = {
      {403, "{\"code\":\"DEVICE_DENIED\"}", N_("已拒绝本次授权。")},
      {403, "{\"code\":\"ELSE\"}", N_("登录被拒绝")},
      {401, "{}", N_("登录被拒绝")},
      {410, "{\"code\":\"DEVICE_EXPIRED\"}", N_("授权已过期，请重新发起。")},
      {404, "{}", "失败（HTTP 404）"},
      {200, "<html>", "失败（API_TOKEN_INVALID）"},
      {202, "{\"pending\":false}", "失败（API_TOKEN_INVALID）"},
      {200, "{\"token\":\"" + ACCOUNT.substr(1) + "\"," + user + "}", "失败（API_TOKEN_INVALID）"},
      {200, "{\"token\":\"" + ACCOUNT + "\",\"user\":null}", "失败（API_TOKEN_INVALID）"},
  };
  for (const auto& end : ENDS) {
    phone_says([&](int, NetReply* out) { out->status = end.status, out->body = end.body; });
    online_authorize();
    CHECK(reaches(ONLINE_LOGIN_CODE) && reaches(ONLINE_LOGIN_FAILED) && polls() == 1 && says(tr(end.said)));
    OnlineLogin l;
    login_state(&l);
    CHECK(no_code(l));
  }
  phone_says([&](int, NetReply* out) { out->status = ENDS[0].status, out->body = ENDS[0].body; });
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_FAILED));
  for (const auto& said : {std::pair<Lang, const char*>{LANG_EN, "en"}, {LANG_JA, "ja"}, {LANG_ZH, "zh"}}) {
    lang_set(said.first);
    CHECK(says(tr("已拒绝本次授权。")) && (said.first == LANG_ZH) == !strcmp(tr("已拒绝本次授权。"), "已拒绝本次授权。"));
  }
  CHECK(!ended_sign_ins() && polls() == 1);
}

// Codes that are none, and how long a good one lasts.
static void codes_end(const std::string&) {
  const std::string good = secret_of(1);
  for (const std::string& bad : {std::string("<html>"), std::string("{}"), std::string("[]"), a_grant(good.substr(1), "ABCD2345", "300", "5"), a_grant(std::string(64, 'A'), "ABCD2345", "300", "5"),
                                 a_grant(good, "ABCD234", "300", "5"), a_grant(good, "ABCD23456", "300", "5"), a_grant(good, "ABCD2340", "300", "5"), a_grant(good, "ABCD234I", "300", "5"),
                                 a_grant(good, "abcd2345", "300", "5"), a_grant(good, "ABC&x=45", "300", "5"), a_grant(good, "ABCD2345", "0", "0"), a_grant(good, "ABCD2345", "601", "5"),
                                 a_grant(good, "ABCD2345", "300", "0"), a_grant(good, "ABCD2345", "300", "301"), a_grant(good, "ABCD2345", "300", "null"), a_grant(good, "ABCD2345", "1e300", "5")}) {
    grants([=] { return bad; });
    online_authorize();
    CHECK(reaches(ONLINE_LOGIN_FAILED) && says("失败（API_TOKEN_INVALID）"));
  }
  for (const char* longest : {"600", "1"}) {
    lasts(longest, longest);
    online_authorize();
    CHECK(reaches(ONLINE_LOGIN_CODE));
  }
  down = true;
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_FAILED) && says("失败（no answer）"));
  down = false;
  CHECK(polls() == 0);
  // nobody answers, and the code's time is over: also where the next poll would have been later
  for (const int status : {202, 429, 503, 0}) {
    phone_says([=](int, NetReply* out) { not_yet(out), out->status = status; });
    lasts("2", "1");
    online_authorize();
    CHECK(reaches(ONLINE_LOGIN_CODE) && reaches(ONLINE_LOGIN_FAILED) && says("授权已过期，请重新发起。") && polls() <= 1);
    std::lock_guard<std::mutex> lock(site_mutex);
    CHECK(std::chrono::steady_clock::now() - polled[0] >= std::chrono::seconds(2));  // since the site gave it
  }
}

// Asked too often: five seconds more than before, or as long as the account centre says.
static void polls_slow_down(int retry_after, double seconds) {
  phone_says([=](int n, NetReply* out) {
    if (n == 1) out->status = 429, out->body = "{}", out->retry_after = retry_after;
    else if (n == 2) not_yet(out);
  });
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_CODE) && wait_until([] { return polls() == 2; }, 12000) && login_state() == ONLINE_LOGIN_CODE);
  CHECK(came_after(1, 1) && came_after(2, seconds));
}

// The network goes and comes back, and so does the account centre: later each time, and as before once it answers.
static void network_returns(const std::string&) {
  phone_says([](int n, NetReply* out) {
    if (n == 1) *out = NetReply();
    else if (n == 2) out->status = 503, out->body = "{}";
    else if (n == 3) not_yet(out);
  });
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_AUTHORIZED, 15000) && polls() == 4 && came_after(1, 1) && came_after(2, 2) && came_after(3, 4) && came_after(4, 1));
}
static void network_stays_away(const std::string&) {  // but never too late
  lasts("300", "6");
  phone_says([](int n, NetReply* out) { if (n == 1) *out = NetReply(); });
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_AUTHORIZED, 25000) && came_after(1, 6) && came_after(2, 10));
}

static bool poll_hangs() { return wait_until([] { login_state(); return hanging == 1; }); }

// Given up, and begun anew: at once, and the one before leaves nothing but a sign-in to end.
static void giving_up(const std::string&) {
  OnlineAccount who;
  OnlineLogin l;
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_CODE));
  online_login_cancel();
  CHECK(login_state(&l) == ONLINE_LOGIN_IDLE && no_code(l) && !wait_until([] { return polls() > 0 || login_state() != ONLINE_LOGIN_IDLE; }, 1300));
  // the player agrees at that moment
  polls_hang = true;
  online_authorize();
  CHECK(poll_hangs());
  online_login_cancel();
  CHECK(login_state() == ONLINE_LOGIN_IDLE);
  polls_hang = false;
  CHECK(wait_until([] { return ended_sign_ins() == 1; }) && login_state() == ONLINE_LOGIN_IDLE && !online_current(&who));
  // ... and another sign-in has begun already, which waits for its own answer
  for (const bool agrees : {true, false}) {
    const int ended = ended_sign_ins(), before = agrees ? 2 : 4;  // codes
    polls_hang = true;
    phone_says([=](int, NetReply* out) { if (!agrees) out->status = 403, out->body = "{\"code\":\"DEVICE_DENIED\"}"; });
    online_authorize();
    CHECK(poll_hangs());
    online_login_cancel();
    online_authorize();
    CHECK(login_state(&l) == ONLINE_LOGIN_ASKING && no_code(l));
    polls_hang = false;
    CHECK(reaches(ONLINE_LOGIN_CODE) && wait_until([&] { return ended_sign_ins() == ended + agrees; }));
    phone_says([](int n, NetReply* out) { if (n < 2) not_yet(out); });
    login_state(&l);
    CHECK(l.user_code == code_of(before + 2));
    CHECK(wait_until([] { return polls() == 1; }) && login_state() == ONLINE_LOGIN_CODE);
    CHECK(reaches(ONLINE_LOGIN_AUTHORIZED) && times_asked("POST " + DEVICE + "/token {\"deviceCode\":\"" + secret_of(before + 2)) == 2);
    online_sign_in(0);
    CHECK(reaches(ONLINE_LOGIN_DONE));
    online_use_guest();
    CHECK(wait_until([&] { return ended_sign_ins() == ended + agrees + 1; }));
  }
  // a poll that gets no answer holds the next sign-in up for no longer than that
  phone_says(nullptr);
  polls_hang = true;
  online_authorize();
  CHECK(poll_hangs());
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_CODE, 2900));
  polls_hang = false;
  // the player agreed, and begins anew instead of going on
  const int ended = ended_sign_ins();
  CHECK(reaches(ONLINE_LOGIN_AUTHORIZED) && ended_sign_ins() == ended);
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_CODE) && wait_until([&] { return ended_sign_ins() == ended + 1; }));
}

// The game is left: while a code is asked for, while it waits, and in the middle of a poll.
static void leaving(const std::string& dir) {
  phone_says([](int, NetReply* out) { not_yet(out); });
  for (int at = 0; at < 3; ++at) {
    hold_ms = at ? 0 : 60000;
    polls_hang = at == 2;
    online_authorize();
    if (at == 1) CHECK(reaches(ONLINE_LOGIN_CODE));
    if (at == 2) CHECK(poll_hangs());
    const auto from = std::chrono::steady_clock::now();
    online_stop();
    CHECK(std::chrono::steady_clock::now() - from < std::chrono::milliseconds(900));
    hold_ms = 0;
    polls_hang = false;
    const int before = times_asked("POST " + DEVICE);
    CHECK(online_start(dir.c_str(), "", "", "device secret"));
    OnlineLogin l;
    CHECK(login_state(&l) == ONLINE_LOGIN_IDLE && no_code(l) && !wait_until([&] { return times_asked("POST " + DEVICE) != before; }, 1200));
  }
}

// A site that does not answer about the plates does not keep the player waiting, and the plates come once it does.
static void plates_give_way(const std::string& dir) {
  online_stop();
  plates_hang = true;
  CHECK(online_start((dir + "/online").c_str(), "", "", "device secret") && wait_until([] { return hanging == 1; }));
  phone_says([](int n, NetReply* out) { if (n < 3) not_yet(out); });
  online_authorize();
  CHECK(reaches(ONLINE_LOGIN_AUTHORIZED) && came_after(1, 1) && came_after(2, 1) && came_after(3, 1));
  OnlinePlate plate;
  int version = 0;
  CHECK(!online_plate(0, &plate, &version) && wait_until([] { return hanging == 1; }));
  plates_hang = false;
  CHECK(wait_until([&] { return online_plate(0, &plate, &version) != 0; }));
}

// Nor does a site that does not answer about the scores of who plays already, or takes their plays: a question that is
// under way is given up, none is begun while the code is shown, and all of it is done afterwards.
static void scores_give_way(const std::string& dir) {
  OnlineLibrary* lib = online_take_library();
  CHECK(lib != nullptr);
  if (!lib) return;
  const OtpvSongEntry one = lib->songs[0];
  online_free_library(lib);
  OnlinePrepare p;
  online_prepare(&one);
  CHECK(wait_until([&] { online_prepare_state(&p); return p.state != 0; }) && p.state == 1);
  const auto left = [&] { return files_in(dir + "/online/scores", ".json"); };
  const auto hangs = [] { return wait_until([] { return hanging == 1; }); };
  const auto signs_in = [] {
    phone_says([](int n, NetReply* out) { if (n < 3) not_yet(out); });
    online_authorize();
    CHECK(reaches(ONLINE_LOGIN_CODE));
    int begun_meanwhile = 0;
    CHECK(wait_until([&] {
      const int now = hanging;
      if (login_state() != ONLINE_LOGIN_CODE) return true;
      begun_meanwhile += now;
      return false;
    }) && login_state() == ONLINE_LOGIN_AUTHORIZED && !begun_meanwhile);
    CHECK(came_after(1, 1) && came_after(2, 1) && came_after(3, 1));
  };
  scores_hang = true;
  sign_in(5000);
  CHECK(hangs());  // the account's bests
  signs_in();
  online_login_cancel();
  CHECK(hangs() && !online_has_bests());
  scores_hang = false;
  CHECK(wait_until([] { return online_has_bests() != 0; }));

  scores_hang = true;
  OnlinePlay play = {};
  play.course = 3, play.good = 4, play.max_combo = 4;
  for (int i = 0; i < 2; ++i) CHECK(online_submit(&one, &play));
  CHECK(hangs());
  signs_in();
  CHECK(left() == 2);
  online_login_cancel();
  CHECK(hangs());
  scores_hang = false;
  CHECK(wait_until([&] { return left() == 0; }));

  stars_hang = true;
  online_ask_stars();
  CHECK(hangs());
  signs_in();
  online_login_cancel();
  CHECK(hangs() && online_stars() == -1);
  put_page("https://api.github.com/repos/OurTaiko/OurTaikoPlay", "{\"stargazers_count\":5}");
  stars_hang = false;
  CHECK(wait_until([] { return online_stars() == 5; }));
}

// The clock is set back while a code is shown: the polls go on, and the code still ends.
static void clock_set_back(const std::string&) {
  for (const bool agrees : {true, false}) {
    lasts("4", "1");
    phone_says([](int, NetReply* out) { not_yet(out); });
    online_authorize();
    CHECK(reaches(ONLINE_LOGIN_CODE) && wait_until([] { return polls() == 1; }));
    clock_moved_sec = clock_moved_sec - 3600;
    CHECK(wait_until([] { return polls() == 3; }) && login_state() == ONLINE_LOGIN_CODE);
    if (agrees) phone_says(nullptr);
    CHECK(reaches(agrees ? ONLINE_LOGIN_AUTHORIZED : ONLINE_LOGIN_FAILED));
    if (!agrees) CHECK(says("授权已过期，请重新发起。"));
  }
}

// Much of this is waiting, so each has a process of its own, and they run beside the rest. Before any thread is made.
static std::vector<pid_t> phones(const std::string& dir) {
  const std::function<void(const std::string&)> all[] = {
      phone_agrees, phone_refuses, codes_end, network_returns, network_stays_away, giving_up, leaving, plates_give_way, scores_give_way, clock_set_back,
      [](const std::string&) { polls_slow_down(2, 6); }, [](const std::string&) { polls_slow_down(8, 8); }};
  std::vector<pid_t> out;
  for (const auto& one : all) {
    const std::string own = dir + "/phone-" + std::to_string(out.size() + 1);
    out.push_back(fork());
    if (out.back()) continue;
    mkdir(own.c_str(), 0777);
    lasts("300", "1");
    CHECK(online_start(own.c_str(), "", "", "device secret") && wait_until([] { return online_connected() != 0; }));
    one(own);
    online_stop();
    printf("phone %d: %d checks, %d failed\n", (int)out.size(), checks, failures);
    exit(failures != 0);
  }
  return out;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);  // what failed is known after a crash too
  const std::string dir = argv[1], seed = dir + "/seed";
  mkdir(seed.c_str(), 0777);
  build_site();
  build_plates();
  const std::vector<pid_t> beside = phones(dir);
  hold_ms = 60000;  // the start may else be over before it is asked about
  CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret") && online_enabled());
  char doing[256] = "";
  CHECK(online_starting(doing, sizeof doing) && doing[0]);
  hold_ms = 0;

  // the lists
  CHECK(wait_until([] { return online_connected() != 0; }));
  CHECK(wait_until([&] { return !online_starting(doing, sizeof doing); }));  // the nameplate too
  OnlineLibrary* lib = online_take_library();
  CHECK(lib != nullptr && online_take_library() == nullptr);
  if (!lib) return 1;
  CHECK(lib->song_count == 3 && lib->folder_count == 4);  // no "Empty"
  CHECK(!strcmp(lib->folders[0].title, "Fanmade") && lib->folders[0].genre == 10 && lib->folders[0].parent == -1);
  CHECK(!strcmp(lib->folders[1].title, "流行") && lib->folders[1].song_count == 3 && lib->folders[1].parent == 0);
  CHECK(lib->folders[2].song_count == 1 && lib->folders[2].songs[0] == 0);
  CHECK(lib->folders[3].playlist && lib->folders[3].song_count == 2 && lib->folders[3].songs[0] == 2 && lib->folders[3].songs[1] == 0);
  CHECK(!strcmp(lib->folders[1].preset, "MIKU") && !lib->folders[0].preset[0] && !lib->folders[2].preset[0] && !strcmp(lib->folders[3].preset, "TOHO"));
  // what the servers call them, to ask for the plays of one
  CHECK(!lib->folders[0].category[0] && !strcmp(lib->folders[1].category, "pop") && !strcmp(lib->folders[2].category, "vocaloid") && !lib->folders[3].category[0]);
  for (int f = 0; f < 4; ++f) CHECK(lib->folders[f].server == 1);
  const OtpvSongEntry one = lib->songs[0];
  CHECK(!strcmp(one.title, "中文 One") && !strcmp(one.maker, "Maker\xC3\xA9") && one.server == 1 && one.folder == 1);
  CHECK(one.num_courses == 2 && one.courses[0].course_id == 0 && one.courses[0].has_branch && one.courses[1].course_id == 3 && one.courses[1].level == 7);
  CHECK(strstr(one.search, "\n#4321") && strstr(one.search, "\xF0\x9F\xA5\x81") && strstr(one.search, "Other"));
  SearchQuery q = {};
  snprintf(q.keyword, sizeof q.keyword, "4321");
  CHECK(search_matches(&q, &one));
  snprintf(q.keyword, sizeof q.keyword, "432");
  CHECK(!search_matches(&q, &one));
  const OtpvSongEntry two = lib->songs[1], three = lib->songs[2];

  // OnlineManager.NameFolders: in each language, by its own name where there is none in it
  auto called = [&](Lang lang, const char* song, const char* category) {
    lang_set(lang);
    songlib_name_songs(lib->songs, lib->song_count);
    songlib_name_folders(lib->folders, lib->folder_count);
    return !strcmp(lib->songs[0].title, song) && !strcmp(lib->folders[1].title, category) && !strcmp(lib->folders[2].title, "Vocaloid");
  };
  CHECK(called(LANG_EN, "One", "Pop"));
  CHECK(called(LANG_JA, "\xF0\x9F\xA5\x81", "ポップ"));
  CHECK(called(LANG_ZH, "中文 One", "流行") && !strcmp(lib->songs[0].subtitle, one.subtitle));

  // The first nameplate is made in the background: it would count among the files asked for below, and its own
  // would be asked for twice when a song comes in between.
  OnlinePlate plate;
  int plate_version = 0;
  CHECK(wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }));

  // a song's files: a damaged one is not kept but asked for elsewhere, and what is here is not loaded again
  OnlinePrepare p;
  auto prepared = [&] { online_prepare_state(&p); return p.state != 0; };
  break_files = 1;
  online_prepare(&one);
  CHECK(wait_until(prepared) && p.state == 1);  // on the second attempt
  CHECK(times_asked("GET https://distrib.ourtaiko.org/") == 1);
  online_prepare(&one);
  CHECK(wait_until(prepared) && p.state == 1 && p.offset_sec == -1.5);
  OtpvSongEntry ready = one;
  snprintf(ready.tja_path, sizeof ready.tja_path, "%s", p.tja_path);
  ready.offset_sec = p.offset_sec;
  OtpvLoadedChart loaded;
  CHECK(songlib_load_chart(&ready, 1, &loaded) && loaded.note_count == 4 && loaded.offset_ms == -1500);
  songlib_free_chart(&loaded);
  // both sides, as the server lists them and as the file has them
  OnlineBlock blocks[ONLINE_MAX_BLOCKS];
  const int block_count = online_song_blocks(&one, blocks);
  const auto seated = [&](int course, int seat, int together) {
    const OnlineBlock* b = online_seat_block(blocks, block_count, course, seat, together);
    return b ? (int)b->id : 0;
  };
  CHECK(block_count == 3 && seated(3, 0, 1) == 1 && seated(3, 1, 1) == 2 && seated(3, 1, 0) == 2 && seated(3, 0, 0) == 1 && seated(0, 1, 1) == 3 && !seated(4, 0, 1));
  const OnlineBlock* second = online_seat_block(blocks, block_count, 3, 1, 1);
  CHECK(second->side == 2 && second->level == 9 && second->hash == "v2:" + std::string(64, 'f') && !online_song_blocks(&three, blocks + 3));
  CHECK(songlib_load_side(&ready, 1, 2, &loaded) && loaded.note_count == 1 && loaded.offset_ms == -1500);
  songlib_free_chart(&loaded);
  CHECK(songlib_load_side(&ready, 1, 1, &loaded) && loaded.note_count == 4);
  songlib_free_chart(&loaded);
  CHECK(!songlib_load_side(&ready, 1, 0, &loaded) && !songlib_load_side(&ready, 0, 2, &loaded));
  ready.courses[0].course_id = 2;
  CHECK(!songlib_load_chart(&ready, 0, &loaded));  // the file has no such course
  const int fetched = times_asked("GET https://mirror.example/");
  online_prepare(&one);
  CHECK(wait_until(prepared) && p.state == 1 && times_asked("GET https://mirror.example/") == fetched);
  online_prepare(&three);
  CHECK(wait_until(prepared) && p.state == -1 && !strcmp(p.status, "无法解码音频"));
  // an MP3, and the lyrics and the picture that come with it, without which it plays as well
  const std::string resources = SITE + "/api/v2/sources/fanmade/charts/" + SECOND + "/resources", plain = pages[resources];
  std::string more = resource(".LRC", "[00:01.00]la", "text/plain");
  more.insert(more.size() - 1, ",\"format\":\"LRC\"");
  put_page(resources, plain.substr(0, plain.size() - 2) + ",\"lyrics\":" + more + ",\"bgimage\":" + resource("bg.webp", "picture", "image/webp") + "}}");
  online_prepare(&two);
  CHECK(wait_until(prepared) && p.state == 1 && strstr(p.ogg_path, ".mp3") && strstr(p.lyrics_path, ".lrc") && strstr(p.background_path, ".webp"));
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    files["https://mirror.example/fanmade/" + sha("[00:01.00]la") + ".LRC"] = "[00:01.00]lb";
  }
  remove(p.lyrics_path);
  online_prepare(&two);
  CHECK(wait_until(prepared) && p.state == 1 && !p.lyrics_path[0] && p.background_path[0]);
  put_page(resources, plain);
  remove((dir + "/online/fanmade-" + SECOND + ".json").c_str());
  hold_ms = 2000;
  online_prepare(&two);
  usleep(20000);
  online_cancel_prepare();
  CHECK(wait_until(prepared, 500) && p.state == -1);
  // another song instead of one on its way: what is said is about that one alone
  online_prepare(&two);
  usleep(20000);
  online_prepare(&one);
  hold_ms = 0;
  while (!prepared()) {}  // not a moment is left out
  CHECK(p.state == 1 && p.offset_sec == -1.5);
  // without the servers what was played before still plays, and nothing else
  down = true;
  online_prepare(&one);
  CHECK(wait_until(prepared) && p.state == 1 && p.offset_sec == -1.5);
  online_prepare(&two);
  CHECK(wait_until(prepared) && p.state == -1);
  down = false;

  // excerpts: of a song that was downloaded, its own music, which asks for nothing
  char path[256], other[256];
  double start = -1;
  FILE* f = nullptr;
  const std::string THREE_FILES = "GET " + SITE + "/api/v2/sources/fanmade/charts/" + THIRD + "/resources";
  auto here = [&](const OtpvSongEntry& song, char (&at)[256]) { return online_preview_ready(&song, at, sizeof at, &start) != 0; };
  down = true;
  int so_far = times_asked("GET ");
  online_preview(&one);
  CHECK(wait_until([&] { return here(one, path); }) && strstr(path, sha("audio one").c_str()) && start == 3);
  CHECK(times_asked("GET ") == so_far);
  online_preview(nullptr);
  down = false;
  // and else the server's
  stars_hang = true;  // a site that does not answer holds nothing up that is heard
  online_ask_stars();
  down = true;  // for a moment
  so_far = times_asked(THREE_FILES);
  online_preview(&three);
  CHECK(wait_until([&] { return times_asked(THREE_FILES) > so_far; }));
  down = false;
  CHECK(wait_until([&] { return here(three, path); }) && strstr(path, "preview") && start == 0);
  // the focus moves on while the file comes: it comes all the same, and is there when the focus is back
  hold_ms = 300;
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    begun.clear();
  }
  online_preview(&two);
  CHECK(!here(two, other) && wait_until([] {
    std::lock_guard<std::mutex> lock(site_mutex);
    return begun.find("p.ogg") != std::string::npos;
  }));
  online_preview(nullptr);
  CHECK(wait_until([&] { return here(two, other); }, 1000) && strcmp(path, other) != 0);
  hold_ms = 0;
  so_far = times_asked("GET ");
  online_preview(&two);
  online_preview(&three);
  CHECK(here(three, path) && here(two, other) && here(one, path));
  usleep(20000);
  CHECK(times_asked("GET ") == so_far);
  online_preview(nullptr);
  stars_hang = false;

  // covers
  CHECK(!online_cover(&one, path, sizeof path) && wait_until([&] { return online_cover(&one, path, sizeof path) != 0; }) && strstr(path, ".webp"));
  const int listings = times_asked("GET https://net.ourtaiko.org/api/v2/sources/fanmade/charts/" + SECOND + "/resources");
  online_cover(&two, path, sizeof path);
  usleep(50000);
  CHECK(!online_cover(&two, path, sizeof path) && times_asked("GET https://net.ourtaiko.org/api/v2/sources/fanmade/charts/" + SECOND + "/resources") <= listings + 1);

  // a guest's nameplate
  CHECK(!online_plate(0, &plate, &plate_version));
  CHECK(plate.row_count == 4 && plate.rows[3].role == ONLINE_PLATE_BLANK && !strcmp(plate.rows[3].clip, "off") && !strcmp(plate.rows[0].clip, "1p_coin/3") && plate.rows[1].role == ONLINE_PLATE_BADGE && plate.rows[2].size == 30);
  CHECK(plate.files[ONLINE_PLATE_PLATES][0] && plate.files[ONLINE_PLATE_BADGES][0] && !plate.files[ONLINE_PLATE_BAND_FILE][0] && !plate.title[0]);
  CHECK(times_asked("GET https://mirror.example/nameplate/items/") == 2);

  // votes need an account
  online_ask_vote(&one);
  usleep(20000);
  CHECK(online_my_vote() == ONLINE_VOTE_UNKNOWN && times_asked("GET https://net.ourtaiko.org/api/v2/sources/fanmade/game/charts/") == 0);

  // the sign-in
  OnlineLogin login;
  OnlineAccount who;
  CHECK(!online_current(&who) && online_accounts(&who, 1) == 0);
  online_authorize();
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_AUTHORIZED; }));
  online_login_cancel();  // not wanted after all: the account centre is told
  CHECK(wait_until([] { return times_asked("POST https://sso.ourtaiko.org/api/v1/game/account/logout a") == 1; }));
  auto refused = [&](const char* message) {
    online_authorize();
    CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_FAILED; }));
    login_state(&login);
    CHECK(!strcmp(login.message, message));
  };
  grant_status = 404;
  refused("暂时无法登录。");
  grant_status = 403;
  refused("登录被拒绝");
  grant_status = 429;
  refused("登录尝试次数过多，请稍后再试");
  grant_status = 503;
  refused("失败（HTTP 503）");
  for (const auto& said : {std::pair<Lang, const char*>{LANG_EN, "failed (HTTP 503)"}, {LANG_JA, "失敗しました (HTTP 503)"}, {LANG_ZH, "失败（HTTP 503）"}}) {
    lang_set(said.first);  // what was put together before the language changed
    login_state(&login);
    CHECK(!strcmp(login.message, said.second));
  }
  grant_status = 200;
  online_authorize();
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_AUTHORIZED; }));
  CHECK(wait_until([&] { login_state(&login); return login.picture[0] != 0; }));
  online_sign_in(1);
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_DONE; }) && online_current(&who) && !strcmp(who.nickname, "太鼓 \"T\""));
  // its Don was put on before the panel heard that it is in: downloaded, checked and remembered
  DonDress don;
  int don_version = 0;
  CHECK(online_don(&don, &don_version) && don.look.costume && don.look.cos == 77 && don.look.color[0][1] == 0x22 && don.look.color[2][2] == 0x99);
  CHECK(strstr(don.path[DON_FILE_MODEL], sha(COSTUME).c_str()) && !don.path[DON_FILE_HEAD][0] && !online_don(&don, &don_version));
  CHECK(files_in(dir + "/online", ".don") == 1 && times_asked("GET https://mirror.example/3dchara/") == 1);
  // its game settings: what is not known follows the device, and they are there again without the site
  OnlineSettings own_settings;
  int settings_version = 0;
  CHECK(wait_until([&] { return online_settings(&own_settings, &settings_version) && own_settings.has_options; }));
  CHECK(own_settings.table_courses == 5 && own_settings.table_scope == -1 && own_settings.timing_display == 1 && own_settings.judge_counter == 0 &&
        own_settings.practice_review == -1 && own_settings.speed == 15 && own_settings.vanish == 1 && own_settings.random == 1 && own_settings.neiro == 3);
  online_ask_vote(&one);
  CHECK(wait_until([] { return online_my_vote() == 0; }));
  online_vote(&one, -1);
  CHECK(wait_until([] { return times_asked("PUT https://net.ourtaiko.org/api/v2/sources/fanmade/game/charts/" + FIRST + "/vote b {\"value\":-1}") == 1; }));
  CHECK(online_my_vote() == -1);
  // its scores: one of the song's present files goes before a higher one of replaced ones
  OtpvSongEntry songs[2] = {one, two};
  OtpvScoreIndex places;
  CHECK(songlib_index_scores(songs, 2, &places) && places.count == songs[0].num_courses + songs[1].num_courses);
  songs[1].courses[1].best_score = 5;
  places.scored[1] = 1;
  CHECK(wait_until([&] { return online_bests(songs, 2, &places) != 0; }) && online_has_bests());
  CHECK(songs[0].courses[1].best_score == 500000 && songs[0].courses[1].best_crown == 1 && songs[0].courses[1].best_rank == 2 &&
        songs[0].courses[1].best_counts[3] == 5 && songs[0].courses[1].has_counts && !songs[0].courses[0].has_counts);
  CHECK(songs[1].courses[1].best_score == 0 && places.scored[0] && !places.scored[1]);
  // its playlists: before the catalog's, without what the catalog does not have
  OnlineLibrary* own = nullptr;
  CHECK(wait_until([&] { return (own = online_take_library()) != nullptr; }));
  if (own) {
    CHECK(own->song_count == 3 && own->folder_count == 5 && !strcmp(own->songs[1].online_id, SECOND.c_str()));
    CHECK(!strcmp(own->folders[3].title, "Mine") && own->folders[3].playlist && own->folders[3].parent == 0 && own->folders[3].genre == songlib_genre_frame("VOCALOID"));
    CHECK(own->folders[3].song_count == 2 && own->folders[3].songs[0] == 1 && own->folders[3].songs[1] == 0);
    CHECK(!strcmp(own->folders[4].title, "Hot") && own->folders[4].song_count == 2);
    // OnlineManager.LoadCover: a playlist's picture is fetched once, from the player's root, and only one that can be
    const std::string from = "GET https://mirror.example/covers/mine.webp";
    CHECK(!online_folder_cover(&own->folders[3], path, sizeof path) && wait_until([&] { return online_folder_cover(&own->folders[3], path, sizeof path) == 1; }));
    CHECK(strstr(path, (sha("mine's cover") + ".webp").c_str()) && times_asked(from) == 1);
    CHECK(!own->folders[4].cover[0] && online_folder_cover(&own->folders[4], path, sizeof path) == -1);
    CHECK(!own->folders[0].cover[0] && !own->folders[1].cover[0]);
    lang_set(LANG_EN);
    songlib_name_folders(own->folders, own->folder_count);
    CHECK(!strcmp(own->folders[3].title, "My Own") && !strcmp(own->folders[4].title, "Hot"));
    lang_set(LANG_ZH);
  }
  online_free_library(own);
  // a play goes up with its key, and what the server makes of it is the best
  const OnlineInput inputs[] = {{-12.25, 1}, {250.125, 2}, {500, 0}, {1e3, 3}};
  const int flipped[] = {1, 3};
  OnlinePlay play = {};
  play.course = 3; play.good = 3; play.ok = 1; play.max_combo = 4; play.crown = 2; play.adlib_ok = 1;
  play.inputs = inputs; play.input_count = 4; play.audio_offset_ms = 15; play.visual_offset_ms = -5;
  play.speed = 12; play.display = 1; play.random = 2; play.flipped = flipped; play.flipped_count = 2;
  const std::string POST = "POST https://net.ourtaiko.org/api/v2/sources/fanmade/game/scores b ";
  const int before = online_bests_version();
  CHECK(online_submit(&one, &play));
  CHECK(wait_until([&] { return online_bests_version() != before; }) && online_bests(songs, 2, &places) && songs[0].courses[1].best_score == 777770 && songs[0].courses[1].best_crown == 2);
  CHECK(times_asked(POST + "{\"difficultyId\":1,\"good\":3,\"ok\":1,\"bad\":0,\"drumroll\":0,\"max_combo\":4,\"ClearStatus\":2,\"adlib\":[0,1],\"replay_data\":"
                    "{\"version\":2,\"audio_offset_ms\":15,\"visual_offset_ms\":-5,\"inputs\":[[-12.25,1],[250.125,2],[500,0],[1000,3]],"
                    "\"options\":{\"speed\":12,\"inverse\":false,\"display\":true,\"random\":2,\"flipped\":[1,3]}}}") == 1);
  const std::string first_key = sent_key;
  {  // on the other side: that block's score, or none without such a block
    OnlinePlay other = {};
    other.course = 3; other.side = 2; other.good = 1;
    CHECK(online_submit(&one, &other) && wait_until([&] { return times_asked(POST + "{\"difficultyId\":2,\"good\":1,") == 1; }));
    other.course = 0;
    CHECK(!online_submit(&one, &other));
    CHECK(wait_until([&] { return files_in(dir + "/online/scores") == 0; }));
    // the counts below are of the plays that follow
    std::lock_guard<std::mutex> lock(site_mutex);
    for (std::string& line : asked) if (starts(line, POST + "{\"difficultyId\":2,")) line.clear();
    sent_keys.pop_back();
  }
  CHECK(first_key.size() == 64 && wait_until([&] { return files_in(dir + "/online/scores") == 0; }));
  // 段位道場: the courses the server lists, one by its code, and an attempt with the scores of its songs
  {
    char* list = online_dans(1);
    CHECK(list && !online_dans(2) && online_dans_version() > 0);
    const char* lists[3] = {nullptr, list, nullptr};
    DanPages pages_of;
    dan_build_pages(&pages_of, nullptr, lists, lib->songs, lib->song_count);
    CHECK(pages_of.pages[1].count == 2 && !strcmp(pages_of.pages[1].courses[0]->title, "段 \"course1\"") && !pages_of.pages[1].courses[0]->error[0] && pages_of.rank_max == 12);
    free(list);
    char* found = nullptr;
    auto found_dan = [&] { free(found); return online_found_dan(&found); };
    CHECK(online_find_dan(1, "AB12CD") && wait_until([&] { return found_dan() != 0; }) && found);
    CHECK(found_dan() == 1 && dan_insert(&pages_of, 1, found, lib->songs, lib->song_count) == 1);
    CHECK(online_find_dan(1, "ZZZZZZ") && wait_until([&] { return found_dan() != 0; }) && found_dan() == -1);
    free(found);
    const DanCourse* c = pages_of.pages[1].courses[1];
    CHECK(!strcmp(c->id, "course2") && !c->error[0] && c->songs[0].song.courses[c->songs[0].slot].block);
    const std::string RESULTS = "POST https://net.ourtaiko.org/api/v2/sources/fanmade/game/dan-results b ";
    const std::string score = "{\"difficultyId\":1,\"good\":3,\"ok\":1,\"bad\":0,\"drumroll\":0,\"max_combo\":4,\"ClearStatus\":2,\"adlib\":[0,1],\"replay_data\":"
        "{\"version\":2,\"audio_offset_ms\":15,\"visual_offset_ms\":-5,\"inputs\":[[-12.25,1],[250.125,2],[500,0],[1000,3]],\"options\":{\"speed\":12,\"inverse\":false,"
        "\"display\":true,\"random\":2,\"flipped\":[1,3]}},\"chartHash\":\"v2:" + std::string(64, 'e') + "\",\"audioHash\":\"" + sha("audio one") + "\"}";
    const OtpvSongEntry* played[2] = {&c->songs[0].song, &two};
    const OnlinePlay plays[2] = {play, play};
    const int version = online_bests_version();
    CHECK(online_submit_dan(1, c->id, 4, 2, played, plays));
    CHECK(wait_until([&] { return online_bests_version() != version; }) && online_bests(songs, 2, &places) && songs[0].courses[1].best_score == 888880);
    CHECK(times_asked(RESULTS + "{\"courseId\":\"course2\",\"verdict\":4,\"scores\":[" + score + ",null]}") == 1);
    // the account centre has not answered: the same attempt goes again with the next, and both are done with
    CHECK(worker_through(&one) && files_in(dir + "/online/scores", ".json") == 1);
    dan_silent = false;
    CHECK(online_submit_dan(1, c->id, 0, 0, played, plays) && wait_until([&] { return files_in(dir + "/online/scores") == 0; }));
    const std::vector<std::string> keys = keys_of_dans();
    CHECK(keys.size() == 3 && keys[0] == keys[1] && keys[1] != keys[2] && keys[2].size() == 64);
    CHECK(times_asked(RESULTS + "{\"courseId\":\"course2\",\"verdict\":0,\"scores\":[]}") == 1);
    dan_status = 400;
    CHECK(online_submit_dan(1, c->id, 0, 0, played, plays) && wait_until([&] { return files_in(dir + "/online/scores", ".rejected") == 1; }));
    remove((dir + "/online/scores/" + keys_of_dans().back() + ".rejected").c_str());
    dan_free_pages(&pages_of);
  }
  // refused for good: kept aside, and not sent again; a chart never played here is not queued
  score_status = 409;
  play.inputs = nullptr;
  play.mines = 2;
  CHECK(online_submit(&one, &play) && wait_until([&] { return files_in(dir + "/online/scores", ".rejected") == 1; }));
  CHECK(times_asked(POST) == 2 && sent_key != first_key && files_in(dir + "/online/scores", ".json") == 0);
  CHECK(times_asked(POST + "{\"difficultyId\":1,\"good\":3,\"ok\":1,\"bad\":0,\"drumroll\":0,\"max_combo\":4,\"ClearStatus\":2,\"adlib\":[0,1],\"mines\":2,\"replay_data\":null}") == 1);
  CHECK(!online_submit(&two, &play));
  // the server is in trouble: the play waits, over the next run too
  score_status = 503;
  CHECK(online_submit(&one, &play) && wait_until([&] { return times_asked(POST) == 3; }));
  CHECK(worker_through(&one) && files_in(dir + "/online/scores", ".json") == 1 && times_asked(POST) == 3);
  const std::string waiting = sent_key;
  score_status = 200;
  // the account's nameplate: a title whose effect stays in the band, and a rank with a full combo
  CHECK(wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }) && !strcmp(plate.title, "称号") && !strcmp(plate.dan_clip, "1dan_gold"));
  CHECK(plate.row_count == 3 && plate.cut_effect && !plate.cut_band && plate.files[ONLINE_PLATE_SHAPE][0] && plate.files[ONLINE_PLATE_ICON_FILE][0]);
  // NameplateAsync(userId, language): made again for the language, in its own words where it has none
  auto title_becomes = [&](Lang lang, const char* title) {
    lang_set(lang);
    online_language_changed();
    return wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }) && !strcmp(plate.title, title);
  };
  CHECK(title_becomes(LANG_EN, "An Honour") && title_becomes(LANG_JA, "Title") && title_becomes(LANG_ZH, "称号"));
  // the partner of a remote room: the pictures of their title come too, and the player's own plate stays
  {
    const std::string partner(32, 'e');
    {
      std::lock_guard<std::mutex> lock(site_mutex);
      pages["https://net.ourtaiko.org/api/v2/users/" + partner + "/nameplate"] = "{\"title\":{\"name\":\"Partner\",\"nameTranslations\":{},\"style\":\"wood\"},\"dan\":{\"index\":11,\"verdict\":5,\"gold\":false}}";
    }
    OnlinePlate theirs, own;
    DonDress dress;
    int version = -1, own_version = -1;
    CHECK(online_partner_look(&theirs, &dress, &version) == 0);
    online_partner(partner.c_str(), 0);
    CHECK(wait_until([&] { return online_partner_look(&theirs, &dress, &version) == ONLINE_PARTNER_PLATE; }));
    CHECK(!strcmp(theirs.title, "Partner") && theirs.files[ONLINE_PLATE_BAND_FILE][0] && !access(theirs.files[ONLINE_PLATE_BAND_FILE], F_OK));
    CHECK(online_plate(0, &own, &own_version) && !strcmp(own.title, "称号"));
    // the Don failed: asked for again, and only that
    {
      std::lock_guard<std::mutex> lock(site_mutex);
      pages["https://net.ourtaiko.org/api/v2/users/" + partner + "/don"] = "{\"look\":{\"costume\":true,\"cos\":0,\"head\":0,\"body\":0,\"puchi\":0,\"colors\":[\"#102030\",\"#ffffff\",\"#ffffff\"]},\"files\":[]}";
    }
    online_partner(partner.c_str(), 0);
    CHECK(wait_until([&] { return online_partner_look(&theirs, &dress, &version) == (ONLINE_PARTNER_PLATE | ONLINE_PARTNER_DON); }) && dress.look.color[0][0] == 0x10);
    CHECK(times_asked("GET https://net.ourtaiko.org/api/v2/users/" + partner + "/nameplate") == 1);
    online_partner("../nobody", 0);
    CHECK(online_partner_look(&theirs, &dress, &version) == 0);
  }
  f = fopen(plate.files[ONLINE_PLATE_EMBLEM], "rb");
  char said[32] = "";
  if (f) {
    CHECK(fread(said, 1, sizeof said - 1, f) > 0 && !strcmp(said, "composition/dan-full"));
    fclose(f);
  }

  // the next run: the kept lists and accounts, sealed
  online_free_library(lib);
  portraits(one);
  online_stop();
  f = fopen((dir + "/online/account.dat").c_str(), "rb");
  CHECK(f != nullptr);
  if (f) {
    char data[4096];
    const std::string sealed(data, fread(data, 1, sizeof data, f));
    fclose(f);
    CHECK(sealed.size() > 100 && sealed.find("tester") == std::string::npos && sealed.find(ACCOUNT) == std::string::npos);
  }
  down = true;
  hold_ms = 60000;  // so that the first is still at it when the second is asked for
  CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret"));
  OnlineTask task;
  CHECK(online_begin_task(ONLINE_TASK_LIST) && !online_begin_task(ONLINE_TASK_LOGIN));
  hold_ms = 0;
  CHECK(wait_until([&] { online_task(&task); return !task.running; }) && strstr(task.text, "OurTaikoNET：失败") && !online_connected());
  lang_set(LANG_EN);
  online_task(&task);
  CHECK(strstr(task.text, "OurTaikoNET: failed (") != nullptr);
  lang_set(LANG_ZH);
  CHECK(wait_until([&] { return !online_starting(doing, sizeof doing); }));  // a list that failed is no longer waited for
  CHECK(online_accounts(&who, 1) == 1 && !online_current(&who) && !online_last_was_guest());
  plate_version = 0;
  CHECK(wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }) && !plate.title[0] && plate.files[ONLINE_PLATE_PLATES][0]);
  online_use_account(who.id);  // offline, and in all the same
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_DONE; }) && online_current(&who));
  CHECK(wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }) && !strcmp(plate.title, "称号") && plate.files[ONLINE_PLATE_BAND_FILE][0]);
  // a play without the servers waits as well
  CHECK(online_submit(&one, &play) && files_in(dir + "/online/scores", ".json") == 2 && !online_has_bests());
  // once they are back both go up, the older first and with the key it had
  const std::string id = who.id;
  online_stop();
  down = false;
  CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret") && wait_until([] { return online_connected() != 0; }));
  usleep(50000);
  CHECK(times_asked(POST) == 3);  // nobody has signed in yet
  online_use_account(id.c_str());
  CHECK(wait_until([&] { return files_in(dir + "/online/scores", ".json") == 0; }) && times_asked(POST) == 5);
  CHECK(sent_keys.size() == 5 && sent_keys[3] == waiting && sent_keys[4] != waiting);
  // the lists go with who leaves, and come back with them
  auto lists_become = [&](int folders) {
    return wait_until([&] {
      OnlineLibrary* now = online_take_library();
      const bool right = now && now->folder_count == folders;
      online_free_library(now);
      return right;
    });
  };
  CHECK(lists_become(5));
  online_use_guest();
  CHECK(lists_become(4));
  online_use_account(id.c_str());
  CHECK(lists_become(5));
  // the audio was replaced since: kept aside without being sent
  const std::string at = SITE + "/api/v2/sources/fanmade/charts/" + FIRST;
  const std::string kept[2] = {pages[at + "?by=id"], pages[at + "/resources"]};
  const std::string old_hash = sha("audio one"), new_hash = sha("another");
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    for (const char* page : {"?by=id", "/resources"})
      for (size_t found; (found = pages[at + page].find(old_hash)) != std::string::npos;) pages[at + page].replace(found, 64, new_hash);
  }
  CHECK(online_submit(&one, &play) && wait_until([&] { return files_in(dir + "/online/scores", ".rejected") == 2; }) && times_asked(POST) == 5);
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    pages[at + "?by=id"] = kept[0];
    pages[at + "/resources"] = kept[1];
  }
  online_stop();
  down = true;
  CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret"));
  online_use_guest();
  CHECK(!online_current(&who) && online_last_was_guest() && online_accounts(&who, 1) == 1);
  CHECK(lists_asked() && !online_connected());
  down = false;
  expired = true;
  static LoginPanel panel;
  login_open(&panel);
  online_use_account(who.id);
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_FAILED; }) && online_accounts(&who, 1) == 0);
  login_state(&login);
  CHECK(!strcmp(login.message, "太鼓 \"T\" 的登录已过期，请重新登录。"));
  // a panel that was open all the while still has it, and says so instead of waiting for it
  panel.cursor = LOGIN_ACCOUNTS;
  CHECK(panel.account_count == 1 && login_input(&panel, OTPV_BTN_CIRCLE) == LOGIN_DON && panel.stage == LOGIN_WORKING);
  login_update(&panel, 1.f / 60);
  CHECK(panel.stage == LOGIN_CHOOSE && !strcmp(panel.message, "登录已过期") && !panel.account_count && login_input(&panel, OTPV_BTN_CROSS) == LOGIN_CLOSED);
  expired = false;
  CHECK(lists_asked() && online_connected());  // else it asks again in half a minute, and the game has no servers

  // ---- DonDownloadsTests, with the account anew
  const auto in = [&] { sign_in(5000); };
  const auto wears = [&](int cos) { online_don(&don, &don_version); return don.look.cos == cos; };
  const std::string costume_file = dir + "/online/" + sha(COSTUME) + ".don", looks = dir + "/online/don-looks.json";
  const auto don_fetched = [] { return times_asked("GET https://mirror.example/3dchara/"); };
  const int first_time = don_fetched();
  CHECK(wears(0));  // whose sign-in ran out took it along
  in();
  CHECK(wears(77) && don_fetched() == first_time);  // here already
  online_use_guest();
  CHECK(wears(0));
  // before it signs in the panel shows it as it last was, and nobody wears that
  DonDress shown;
  CHECK(online_last_don(who.id, &shown) && shown.look.cos == 77 && shown.path[DON_FILE_MODEL][0] && wears(0));
  CHECK(!online_last_don("fedcba9876543210fedcba9876543210", &shown) && !online_last_don("", &shown));
  // a file that broke on the card is no longer worn, and comes again
  f = fopen(costume_file.c_str(), "r+b");
  CHECK(f && fputc('x', f) != EOF && !fclose(f) && !online_last_don(who.id, &shown));
  in();
  CHECK(wears(77) && don_fetched() == first_time + 1 && online_last_don(who.id, &shown));
  // the site does not know: the remembered look, also as version 1 of OurTaikoPlay wrote it down
  online_use_guest();
  put_page(DON, "not an answer");
  f = fopen(looks.c_str(), "wb");
  CHECK(f && fprintf(f, "{\"%s\":%s}", who.id, don_answer("url", sha(COSTUME)).c_str()) > 0 && !fclose(f));
  in();
  CHECK(wears(77));
  // files that are not what they are said to be, or whose path leads elsewhere: the plain Don
  online_use_guest();
  remove(looks.c_str());
  put_page(DON, don_answer("3dCharaPath", std::string(64, '0')));
  in();
  CHECK(wears(0) && files_in(dir + "/online", ".don") == 1 && !online_last_don(who.id, &shown));
  online_use_guest();
  put_page(DON, don_answer("path", sha(COSTUME)));
  in();
  CHECK(wears(0));
  online_use_guest();
  remove(looks.c_str());
  remove(costume_file.c_str());
  std::string elsewhere = don_answer("3dCharaPath", sha(COSTUME));
  elsewhere.replace(elsewhere.find("3dchara/cos"), 7, "../..//");
  put_page(DON, elsewhere);
  in();
  CHECK(wears(0) && files_in(dir + "/online", ".don") == 0);
  // one that never chose: the plain one, and that is remembered
  online_use_guest();
  put_page(DON, "{\"look\":null,\"files\":[]}");
  in();
  CHECK(wears(0) && online_last_don(who.id, &shown) && !shown.look.cos);
  // broken looks on the card are none, and are written anew
  f = fopen(looks.c_str(), "wb");
  CHECK(f && fputs("{\"012", f) != EOF && !fclose(f) && !online_last_don(who.id, &shown));
  online_use_guest();
  put_page(DON, don_answer("3dCharaPath", sha(COSTUME)));
  // and the panel says how far it is
  const int asked_before = times_asked("GET " + DON);
  online_authorize();
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_AUTHORIZED; }));
  hold_ms = 150;
  online_sign_in(1);
  CHECK(wait_until([&] { login_state(&login); return !strcmp(login.message, "正在检查 1P 的 OurTaiko 账号…"); }));
  CHECK(wait_until([&] { login_state(&login); return !strcmp(login.message, "正在准备 1P 的 3D 咚酱…"); }));
  CHECK(wait_until([&] { login_state(&login); return !strcmp(login.message, "正在下载 1P 的 3D 咚酱… 0.00 / 0.03 MB"); }));
  CHECK(wears(0) && login.state == ONLINE_LOGIN_WORKING);
  // given up on the way: nothing of it is worn
  online_login_cancel();
  hold_ms = 0;
  CHECK(!wait_until([&] { return !wears(0); }, 300) && !online_current(&who) && times_asked("GET " + DON) == asked_before + 1);
  in();
  CHECK(wears(77) && online_last_don("0123456789abcdef0123456789abcdef", &shown) && shown.look.cos == 77);
  OnlineTask signing_out;
  CHECK(online_begin_task(ONLINE_TASK_SIGN_OUT) && wait_until([&] { online_task(&signing_out); return !signing_out.running; }));
  CHECK(wears(0) && !online_current(&who));

  // The site is out of reach as the game starts and there soon after: who sits down brings the lists, not the next
  // try half a minute later. Once online_starting is through, that wait has begun.
  auto start_without_site = [&] {
    online_stop();
    down = true;
    CHECK(online_start(dir.c_str(), seed.c_str(), "", "device secret"));
    CHECK(wait_until([&] { return !online_starting(doing, sizeof doing); }) && !online_connected());
  };
  start_without_site();
  down = false;
  online_authorize();
  CHECK(wait_until([] { return login_state() == ONLINE_LOGIN_AUTHORIZED; }) && !online_connected());
  online_sign_in(0);
  CHECK(wait_until([] { return online_connected() != 0; }, 3000));
  CHECK(online_accounts(&who, 1) == 1 && who.once);
  online_use_guest();  // it goes with whoever leaves
  CHECK(online_accounts(&who, 1) == 0 && !online_current(&who));
  start_without_site();
  down = false;
  online_use_guest();
  CHECK(wait_until([] { return online_connected() != 0; }, 3000));
  // Sitting down while a try is under way that still fails: another one after 5 s, and not at once.
  start_without_site();
  const int lines = lines_begun, tries = times_asked("GET " + CATALOG);
  hold_ms = 60000;
  online_use_guest();
  CHECK(wait_until([&] { return lines_begun > lines; }));
  online_use_guest();
  hold_ms = 0;
  CHECK(wait_until([&] { return times_asked("GET " + CATALOG) == tries + 1; }));
  down = false;
  CHECK(!wait_until([] { return online_connected() != 0; }, 1000));
  CHECK(wait_until([] { return online_connected() != 0; }, 9000) && times_asked("GET " + CATALOG) == tries + 2);

  // LooksWithoutColoursKeepTheSeats
  {
    static const DonLook plain = DON_LOOK_DEFAULT;
    const auto look = [](const char* text) {
      Json v;
      CHECK(json_parse(text, &v));
      return don_look_from(v);
    };
    DonLook l = look("{\"costume\":false,\"cos\":3,\"head\":4,\"body\":5,\"puchi\":6,\"colors\":null}");
    CHECK(!l.costume && l.cos == 3 && l.head == 4 && l.body == 5 && l.puchi == 6 && !l.paint && !l.background && !memcmp(l.color, plain.color, sizeof l.color));
    CHECK(look("{\"costume\":true,\"cos\":3,\"paint\":7}").paint == 7 && look("{\"cos\":3,\"background\":4}").background == 4 && look("{\"cos\":3}").costume);
    for (const char* bad : {"[\"#112233\",\"#445566\"]", "[\"#112233\",\"#445566\",\"#77889\"]", "[\"#112233\",\"#445566\",\"#77889g\"]", "[1,2,3]", "\"#112233\""})
      CHECK(!memcmp(look((std::string("{\"colors\":") + bad + "}").c_str()).color, plain.color, sizeof plain.color));
    // A head and a body worn apart have files of their own for number 0, which is the plain Don's; nothing else has.
    const auto dress = [](const std::string& chosen, DonDress* out) {
      Json v;
      std::string files;
      for (const char* kind : {"cos", "body", "head", "puchi", "paint", "background"})
        for (const char* id : {"0", "4"}) files += std::string(files.empty() ? "" : ",") + "{\"kind\":\"" + kind + "\",\"id\":" + id + "}";
      CHECK(json_parse("{\"look\":" + chosen + ",\"files\":[" + files + "]}", &v));
      return don_look_dress(v, [](const Json& file) { return file["kind"].text + "/" + std::to_string((int)file["id"].number); }, out);
    };
    DonDress worn;
    CHECK(dress("{\"costume\":false,\"cos\":0,\"head\":4,\"body\":0}", &worn) && !strcmp(worn.path[DON_FILE_MODEL], "body/0") && !strcmp(worn.path[DON_FILE_HEAD], "head/4"));
    CHECK(!worn.path[DON_FILE_PUCHI][0] && !worn.path[DON_FILE_PAINT][0] && !worn.path[DON_FILE_BACKGROUND][0]);
    CHECK(dress("{\"costume\":false,\"cos\":4,\"head\":0,\"body\":4}", &worn) && !strcmp(worn.path[DON_FILE_MODEL], "body/4") && !strcmp(worn.path[DON_FILE_HEAD], "head/0"));
    CHECK(dress("{\"costume\":true,\"cos\":0,\"head\":4,\"body\":4}", &worn) && !worn.path[DON_FILE_MODEL][0] && !worn.path[DON_FILE_HEAD][0]);
    CHECK(dress("{\"costume\":true,\"cos\":4,\"head\":0,\"body\":0}", &worn) && !strcmp(worn.path[DON_FILE_MODEL], "cos/4") && !worn.path[DON_FILE_HEAD][0]);
    CHECK(don_look_same(&(l = look("null")), &plain) && don_look_same(&(l = look("[]")), &plain) && !look("{\"cos\":1e300}").cos);
  }

  // a guest's play is nobody's
  CHECK(!online_submit(&one, &play));

  // ---- the game: a guest first, then signed in through the panel; a play, and the question after it
  OtpvCallbacks cb = {action, nullptr};
  game_init(&game, nullptr, nullptr, nullptr, cb);
  settle();  // the cover it opens with
  press(OTPV_BTN_CIRCLE);
  CHECK(game.login.open && !game.entry_joined);
  press(OTPV_BTN_CROSS);
  CHECK(!game.login.open && !game.entry_joined);
  // a new account: a press there asks for a code at once, and the phone has all the time it takes
  const std::string LOGOUT = "POST https://sso.ourtaiko.org/api/v1/game/account/logout";
  const auto open_at_new = [] {
    press(OTPV_BTN_CIRCLE);
    for (int i = 0; i < 5 && game.login.cursor != LOGIN_NEW; ++i) press(OTPV_BTN_RIGHT);
  };
  const auto at_new = [] { return game.login.open && game.login.stage == LOGIN_CHOOSE && game.login.cursor == LOGIN_NEW; };
  const auto code_up = [] { press(0); return game.login.stage == LOGIN_WAITING && game.login.login.state == ONLINE_LOGIN_CODE; };
  const auto asks_save = [] { press(0); return game.login.stage == LOGIN_ASK_SAVE; };
  const auto tap = [](int x, int y) {
    game_pointer(&game, OTPV_POINTER_DOWN, x, y);
    game_pointer(&game, OTPV_POINTER_UP, x, y);
  };
  open_at_new();
  phone_says([](int, NetReply* out) { not_yet(out); });
  hold_ms = 60000;
  press(OTPV_BTN_CIRCLE, 2);
  CHECK(game.login.stage == LOGIN_WAITING && game.login.login.state == ONLINE_LOGIN_ASKING && !game.login.qr.size);
  hold_ms = 0;
  CHECK(wait_until(code_up));
  {
    static QrCode page;
    CHECK(qr_encode(&page, (std::string("https://sso.ourtaiko.org/game/authorize/?code=") + game.login.login.user_code + "&lang=zh-Hans").c_str()) && game.login.qr.size == page.size && !memcmp(game.login.qr.dark, page.dark, sizeof page.dark));
  }
  // × and its button alone give it up
  for (uint32_t button : {OTPV_BTN_LEFT, OTPV_BTN_RIGHT, OTPV_BTN_UP, OTPV_BTN_DOWN, OTPV_BTN_L, OTPV_BTN_R, OTPV_BTN_LS_LEFT, OTPV_BTN_LS_RIGHT, OTPV_BTN_RS_UP, OTPV_BTN_RS_DOWN,
                          OTPV_BTN_CIRCLE, OTPV_BTN_START, OTPV_BTN_SELECT, OTPV_BTN_SQUARE, OTPV_BTN_TRI}) press(button, 2);
  tap(616, 560);   // the ring
  tap(1262, 390);  // where the box was, which is the code now
  CHECK(code_up() && game.login.cursor == LOGIN_NEW && login_state() == ONLINE_LOGIN_CODE);
  press(OTPV_BTN_CROSS);
  CHECK(at_new() && !game.login.message[0] && login_state() == ONLINE_LOGIN_IDLE);
  // the box, from wherever the cursor is, and the button
  press(OTPV_BTN_LEFT);
  CHECK(game.login.cursor == LOGIN_GUEST);
  tap(1262, 390);
  CHECK(game.login.cursor == LOGIN_NEW && wait_until(code_up));
  tap(1262, 868);
  CHECK(at_new() && login_state() == ONLINE_LOGIN_IDLE);
  // refused on the phone: it says so, and may be tried again
  phone_says([](int, NetReply* out) { out->status = 403, out->body = "{\"code\":\"DEVICE_DENIED\"}"; });
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([&] { press(0); return at_new(); }) && !strcmp(game.login.message, "已拒绝本次授权。"));
  phone_says([](int, NetReply* out) { not_yet(out); });
  press(OTPV_BTN_CIRCLE);
  CHECK(!game.login.message[0] && wait_until(code_up));
  // the scene goes, and the sign-in with it: one that waits, and then an account that was not used yet
  for (int authorized = 0; authorized < 2; ++authorized) {
    const int before = times_asked(LOGOUT);
    if (authorized) {
      open_at_new();
      phone_says(nullptr);
      press(OTPV_BTN_CIRCLE);
      CHECK(wait_until(asks_save));
    }
    game_open_room(&game);
    settle();
    CHECK(game.screen == OTPV_SCREEN_ROOM && !game.login.open && login_state() == ONLINE_LOGIN_IDLE && !online_current(&who));
    CHECK(!authorized || wait_until([&] { return times_asked(LOGOUT) == before + 1; }));
    press(OTPV_BTN_CROSS);
    settle();
    CHECK(game.screen == OTPV_SCREEN_ENTRY && !game.entry_joined && times_asked(LOGOUT) == before + authorized);
  }
  const int unused = times_asked(LOGOUT);
  open_at_new();
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until(asks_save));
  press(OTPV_BTN_RIGHT);
  CHECK(!game.login.save);
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { press(0); return game.entry_joined != 0; }) && !strcmp(game.player_name, "太鼓 \"T\""));
  // LoginPanel.Begin: who plays without being kept is on the ring too, and picked again stays signed in as before
  CHECK(online_accounts(&who, 1) == 1 && who.once && online_current(&who) && times_asked(LOGOUT) == unused);
  press(0, 160);
  press(OTPV_BTN_CROSS, 20);
  press(OTPV_BTN_CIRCLE);
  CHECK(!game.entry_joined && game.login.open && game.login.account_count == 1 && game.login.cursor == LOGIN_ACCOUNTS && game.login.accounts[0].once);
  press(OTPV_BTN_CIRCLE);
  CHECK(wait_until([] { press(0); return game.entry_joined != 0; }) && !strcmp(game.player_name, "太鼓 \"T\""));
  CHECK(online_accounts(&who, 1) == 1 && who.once && times_asked(LOGOUT) == unused);
  press(0, 160);
  press(OTPV_BTN_CIRCLE);
  settle();
  CHECK(game.screen == OTPV_SCREEN_SELECT && game.online && game.song_count == game.local_songs + 3);
  for (int i = 0; i < 9 && !(wheel_focus(&game.wheel)->kind == WHEEL_FOLDER && wheel_focus(&game.wheel)->folder == game.local_folders); ++i) press(OTPV_BTN_RIGHT, 20);
  press(OTPV_BTN_CIRCLE, 40);
  for (int i = 0; i < 30 && wheel_focus(&game.wheel)->kind != WHEEL_SONG; ++i)
    press(wheel_focus(&game.wheel)->kind == WHEEL_FOLDER ? OTPV_BTN_CIRCLE : OTPV_BTN_RIGHT, 40);
  CHECK(wheel_focus(&game.wheel)->song == game.local_songs);
  CHECK(wait_until([] { press(0); return game.preview_song == game.local_songs; }) && strstr(game.preview_path, sha("audio one").c_str()) && game.preview_start == 3);
  press(OTPV_BTN_CIRCLE, 80);
  for (int i = 0; i < 6 && game.seats[0].diff_focus != 3; ++i) press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_CIRCLE, 2);
  CHECK(wait_until([] { press(0); return game.screen == OTPV_SCREEN_LOADING; }));  // once its curtain is there
  CHECK(wait_until([] { press(0); return game.screen == OTPV_SCREEN_PLAY; }) && game.seats[0].chart.note_count == 4);
  // four presses the record has, and the play goes up from the result
  CHECK(files_in(dir + "/online/scores", ".json") == 0);
  for (int i = 0; i < 60 * 60 && game.screen == OTPV_SCREEN_PLAY; ++i)
    press(i == 60 ? OTPV_BTN_L : i == 70 ? OTPV_BTN_DOWN : i == 80 ? OTPV_BTN_CROSS : i == 90 ? OTPV_BTN_R : 0);
  CHECK(game.screen == OTPV_SCREEN_RESULT && game.seats[0].input_count == 4 && !game.seats[0].auto_used);
  CHECK(game.seats[0].input_count == 4 && game.seats[0].inputs[0].type == 0 && game.seats[0].inputs[1].type == 1 && game.seats[0].inputs[2].type == 2 && game.seats[0].inputs[3].type == 3);
  CHECK(game.seats[0].input_count == 4 && fabs(game.seats[0].inputs[3].ms - game.seats[0].inputs[0].ms - 500) < 1e-3 && wait_until([&] { return times_asked(POST) == 6; }));
  CHECK(times_asked(POST + "{\"difficultyId\":1,\"good\":" + std::to_string(game.seats[0].good) + ",\"ok\":" + std::to_string(game.seats[0].ok) + ",\"bad\":" + std::to_string(game.seats[0].bad)) == 1);
  CHECK(wait_until([] { return online_my_vote() == 0; }));
  for (int i = 0; i < 60 * 30 && !game.seats[0].res_seq.message_done; ++i) press(0);
  press(OTPV_BTN_CIRCLE);
  CHECK(game.rating.open && !game.cover);
  press(OTPV_BTN_CIRCLE);  // one that was on its way answers nothing
  CHECK(game.rating.open);
  press(0, 30);
  press(OTPV_BTN_CIRCLE);  // the first answer: good
  CHECK(!game.rating.open && wait_until([] { return times_asked("PUT https://net.ourtaiko.org/api/v2/sources/fanmade/game/charts/" + FIRST + "/vote b {\"value\":1}") == 1; }));
  settle();
  CHECK(game.screen == OTPV_SCREEN_SELECT && wheel_focus(&game.wheel)->song == game.local_songs);

  // a song that cannot be had says so and goes back
  press(0, 60);
  for (int i = 0; i < 30 && (wheel_focus(&game.wheel)->kind != WHEEL_SONG || game.songs[wheel_focus(&game.wheel)->song].online_id != THIRD); ++i) press(OTPV_BTN_RIGHT, 40);
  press(OTPV_BTN_CIRCLE, 80);
  for (int i = 0; i < 6 && game.seats[0].diff_focus != 3; ++i) press(OTPV_BTN_RIGHT);
  press(OTPV_BTN_CIRCLE, 2);
  CHECK(wait_until([] { press(0); return game.screen == OTPV_SCREEN_LOADING; }));  // once its curtain is there
  CHECK(wait_until([] { press(0); return game.loading_error >= 0; }) && !strcmp(curtain_status_text(), "无法解码音频"));
  if (failures) printf("song=%s status=%s\n", game.songs[game.sel_song].online_id, curtain_status_text());
  for (int i = 0; i < 400 && game.screen != OTPV_SCREEN_SELECT; ++i) press(0);
  settle();
  CHECK(game.screen == OTPV_SCREEN_SELECT);

  // the language changed where the player stands: every name anew, nothing asked for, and nobody moved
  {
    const int focused = game.wheel.focused, boards = game.wheel.count, song = wheel_focus(&game.wheel)->song, asked_before = times_asked("GET " + CATALOG);
    const int folder = game.local_folders + 1, selected = game.sel_song;
    struct Said { Lang lang; const char *song, *category, *local; };
    for (const Said& said : {Said{LANG_EN, "Three", "Pop", "Local"}, Said{LANG_JA, "\xF0\x9F\xA5\x81", "ポップ", "ローカル"}, Said{LANG_ZH, "中文 Three", "流行", "本地谱面"}}) {
      lang_choose(said.lang);
      press(0);
      CHECK(!strcmp(game.songs[song].title, said.song) && !strcmp(game.wheel.folders[folder].title, said.category) && !strcmp(game.folders[0].title, said.local));
      CHECK(game.wheel.focused == focused && game.wheel.count == boards && wheel_focus(&game.wheel)->song == song && game.sel_song == selected);
    }
    CHECK(game.screen == OTPV_SCREEN_SELECT && times_asked("GET " + CATALOG) == asked_before);
  }

  // the keyword's way through the caller's keyboard, and a search of the servers' songs alone
  press(0, 40);
  for (int i = 0; i < 40 && wheel_focus(&game.wheel)->kind != WHEEL_SEARCH; ++i) press(OTPV_BTN_LEFT, 10);
  press(OTPV_BTN_CIRCLE, 10);
  press(OTPV_BTN_UP);
  press(OTPV_BTN_CIRCLE);
  CHECK(typed == "asked:");
  game_typed(&game, "tWo");
  for (int i = 0; i < 9 && game.search.row != SEARCH_ROW_APPLY; ++i) press(OTPV_BTN_DOWN);
  press(OTPV_BTN_CIRCLE, 40);
  CHECK(game.searching && game.found_count == 1 && !strcmp(game.found_folders[0].title, "Fanmade (1)"));
  // and in what was found
  lang_choose(LANG_EN);
  press(0);
  CHECK(game.searching && !strcmp(game.songs[game.found_folders[0].songs[0]].title, "Two") && !strcmp(game.found_folders[0].title, "Fanmade (1)"));
  lang_choose(LANG_ZH);
  press(0);

  // the repository's stars, asked for once in ten minutes
  CHECK(online_stars() == -1);
  put_page("https://api.github.com/repos/OurTaiko/OurTaikoPlay", "{\"id\":1,\"stargazers_count\":1234}");
  online_ask_stars();
  CHECK(online_stars() == -1);  // Entry asked already, and there was no answer

  // a replay says what it was played on to a server that knows the field, and to no other: that would drop the replay
  {
    play.inputs = inputs;
    play.mines = 0;
    const std::string version = OTPV_VERSION, recorded = "{\"difficultyId\":1,\"good\":3,\"ok\":1,\"bad\":0,\"drumroll\":0,\"max_combo\":4,\"ClearStatus\":2,\"adlib\":[0,1],\"replay_data\":"
        "{\"version\":2,\"audio_offset_ms\":15,\"visual_offset_ms\":-5,\"inputs\":[[-12.25,1],[250.125,2],[500,0],[1000,3]],"
        "\"options\":{\"speed\":12,\"inverse\":false,\"display\":true,\"random\":2,\"flipped\":[1,3]}";
    const std::string plain = recorded + "}}", named = recorded + ",\"client\":{\"platform\":\"PS Vita\",\"version\":\"" + version + "\"}}}";
    const OtpvSongEntry* played[1] = {&one};
    auto relist = [&](const std::string& says) {
      std::string text = catalog_text;
      const std::string at = "\"genreFrame\":10,";
      text.replace(text.find(at), at.size(), at + says);
      put_page(CATALOG, gzip(text));
      return wait_until([] { return online_begin_task(ONLINE_TASK_LIST) != 0; }) && wait_until([&] { online_task(&task); return !task.running; });
    };
    auto sent = [&](const std::string& body, int times) {
      return online_submit(&one, &play) && wait_until([&] { return files_in(dir + "/online/scores", ".json") == 0; }) && times_asked(POST + body) == times;
    };
    const int plain_before = times_asked(POST + plain);
    CHECK(relist("\"scoreReplayClientVersion\":1,") && sent(named, 1) && times_asked(POST + plain) == plain_before);
    CHECK(online_submit_dan(1, "course2", 0, 1, played, &play) && wait_until([&] { return files_in(dir + "/online/scores", ".json") == 0; }));
    CHECK(times_asked("POST https://net.ourtaiko.org/api/v2/sources/fanmade/game/dan-results b {\"courseId\":\"course2\",\"verdict\":0,\"scores\":[" + named.substr(0, named.size() - 1) + ",\"chartHash\"") == 1);
    CHECK(relist("\"scoreReplayClientVersion\":2,") && sent(plain, plain_before + 1));  // another format, which this one does not know
    CHECK(relist("") && sent(plain, plain_before + 2) && times_asked(POST + named) == 1);

    // a remote play's score names its match, waits for a server that takes it, and never goes up without
    const std::string match(32, 'd'), queue = dir + "/online/scores";
    const std::string in_match = plain.substr(0, plain.size() - 1) + ",\"match\":{\"id\":\"" + match + "\",\"seat\":2,\"remote\":true}}";
    auto count = [&] { return files_in(queue, ".json"); };
    play.match = match.c_str();
    play.match_seat = 2;
    const int all_before = times_asked(POST);
    CHECK(!online_takes_remote(&one) && online_submit(&one, &play) && count() == 1);
    play.match = nullptr;  // the ones after it do not wait
    CHECK(online_submit(&one, &play) && wait_until([&] { return times_asked(POST) == all_before + 1; }) && wait_until([&] { return count() == 1; }) && times_asked(POST + plain) == plain_before + 3);
    for (const char* other : {"2", "true", "\"1\"", "1.5"})
      CHECK(relist(std::string("\"remoteScoreMatchVersion\":") + other + ",") && !online_takes_remote(&one) && worker_through(&one) && count() == 1);
    CHECK(times_asked(POST) == all_before + 1);
    score_status = 400;  // refused with its match: until the next catalog, and it is not set aside
    CHECK(relist("\"remoteScoreMatchVersion\":1,") && online_takes_remote(&one) && wait_until([&] { return times_asked(POST + in_match) == 1; }));
    CHECK(worker_through(&one) && count() == 1 && times_asked(POST) == all_before + 2);
    score_status = 200;
    CHECK(relist("\"remoteScoreMatchVersion\":1,") && wait_until([&] { return count() == 0; }) && times_asked(POST + in_match) == 2 && times_asked(POST) == all_before + 3);
    play.match = "no match";
    CHECK(!online_submit(&one, &play) && count() == 0);
    play.match = nullptr;
    CHECK(relist(""));
  }

  // the account centre refuses the account while it plays
  CHECK(online_current(&who) && !online_take_expired());
  expired = true;
  online_ask_vote(&one);
  CHECK(wait_until([&] { return !online_current(&who); }) && online_take_expired() && !online_take_expired());
  game_fini(&game);
  online_stop();
  expired = false;

  // a console that was never online: the plate that came with the game, without what is not in it
  const std::string away = dir + "/away";
  mkdir(away.c_str(), 0777);
  auto put_file = [](const std::string& path, const std::string& data) {
    if (FILE* out = fopen(path.c_str(), "wb")) {
      fwrite(data.data(), 1, data.size(), out);
      fclose(out);
    }
  };
  put_file(seed + "/nameplate-set.json", "{\"set\":" + pages[SITE + "/api/v2/nameplate/set"] + ",\"parts\":" + pages[SITE + "/api/v2/title/items"] + "}");
  put_file(seed + "/" + sha("composition/plates") + ".otanim", "composition/plates");
  put_file(seed + "/" + sha("composition/badges") + ".otanim", "damaged");
  down = true;
  CHECK(online_start(away.c_str(), seed.c_str(), "", "device secret"));
  plate_version = 0;
  CHECK(wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }) && plate.files[ONLINE_PLATE_PLATES] == seed + "/" + sha("composition/plates") + ".otanim" &&
        !plate.files[ONLINE_PLATE_BADGES][0] && plate.row_count == 4);
  CHECK(lists_asked() && !online_connected());
  // the servers are back and the settings ask: a player in mainland China is asked over there
  const std::string THERE = "https://otnet.sakura-bot.cn";
  {
    std::lock_guard<std::mutex> lock(site_mutex);
    pages[SITE + "/api/v2/distribution/source"] = pages[THERE + "/api/v2/distribution/source"] = "{\"mirror\":true,\"baseUrl\":\"https://mirror.example/\"}";
    for (const char* page : {"/api/v2/game/sources?parts=catalog,dans", "/api/v2/nameplate/set", "/api/v2/title/items"}) pages[THERE + page] = pages[SITE + page];
    asked.clear();
  }
  CHECK(online_line() == ONLINE_LINE_ORIGIN);
  down = false;
  CHECK(wait_until([] { return online_begin_task(ONLINE_TASK_LIST) != 0; }));
  CHECK(wait_until([&] { online_task(&task); return !task.running; }) && !strcmp(task.text, "OurTaiko Fanmade：3 首歌曲   •   OurTaiko Database：0 首歌曲"));
  lang_set(LANG_JA);
  online_task(&task);
  CHECK(!strcmp(task.text, "OurTaiko Fanmade: 3 曲   •   OurTaiko Database: 0 曲"));
  lang_set(LANG_ZH);
  CHECK(online_connected() && online_line() == ONLINE_LINE_MAINLAND && times_asked("GET " + THERE + "/api/v2/game/sources") == 1 && !times_asked("GET " + CATALOG));
  CHECK(wait_until([&] { return online_plate(0, &plate, &plate_version) != 0; }) && plate.files[ONLINE_PLATE_BADGES][0]);  // and what was missing comes
  // a line of the player's own choice, at once; automatic waits for the next list
  online_set_line(ONLINE_LINE_ORIGIN);
  CHECK(wait_until([] { return online_line() == ONLINE_LINE_ORIGIN; }));
  CHECK(online_begin_task(ONLINE_TASK_LOGIN) && wait_until([&] { online_task(&task); return !task.running; }) && !strcmp(task.text, "1P：游客（未登录）"));
  CHECK(online_begin_task(ONLINE_TASK_SIGN_OUT));
  online_task(&task);
  CHECK(!task.running && !strcmp(task.text, "1P 未登录。"));
  online_set_line(ONLINE_LINE_AUTOMATIC);
  online_stop();
  lists_race(dir + "/race", seed);
  for (const pid_t one : beside) {
    int status = -1;
    CHECK(waitpid(one, &status, 0) == one && status == 0);
  }
  printf("online_test: %d checks, %d failed\n", checks, failures);
  return failures != 0;
}
