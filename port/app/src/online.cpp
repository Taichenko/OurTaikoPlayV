#include "online.h"
#include "threads_vita.h"

#include <pthread.h>
#include <dirent.h>
#include <sys/stat.h>
#include <zlib.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#if defined(_WIN32)
#include <direct.h>
static void otpv_mkdir(const char* p) { _mkdir(p); }
#else
static void otpv_mkdir(const char* p) { mkdir(p, 0777); }
#endif

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#endif

#include "don_looks.h"
#include "json.h"
#include "net.h"
#include "online_replays.h"
#include "plate_set.h"
#include "presence.h"
#include "replay.h"
#include "site_rooms.h"
#include "stage_downloads.h"
#include "tja.hpp"

namespace {

// ServerConfig.Site and SiteLines.MainlandSite: one site at two addresses. Kept under the first whichever is used.
const char* const LINES[2] = {"https://net.ourtaiko.org", "https://otnet.sakura-bot.cn"};
const char* const SITE_NAME = "OurTaikoNET";
const char* const DISTRIBUTION = "https://distrib.ourtaiko.org/";  // Distribution.CanonicalBase
const char* const ISSUER = "https://sso.ourtaiko.org";
const char* const SERVICE = "OurTaikoNet";
const char* const DEVICE_NAME = "OurTaikoPlay 1P \xC2\xB7 PS Vita";

typedef std::unique_lock<std::mutex> Lock;

struct Account {
  std::string token, id, username, nickname, avatar;
  long long used = 0;
};

struct Resource {
  std::string path, hash, type;
  long long size = 0;
};

// What a song played once is found again by without a server (OfflineChartStore).
struct Record {
  Resource tja, audio;
  Resource lyrics, background;  // without a hash: none. `type` is the lyrics' extension.
  double offset = 0;
  struct Block {  // OnlineDifficulty: what a score of a course names; id 0 for none
    long long id = 0;
    std::string hash;
  } blocks[OTPV_MAX_COURSES];
  std::vector<OnlineBlock> sides;  // all there are, those among them; none in a file of an older version

  // What a play's score names.
  Block block_of(const OnlinePlay& play) const {
    if (play.course < 0 || play.course >= OTPV_MAX_COURSES) return Block();
    if (!play.side) return blocks[play.course];
    Block found;
    for (const OnlineBlock& b : sides)
      if (b.course == play.course && b.side == play.side) found.id = b.id, found.hash = b.hash;
    return found;
  }
};

// A play that waits for its server (PendingScoreUpload): <key>.json in the folder "scores", or
// <key>.rejected once the server will never take it.
struct Upload {
  std::string key, account, song, chart, audio;
  int server = 0;
  long long order = 0;
  long long dan = 0;  // when a 段位 attempt was made (PendingDanAttempt), whose course `song` is; 0 for a play
  std::string match;  // the remote two-player play it is one seat of (ScoreMatch), "" for none
  int match_seat = 0; // 1 1P, 2 2P
};

// The account's best on a course (OnlineScore).
struct Best {
  int score = 0, crown = 0, rank = 0, counts[4] = {};
  uint64_t key = 0;  // the course's score_key
  int side = 0;
  bool latest = true;
};

struct Listing {  // a category or a playlist
  std::string id, names[LANGUAGES];
  int genre = 0;
  std::string preset;               // its scenePreset
  std::vector<std::string> charts;  // a playlist's
  Resource cover;                   // and its picture, without a hash for none
  bool operator==(const Listing& o) const {
    return id == o.id && std::equal(names, names + LANGUAGES, o.names) && genre == o.genre && preset == o.preset && charts == o.charts &&
           cover.hash == o.cover.hash;
  }
};
typedef std::map<std::string, std::vector<Listing>> Playlists;  // by source

// A text for the player that a thread leaves here. It is put into words when it is asked for, so what was said
// before the language changed is not left in the old one.
struct Line {
  std::string plain;
  const char* text = nullptr;  // an N_() instead of `plain`, each %s of it the next of the parts
  std::vector<Line> parts;
  Line() {}
  Line(const std::string& p) : plain(p) {}
  Line(const char* marked, std::vector<Line> with) : text(marked), parts(std::move(with)) {}
  std::string now() const {
    if (!text) return plain;
    std::string out;
    size_t part = 0;
    for (const char* c = trc(text); *c; ++c)
      if (c[0] == '%' && c[1] == 's' && part < parts.size()) out += parts[part++].now(), ++c;
      else out += *c;
    return out;
  }
};
Line say(const char* marked, std::vector<Line> with = {}) { return Line(marked, std::move(with)); }

// What song select plays of a song and is here. Each has a file of its own, written over once it is the one not
// played for longest; a song that was downloaded to be played is heard from its whole music instead.
struct Excerpt {
  std::string id;     // the song's, "" while there is none
  std::string whole;  // that music, "" for the excerpt
  unsigned used = 0;
};
const int EXCERPTS = 32;  // about 180 KB each

// Wakes the threads that wait with the state's mutex held. Each has a condition of its own: where several wait for
// one, a broadcast is now and then lost (threads_vita.h), and what was asked for would lie there until something else
// is. They look again by themselves too, twice a second.
enum Waiter { WAIT_WORK, WAIT_CATALOG, WAIT_SONG, WAITERS };
thread_local Waiter waiter = WAIT_WORK;

class Wake {
 public:
  // Before the first request, which may leave no semaphores (threads_vita.h).
  void make() {
    for (int i = 0; i < WAITERS; ++i)
      if (!made_[i]) made_[i] = sync_make(nullptr, each_[i].native_handle());
  }
  void notify_all() {
    for (std::condition_variable& c : each_) c.notify_one();
  }
  // Until something was asked for or it is time to look again, but for no longer than that.
  void nap(Lock& lock, std::chrono::milliseconds most) {
    if (made_[waiter]) {
      each_[waiter].wait_for(lock, std::min(most, std::chrono::milliseconds(500)));
      return;
    }
    lock.unlock();
    usleep(SYNC_LOOK_US);
    lock.lock();
  }
  // Until `done`, or for so long; returns whether it is done.
  template <class Done> bool wait_for(Lock& lock, std::chrono::milliseconds most, Done done) {
    const auto until = std::chrono::steady_clock::now() + most;
    while (!done()) {
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now());
      if (left.count() <= 0) return false;
      nap(lock, left);
    }
    return true;
  }
  template <class Done> void wait(Lock& lock, Done done) {
    while (!wait_for(lock, std::chrono::hours(1), done)) {}
  }

 private:
  std::condition_variable each_[WAITERS];
  bool made_[WAITERS] = {};
};

struct State {
  std::mutex mutex;
  Wake wake;
  std::atomic<bool> started{false};
  std::atomic<bool> stop{false};
  pthread_t catalog_thread, work_thread, song_thread;
  std::string dir, secret;

  std::atomic<bool> mainland{false};   // SiteLines.Current
  int line = ONLINE_LINE_AUTOMATIC;    // what the settings ask for
  bool line_wanted = false, line_chosen = false;
  std::string root;                    // where the public files come from; "" until the site was asked
  std::string seed;                    // the plates that came with the game

  OnlineLibrary* library = nullptr;
  bool connected = false, list_wanted = false;
  bool presence = false;               // its thread was asked for
  enum { UP, LINE, LISTS } starting = UP;  // the first lists: the line is chosen, they are fetched
  int listed[3] = {};                  // songs, by server
  int task = ONLINE_TASK_NONE;         // the one that runs
  Line task_said;                      // OnlineTask.text

  // What the worker is to do, the first of these first.
  bool prepare_wanted = false, plate_wanted = false, stages_wanted = false, vote_ask_wanted = false, stars_wanted = false;
  bool preview_wanted = false, cover_wanted = false;  // the song thread's
  enum LoginJob { NO_LOGIN, AUTHORIZE, USE_ACCOUNT, SIGN_IN, CHECK } login_job = NO_LOGIN;
  struct {                             // a sign-in that waits for the player's phone
    std::string code;                  // the deviceCode, which is a secret; "" while none waits
    std::chrono::steady_clock::time_point poll_at, until;
    std::chrono::seconds lasts;           // the code, in all
    std::chrono::seconds interval, wait;  // between two polls: what the account centre allows, and the present one
  } approval;
  std::vector<std::pair<OtpvSongEntry, int>> votes;
  std::vector<std::string> logouts;  // tokens nobody uses any more
  OtpvSongEntry prepare_song, vote_song, preview_song, cover_song;
  std::atomic<bool> prepare_cancel{false}, preview_cancel{false}, cover_cancel{false}, picture_cancel{false}, plate_cancel{false}, login_cancel{false};

  std::vector<Upload> uploads;         // of every account, the oldest first
  std::chrono::steady_clock::time_point upload_at, bests_at;  // not before
  bool bests_wanted = false, bests_ready = false;
  std::unordered_map<std::string, Best> bests;  // by best_key, of the account that plays
  int bests_version = 0;
  Playlists own_lists;                 // that account's
  int own_version = 0;                 // another one once they are others
  int front = OTPV_MAX_LOCAL_SONGS;    // online_leave_front
  bool relist_wanted = false;          // they changed
  std::string dans[3];                 // by server: its 段位 courses as it lists them
  int dans_version = 0;
  bool names_client[3] = {};           // by server: a replay may say what it was played on
  bool takes_remote[3] = {};           // OnlineEndpoint.TakesRemoteScoreMatches
  std::set<std::string> refused_remote;  // RefusedRemoteScores: keys that wait for the next catalog
  bool dan_wanted = false;             // the course of a code
  int dan_server = 0, dan_state = 0;   // online_found_dan's
  std::string dan_code, dan_found;
  Line dan_said;                       // what went wrong instead
  std::mutex publishing;               // the song list is made of catalog.json.gz, or that file is replaced

  int stars = -1;
  std::chrono::steady_clock::time_point stars_at;  // when they were last asked for

  OnlinePrepare prepare;               // without its `status`
  Line prepare_said;
  int my_vote = ONLINE_VOTE_UNKNOWN;
  std::string vote_id;                 // the song my_vote is of
  Excerpt excerpts[EXCERPTS];
  unsigned excerpt_turn = 0;           // the last Excerpt.used
  std::map<std::string, Resource> folder_covers;  // the playlists' pictures, by hash
  std::string cover_folder;                       // the one asked for, instead of cover_song's
  std::map<std::string, std::string> pictures;    // online_picture's files by address, "" for one that is not to be had
  std::vector<std::string> pictures_wanted;       // the first is at hand
  std::map<std::string, std::string> covers;  // by song or by a playlist's hash, "" for one that has none
  OnlinePlate plates[2], plain_plates[2];  // by the side they stand on
  int plate_version = 0;
  bool plate_busy = false;             // the worker is at it
  bool plate_fresh = false;            // the set is the site's of today

  DonDress don;                        // what the player's Don wears (DonDownloads.For)
  int don_version = 0;

  struct {                             // RemotePartner: who else sits in a remote room
    std::string id;
    int side = 0, version = 0;
    bool wanted = false, asking = false, has_plate = false, has_don = false;
    OnlinePlate plate;
    DonDress don;
  } partner;

  std::vector<Account> accounts;       // those kept
  std::string accounts_text;           // as they go into their file, while accounts_unsaved
  bool accounts_unsaved = false;
  Account current;                     // token "" for a guest
  bool current_kept = false, last_guest = false, expired = false;
  std::string session;                 // the current account's, for the site
  Account login_account;               // the one a sign-in is about
  bool login_save = false;
  OnlineLogin login;                   // without its `message`
  Line login_said;
  bool settings_wanted = false;
  std::string settings_text;           // the current account's, as the site last gave them
  OnlineSettings settings;
  int settings_version = 0;
} g;

// ---------------------------------------------------------------- small helpers

std::string site() { return LINES[g.mainland]; }

void wipe(std::string* secret) {
  volatile char* at = secret->empty() ? nullptr : &(*secret)[0];
  for (size_t i = 0; i < secret->size(); ++i) at[i] = 0;
  secret->clear();
}

void note(const std::string& line) { net_log(line.c_str()); }

std::string hex(const std::string& bytes) {
  static const char DIGITS[] = "0123456789abcdef";
  std::string out;
  for (unsigned char c : bytes) { out += DIGITS[c >> 4]; out += DIGITS[c & 15]; }
  return out;
}

bool is_hex(const std::string& s, size_t length) {
  return s.size() == length && s.find_first_not_of("0123456789abcdef") == std::string::npos;
}
// It names files and goes into addresses.
bool is_id(const std::string& s) {
  if (s.empty() || s.size() > 32) return false;
  for (unsigned char c : s)
    if (!isalnum(c) && c != '-' && c != '_') return false;
  return true;
}

std::string sha256(const std::string& data) {
  NetHash hash;
  hash.add(data.data(), data.size());
  return hash.digest();
}

std::string hmac(const std::string& key, const std::string& data) {
  std::string inner(64, 0x36), outer(64, 0x5C);
  for (size_t i = 0; i < key.size() && i < 64; ++i) { inner[i] ^= key[i]; outer[i] ^= key[i]; }
  return sha256(outer + sha256(inner + data));
}

template <size_t N>
void put(char (&out)[N], const std::string& text) {
  size_t n = std::min(text.size(), N - 1);
  while (n < text.size() && n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) --n;  // no half character
  memcpy(out, text.data(), n);
  out[n] = 0;
}

std::string read_file(const std::string& path) {
  std::string out;
  if (FILE* f = fopen(path.c_str(), "rb")) {
    char buffer[4096];
    for (size_t n; (n = fread(buffer, 1, sizeof buffer, f)) > 0;) out.append(buffer, n);
    fclose(f);
  }
  return out;
}

bool replace_file(const std::string& from, const std::string& to) {
  remove(to.c_str());  // the Vita's rename does not replace
  return rename(from.c_str(), to.c_str()) == 0;
}

bool write_file(const std::string& path, const std::string& data) {
  const std::string next = path + ".tmp";
  FILE* f = fopen(next.c_str(), "wb");
  if (!f) return false;
  const bool written = fwrite(data.data(), 1, data.size(), f) == data.size();
  return (fclose(f) == 0) & written && replace_file(next, path);
}

// The copy a cut between `remove` and `rename` left behind.
void finish_replace(const std::string& path) {
  struct stat there;
  if (stat(path.c_str(), &there) != 0) rename((path + ".tmp").c_str(), path.c_str());
}

// Sleeps, unless the program ends or `cancel` is set first.
bool wait_for(double seconds, const std::atomic<bool>& cancel) {
  Lock lock(g.mutex);
  g.wake.wait_for(lock, std::chrono::milliseconds((long long)(seconds * 1000)), [&] { return g.stop.load() || cancel.load(); });
  return !g.stop && !cancel;
}

// ---------------------------------------------------------------- the song lists

struct Chart {
  OtpvSongEntry entry;
  std::string search;
  std::vector<std::string> categories;
};
struct Catalog {
  std::string id, name;
  int genre = 0;
  std::vector<Listing> categories, playlists;
  std::vector<Chart> charts;
  int dan_version = 0, replay_client_version = 0;
  double remote_match_version = 0;
  Json dans;
};

// Before "|" and the course's name: what a chart's scores are kept under, the account's as the device's.
std::string score_name(const std::string& source, const std::string& song) { return "net:" + source + ":" + song; }

const char* const COURSES[] = {"Easy", "Normal", "Hard", "Oni", "Edit"};

int course_of(const std::string& name) {
  for (int i = 0; i < 5; ++i)
    if (name == COURSES[i]) return i;
  return -1;  // Tower, Dan
}

// The keys of a LocalizedText for the interface's languages, by Lang.
const char* const LANG_KEYS[LANGUAGES] = {"en", "ja", "zh"};

int side_of_block(const Json& d) { return d["side"].text == "single" ? 0 : d["side"].text == "p1" ? 1 : 2; }

// A chart's "difficulties" as courses: for one player a course's single chart, else its 1P one
// (SeatBlocks.Reads).
void choose_blocks(const Json& list, const Json* (&chosen)[OTPV_MAX_COURSES], int (&side_of)[OTPV_MAX_COURSES]) {
  for (const Json& d : list.items) {
    const int course = course_of(d["course"].text), side = side_of_block(d);
    if (course < 0 || (chosen[course] && side_of[course] <= side)) continue;
    chosen[course] = &d;
    side_of[course] = side;
  }
}

std::vector<OnlineBlock> read_blocks(const Json& list) {
  std::vector<OnlineBlock> out;
  for (const Json& d : list.items) {
    OnlineBlock b = {};
    b.course = course_of(d["course"].text);
    b.side = side_of_block(d);
    b.level = (int)d["level"].number;
    b.id = (long long)d["id"].number;
    put(b.hash, d["chartHash"].text);
    bool twice = false;
    for (const OnlineBlock& other : out) twice |= other.course == b.course && other.side == b.side;
    if (b.course >= 0 && b.id > 0 && !twice) out.push_back(b);
  }
  return out;
}

void read_courses(const Json& list, const std::string& key, OtpvSongEntry* entry) {
  int side_of[OTPV_MAX_COURSES];
  const Json* chosen[OTPV_MAX_COURSES] = {};
  choose_blocks(list, chosen, side_of);
  entry->num_courses = 0;
  for (int course = 0; course < OTPV_MAX_COURSES; ++course) {
    if (!chosen[course]) continue;
    OtpvCourseInfo* c = &entry->courses[entry->num_courses++];
    songlib_set_course(c, course, (*chosen[course])["level"].number, (key + "|" + (*chosen[course])["course"].text).c_str());
    c->has_branch = (*chosen[course])["branching"].number != 0;
    c->side = side_of[course];
    c->block = songlib_hash((*chosen[course])["chartHash"].text);
  }
}

bool read_chart(JsonReader& in, Catalog* out) {
  Json v;
  v.type = Json::OBJECT;
  const bool read = in.object([&](const std::string& key) {
    static const char* const WANTED[] = {"id", "title", "subtitle", "maker", "titleTranslations", "subtitleTranslations", "bpm",
                                         "offset", "demoStart", "numberId", "nijiiroId", "officialId", "categoryIds", "difficulties"};
    for (const char* wanted : WANTED)
      if (key == wanted) {
        v.fields.emplace_back(key, Json());
        return in.value(&v.fields.back().second);
      }
    return in.value(nullptr);
  });
  if (!read) return false;
  const std::string& id = v["id"].text;
  if (!is_id(id)) return true;
  Chart chart;
  OtpvSongEntry* e = &chart.entry;
  memset(e, 0, sizeof *e);
  put(e->online_id, id);
  put(e->maker, v["maker"].text);
  e->bpm = v["bpm"].number;
  e->offset_sec = v["offset"].number;
  e->demo_start = v["demoStart"].number;
  e->builtin_idx = -1;
  read_courses(v["difficulties"], score_name(out->id, id), e);
  if (!e->num_courses) return true;

  // SongSearchQuery.Matches: a line each, "#" before the numbers a keyword has to equal
  std::vector<std::string> lines = {v["title"].text, v["subtitle"].text, v["maker"].text, v["officialId"].text};
  for (const char* key : {"titleTranslations", "subtitleTranslations"})
    for (const auto& text : v[key].fields) lines.push_back(text.second.text);
  for (const Json& d : v["difficulties"].items) lines.push_back(d["maker"].text);
  for (const char* key : {"numberId", "nijiiroId"})
    if (v[key].is_number() && v[key].number > 0) lines.push_back("#" + v[key].str());
  for (const std::string& line : lines) songlib_search_line(&chart.search, line);
  // OnlineTitle.In: a translation left blank is none.
  for (int which = 0; which < 2; ++which) {
    std::string names[LANGUAGES];
    for (int lang = 0; lang < LANGUAGES; ++lang) names[lang] = v[which ? "subtitleTranslations" : "titleTranslations"][LANG_KEYS[lang]].text;
    songlib_set_names(e, &chart.search, which, v[which ? "subtitle" : "title"].text, names);
  }
  for (const Json& category : v["categoryIds"].items) chart.categories.push_back(category.text);
  out->charts.push_back(std::move(chart));
  return true;
}

// OnlineResource.From: without a hash if it is none that can be fetched.
Resource checked_resource(const std::string& path, const std::string& hash, double size, const std::string& type, long long limit) {
  Resource r;
  // Distribution.ValidPath
  bool valid = !path.empty() && path.size() <= 1024 && path[0] != '/' && path.find_first_of("?#\\%:") == std::string::npos;
  for (unsigned char c : path) valid = valid && c > ' ' && c != 0x7F;
  for (size_t at = 0; valid && at <= path.size();) {
    const size_t end = std::min(path.find('/', at), path.size());
    const std::string part = path.substr(at, end - at);
    valid = !part.empty() && part != "." && part != "..";
    at = end + 1;
  }
  if (!valid || !is_hex(hash, 64) || size <= 0 || size > (double)limit) return r;
  r.path = path;
  r.hash = hash;
  r.type = type;
  r.size = (long long)size;
  return r;
}

Listing listing_of(const Json& v) {
  Listing listing;
  listing.id = v["id"].text;
  for (int lang = 0; lang < LANGUAGES; ++lang) {
    const std::string& name = v["titleTranslations"][LANG_KEYS[lang]].text;
    listing.names[lang] = songlib_blank(name) ? v["title"].text : name;
  }
  listing.genre = songlib_genre_frame(v["genre"].text.c_str());
  listing.preset = v["scenePreset"].text;
  for (const Json& id : v["chartIds"].items) listing.charts.push_back(id.str());
  // OnlinePlaylist.MaxCoverBytes
  listing.cover = checked_resource(v["songListCoverPath"].text, v["songListCoverSha256"].text, v["songListCoverSize"].number, "image/webp", 8LL << 20);
  return listing;
}

bool read_listings(JsonReader& in, std::vector<Listing>* out) {
  return in.array([&] {
    Json v;
    if (!in.value(&v)) return false;
    out->push_back(listing_of(v));
    return true;
  });
}

// OnlineClient.ReadPersonalPlaylists: an account's own of one source; with one that cannot be read, none.
std::vector<Listing> own_playlists(const Json& list) {
  std::vector<Listing> out;
  for (const Json& v : list.items) {
    Listing listing = listing_of(v);
    bool good = !listing.id.empty() && v["chartIds"].type == Json::ARRAY;
    for (const Listing& other : out) good = good && other.id != listing.id;
    if (!good) return {};
    out.push_back(std::move(listing));
  }
  return out;
}

bool read_catalogs(const std::string& path, std::vector<Catalog>* out) {
  gzFile file = gzopen(path.c_str(), "rb");
  if (!file) return false;
  JsonReader in([&](char* buffer, int size) { return g.stop ? 0 : gzread(file, buffer, (unsigned)size); });
  const bool read = in.object([&](const std::string& top) {
    if (top != "sources") return in.value(nullptr);
    return in.array([&] {
      out->emplace_back();
      Catalog* c = &out->back();
      return in.object([&](const std::string& key) {
        Json v;
        if (key == "id" || key == "name") {
          if (!in.value(&v)) return false;
          (key == "id" ? c->id : c->name) = v.text;
          return true;
        }
        if (key == "dans") return in.value(&c->dans);
        if (key != "catalog") return in.value(nullptr);
        return in.object([&](const std::string& part) {
          if (part == "charts") return in.array([&] { return read_chart(in, c); });
          if (part == "categories") return read_listings(in, &c->categories);
          if (part == "playlists") return read_listings(in, &c->playlists);
          if (part != "genreFrame" && part != "danVersion" && part != "scoreReplayClientVersion" && part != "remoteScoreMatchVersion") return in.value(nullptr);
          Json frame;
          if (!in.value(&frame)) return false;
          if (part == "danVersion") c->dan_version = (int)frame.number;
          else if (part == "scoreReplayClientVersion") c->replay_client_version = (int)frame.number;
          else if (part == "remoteScoreMatchVersion") c->remote_match_version = frame.is_number() ? frame.number : 0;
          else if (frame.number >= 0 && frame.number <= 12) c->genre = (int)frame.number;
          return true;
        });
      });
    });
  });
  gzclose(file);
  if (!read || g.stop) return false;
  for (const Catalog& c : *out)
    if (!is_id(c.id)) return false;
  return !out->empty();
}

// Which source a song's `server` is; the order never changes within a data folder's life.
int server_number(const std::string& id) { return id == "fanmade" ? 1 : id == "official" ? 2 : 0; }
const char* server_id(int number) { return number == 1 ? "fanmade" : "official"; }
const char* server_name(int number) { return number == 1 ? "OurTaiko Fanmade" : "OurTaiko Database"; }  // ServerConfig.BuiltIn

// OnlineManager.BuildFolders: a source with its categories, then its playlists.
OnlineLibrary* build_library(std::vector<Catalog>& catalogs, int front) {
  struct Folder { OtpvFolder folder; std::vector<int> songs; };
  std::vector<Folder> folders;
  size_t count = 0, text = 0, listed = 0;
  auto add = [&](const std::string* names, int genre, int parent, const std::string& preset = "") {
    Folder f = {};
    for (int lang = 0; names && lang < LANGUAGES; ++lang) put(f.folder.names[lang], names[lang]);
    songlib_name_folders(&f.folder, 1);
    f.folder.genre = genre;
    f.folder.parent = parent;
    put(f.folder.preset, preset);
    folders.push_back(f);
    return folders.size() - 1;
  };
  for (Catalog& c : catalogs) {
    if (!server_number(c.id)) { c.charts.clear(); continue; }
    count += c.charts.size();
    for (const Chart& chart : c.charts) text += chart.search.size() + 1;
  }
  OnlineLibrary* out = (OnlineLibrary*)calloc(1, sizeof *out);
  if (!out) return nullptr;
  OtpvSongEntry* const block = (OtpvSongEntry*)calloc((size_t)front + count + 1, sizeof *out->songs);  // one more: room_song's
  if (block) {
    out->front = front;
    out->songs = block + front;
  }
  out->text = (char*)malloc(text + 1);
  if (!out->songs || !out->text) { online_free_library(out); return nullptr; }

  char* pool = out->text;
  for (Catalog& c : catalogs) {
    if (c.charts.empty()) continue;
    const size_t source = add(nullptr, c.genre, -1), first = folders.size();
    put(folders[source].folder.title, c.name);
    folders[source].folder.server = server_number(c.id);
    for (const Listing& category : c.categories) {
      const size_t f = add(category.names, category.genre, (int)source, category.preset);
      folders[f].folder.server = server_number(c.id);
      if (is_id(category.id)) put(folders[f].folder.category, category.id);  // whole, or it would ask for another
    }
    std::vector<std::pair<std::string, int>> places;  // of each id
    for (Chart& chart : c.charts) {
      const int at = out->song_count++;
      OtpvSongEntry* e = &out->songs[at];
      *e = chart.entry;
      e->server = server_number(c.id);
      memcpy(pool, chart.search.c_str(), chart.search.size() + 1);
      e->search = pool;
      pool += chart.search.size() + 1;
      places.emplace_back(e->online_id, at);
      e->folder = (int)source;
      for (size_t k = 0; k < c.categories.size(); ++k) {
        if (std::find(chart.categories.begin(), chart.categories.end(), c.categories[k].id) == chart.categories.end()) continue;
        folders[first + k].songs.push_back(at);
        if (e->folder == (int)source) e->folder = (int)(first + k);
      }
      if (e->folder == (int)source) folders[source].songs.push_back(at);
      const OtpvFolder& home = folders[(size_t)e->folder].folder;
      e->genre_frame = home.genre;
      put(e->genre, home.title);
    }
    std::sort(places.begin(), places.end());
    for (const Listing& playlist : c.playlists) {
      const size_t f = add(playlist.names, playlist.genre, (int)source, playlist.preset);
      folders[f].folder.playlist = 1;
      folders[f].folder.server = server_number(c.id);
      put(folders[f].folder.cover, playlist.cover.hash);
      for (const std::string& id : playlist.charts) {
        const auto found = std::lower_bound(places.begin(), places.end(), std::make_pair(id, 0));
        std::vector<int>& songs = folders[f].songs;
        if (found != places.end() && found->first == id && std::find(songs.begin(), songs.end(), found->second) == songs.end())
          songs.push_back(found->second);
      }
    }
  }
  // Folders with nothing in them are left out; a source always has something somewhere.
  std::vector<int> place(folders.size(), -1);
  std::vector<const Folder*> kept;
  for (size_t f = 0; f < folders.size(); ++f) {
    if (folders[f].folder.parent >= 0 && folders[f].songs.empty()) continue;
    place[f] = (int)kept.size();
    kept.push_back(&folders[f]);
    listed += folders[f].songs.size();
  }
  out->folders = (OtpvFolder*)calloc(kept.size() + 1, sizeof *out->folders);
  out->lists = (int*)malloc(sizeof(int) * (listed + 1));
  if (!out->folders || !out->lists) { online_free_library(out); return nullptr; }
  int* list = out->lists;
  for (const Folder* f : kept) {
    OtpvFolder* to = &out->folders[out->folder_count++];
    *to = f->folder;
    if (to->parent >= 0) to->parent = place[(size_t)to->parent];
    to->songs = list;
    to->song_count = (int)f->songs.size();
    std::copy(f->songs.begin(), f->songs.end(), list);
    list += f->songs.size();
  }
  for (int i = 0; i < out->song_count; ++i) out->songs[i].folder = place[(size_t)out->songs[i].folder];
  out->lang = lang_now();
  songlib_name_songs(out->songs, out->song_count);
  songlib_name_folders(out->folders, out->folder_count);
  if (out->lang != lang_now()) out->lang = -1;  // changed right now: some of each
  if (!songlib_index_scores(out->songs, out->song_count, &out->index)) { online_free_library(out); return nullptr; }
  return out;
}

// With `publishing` held. OnlineClient.Playlists: the account's own come before the catalog's.
bool publish_catalog(const std::string& path) {
  std::vector<Catalog> catalogs;
  if (!read_catalogs(path, &catalogs)) return false;
  // Its text is made before the lock is taken: the game's thread wants that several times a frame.
  std::map<int, std::string> dans;
  for (Catalog& c : catalogs) {
    if (server_number(c.id)) dans[server_number(c.id)] = c.dan_version == 1 ? json_text(c.dans) : "";
    c.dans = Json();
  }
  for (;;) {
    int own_version, front;
    std::vector<size_t> own_count;
    {
      Lock lock(g.mutex);
      g.relist_wanted = false;
      own_version = g.own_version;
      front = g.front;
      g.names_client[1] = g.names_client[2] = g.takes_remote[1] = g.takes_remote[2] = false;
      for (Catalog& c : catalogs) {
        const int server = server_number(c.id);
        if (server) g.names_client[server] = c.replay_client_version == 1;
        if (server) g.takes_remote[server] = c.remote_match_version == 1;
        const auto own = g.own_lists.find(c.id);
        own_count.push_back(own == g.own_lists.end() ? 0 : own->second.size());
        if (own != g.own_lists.end()) c.playlists.insert(c.playlists.begin(), own->second.begin(), own->second.end());
        for (const Listing& playlist : c.playlists)
          if (!playlist.cover.hash.empty()) g.folder_covers[playlist.cover.hash] = playlist.cover;
      }
    }
    OnlineLibrary* library = build_library(catalogs, front);
    if (!library || !library->song_count) {
      online_free_library(library);
      return false;
    }
    int listed[3] = {};
    for (int i = 0; i < library->song_count; ++i) ++listed[library->songs[i].server == 1 ? 1 : 2];
    Lock lock(g.mutex);
    if (own_version != g.own_version && !g.stop) {  // somebody else plays by now: their lists, not the last one's
      lock.unlock();
      online_free_library(library);
      for (size_t i = 0; i < catalogs.size(); ++i)
        catalogs[i].playlists.erase(catalogs[i].playlists.begin(), catalogs[i].playlists.begin() + (long)own_count[i]);
      continue;
    }
    std::copy(listed, listed + 3, g.listed);
    for (auto& d : dans) g.dans[d.first].swap(d.second);
    ++g.dans_version;
    std::swap(library, g.library);
    lock.unlock();
    online_free_library(library);
    return true;
  }
}

std::string hash_of_file(const std::string& path) {
  NetHash hash;
  if (FILE* f = fopen(path.c_str(), "rb")) {
    std::vector<char> buffer(65536);
    for (size_t n; (n = fread(buffer.data(), 1, buffer.size(), f)) > 0;) hash.add(buffer.data(), n);
    fclose(f);
  }
  return hash.digest();
}

// ---------------------------------------------------------------- the site

enum Outcome { OK, REFUSED, OFFLINE };  // an answer that is not 2xx, and none at all

std::string no_answer(const NetReply& reply) { return reply.body.empty() ? "no answer" : reply.body; }

struct Answer {
  Outcome outcome = OFFLINE;
  int status = 0, retry_after = 0;
  Json json;
  std::string error;  // of one that is not OK
};

Answer call(NetClient& net, const NetRequest& request, const std::atomic<bool>& cancel) {
  NetReply reply = net.send(request, cancel);
  Answer out;
  out.status = reply.status;
  out.retry_after = reply.retry_after;
  out.error = reply.status ? "HTTP " + std::to_string(reply.status) : no_answer(reply);
  if (!reply.status) return out;
  const bool parsed = json_parse(reply.body, &out.json) || request.sink;
  if (request.method == "POST") wipe(&reply.body);  // tokens, sessions and codes come this way
  out.outcome = reply.status >= 200 && reply.status < 300 && parsed ? OK : REFUSED;
  return out;
}

Answer call(NetClient& net, const std::string& url, const std::atomic<bool>& cancel, const char* method = "GET",
            const std::string& body = "", const std::string& bearer = "") {
  NetRequest request;
  request.url = url;
  request.method = method;
  request.body = body;
  request.bearer = bearer;
  return call(net, request, cancel);
}

// ServerConfig.Address: a source's own calls are under its name on the site.
std::string source_url(int server) { return site() + "/api/v2/sources/" + server_id(server); }

std::string chart_url(const OtpvSongEntry& song) { return source_url(song.server) + "/charts/" + song.online_id; }

Resource read_resource(const Json& v, long long limit, const char* where = "path") {
  return checked_resource(v[where].text, v["sha256"].text, v["size"].number, v["contentType"].text, limit);
}

// NetRequest.keep_on for what song select shows and plays. The focus moves on faster than files come. Were each
// given up, the connection would go with it, and the next song's would begin with a handshake, which takes the
// console longer than the rest of a small file: it would be given up as well, and so on, and none would ever come.
// `most_ms`: what the next song waits for it at most.
const int FINISH_SOUND_MS = 1500, FINISH_COVER_MS = 400;
std::function<bool(long long)> finish_little(long long size, int most_ms) {
  auto until = std::make_shared<std::chrono::steady_clock::time_point>();
  return [size, most_ms, until](long long got) {
    if (g.stop || size - got > (384 << 10)) return false;
    const auto now = std::chrono::steady_clock::now();
    if (*until == std::chrono::steady_clock::time_point()) *until = now + std::chrono::milliseconds(most_ms);
    return now < *until;
  };
}

// Both the excerpt and the cover ask for a song's; the last answer is kept, unless it is to be asked `again`.
Json resources_of(NetClient& net, const OtpvSongEntry& song, const std::atomic<bool>& cancel, bool again = false) {
  static std::string of;
  static Json files;
  if (of == song.online_id && !again) return files;
  NetRequest request;
  request.url = chart_url(song) + "/resources";
  request.keep_on = finish_little(0, FINISH_SOUND_MS);
  const Answer listed = call(net, request, cancel);
  if (listed.outcome != OK || listed.json["chartId"].text != song.online_id) return Json();
  of = song.online_id;
  return files = listed.json["resources"];
}

// Distribution.AnswerAsync: one question to the site at `address`, which root this player's files come from.
bool ask_root(NetClient& net, const std::string& address, const std::atomic<bool>& cancel, std::string* root, bool* mirror) {
  NetRequest request;
  request.url = address + "/api/v2/distribution/source";
  request.timeout_sec = 10;
  request.limit = 16 * 1024;
  const Answer answer = call(net, request, cancel);
  if (answer.outcome != OK) return false;
  const std::string& base = answer.json["baseUrl"].text;
  const bool good = base.compare(0, 8, "https://") == 0 && base.back() == '/' && base.find_first_of("?#@") == std::string::npos;
  *root = good ? base : DISTRIBUTION;
  *mirror = good && answer.json["mirror"].type == Json::BOOL && answer.json["mirror"].number != 0;
  return true;
}

// Distribution.RootAsync, asked once on the line in use.
std::string distribution_root(NetClient& net, const std::atomic<bool>& cancel) {
  bool mainland, mirror;
  {
    Lock lock(g.mutex);
    if (!g.root.empty()) return g.root;
    mainland = g.mainland;
  }
  std::string root;
  if (!ask_root(net, LINES[mainland], cancel, &root, &mirror)) return DISTRIBUTION;
  Lock lock(g.mutex);
  if (g.mainland == mainland) g.root = root;
  return root;
}

// ---------------------------------------------------------------- the server line and the song list

bool start_thread(pthread_t* thread, void* (*run)(void*), void* user = nullptr) {
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, 512 * 1024);  // TLS and the JSON reader want more than the default
  const bool started = pthread_create(thread, &attr, run, user) == 0;
  pthread_attr_destroy(&attr);
  return started;
}

// SiteLines.Use, with the mutex held.
void use_line(bool mainland) {
  if (g.mainland == mainland) return;
  g.mainland = mainland;
  g.root.clear();  // the other line may not have answered: asked again on this one
}

struct LineAsker {
  std::string address;
  pthread_t thread;
  bool running = false;
  std::atomic<bool> cancel{false};
  bool done = false, good = false, mirror = false;  // these with the mutex held
  std::string root;
} askers[2];

void* ask_line(void* user) {
  LineAsker& a = *(LineAsker*)user;
  thread_be(PRIORITY_COVERS + 5, CORE_HELPERS);
  std::string root;
  bool mirror = false, good;
  {
    NetClient net;
    good = ask_root(net, a.address, a.cancel, &root, &mirror);
  }
  Lock lock(g.mutex);
  a.root = root;
  a.mirror = mirror;
  a.good = good;
  a.done = true;
  g.wake.notify_all();
  return nullptr;
}

void join_askers() {
  for (LineAsker& a : askers) {
    a.cancel = true;
    if (a.running) pthread_join(a.thread, nullptr);
    a.running = false;
  }
}

// SiteLines.ChooseAsync, PickAsync: the line the player set; by themselves both are asked at once where the
// player is, as the one that can be reached is not known before. A player in mainland China gets the line
// there and any other the origin, or the other one when that does not answer within three seconds of it.
void choose_line() {
  int wish;
  {
    Lock lock(g.mutex);
    wish = g.line;
    g.line_wanted = false;
  }
  if (wish == ONLINE_LINE_AUTOMATIC) {
    join_askers();
    for (int i = 0; i < 2; ++i) {
      LineAsker& a = askers[i];
      a.address = LINES[i];
      a.cancel = false;
      a.done = a.good = false;
      a.running = start_thread(&a.thread, ask_line, &a);
      if (!a.running) a.done = true;
    }
    Lock lock(g.mutex);
    auto changed = [] { return g.stop.load() || g.line_wanted; };
    g.wake.wait(lock, [&] { return changed() || askers[0].done || askers[1].done; });
    int first = askers[0].done ? 0 : 1;
    if (!askers[first].good) {
      first = 1 - first;
      g.wake.wait(lock, [&] { return changed() || askers[first].done; });
    }
    if (askers[first].done && askers[first].good) {
      const int wanted = askers[first].mirror ? 1 : 0;
      if (wanted != first) {
        g.wake.wait_for(lock, std::chrono::seconds(3), [&] { return changed() || askers[wanted].done; });
        if (askers[wanted].done && askers[wanted].good) first = wanted;
      }
      if (!changed()) {
        use_line(first == 1);
        g.root = askers[first].root;
      }
    }
    const bool none = !(askers[first].done && askers[first].good) && !changed();
    for (LineAsker& a : askers) a.cancel = true;  // the line not waited for need not go on
    lock.unlock();  // what is said may wait for others, and the game's thread would wait along
    if (none) note("online: no server line answered");
  }
  Lock lock(g.mutex);
  if (wish != ONLINE_LINE_AUTOMATIC) use_line(wish == ONLINE_LINE_MAINLAND);
  if (!g.line_chosen) g.plate_wanted = true;
  g.line_chosen = true;
  g.wake.notify_all();
  const bool mainland = g.mainland;
  lock.unlock();
  note(std::string("online: asking ") + (mainland ? "the mainland line" : "the origin line"));
}

// Said in more than one place.
const char* const CHOOSING_LINE = N_("正在选择服务器线路…");
const char* const LOADING_LISTS = N_("正在加载歌曲列表 (1 / 1)：%s…");
const char* const CHECKING_ACCOUNT = N_("正在检查 1P 的 OurTaiko 账号…");
const char* const CHECKING_SERVER = N_("正在检查服务器…");
const char* const DOWNLOAD_FAILED = N_("下载失败");

// With the mutex held: what a row of the settings page shows of its action, or how it went.
void show_task(int task, const Line& text, bool running) {
  if (g.task != task) return;
  if (!running) g.task = ONLINE_TASK_NONE;
  g.task_said = text;
}

// OnlineManager.Item
Line item(const std::string& who, const Line& what) { return say(N_("%s：%s"), {who, what}); }
Line songs_of(int server) { return item(server_name(server), say(N_("%s 首歌曲"), {std::to_string(g.listed[server])})); }
Line failed(const std::string& error) { return say(N_("失败（%s）"), {error}); }

// OnlineClient.LoadSiteAsync. Returns "" when the lists are the site's, else what went wrong.
std::string fetch_catalog(NetClient& net, const std::string& path, bool had) {
  const std::string next = path + ".tmp";
  FILE* file = fopen(next.c_str(), "wb");
  if (!file) return "no file";
  size_t size = 0;
  NetRequest request;
  request.url = site() + "/api/v2/game/sources?parts=catalog,dans";
  request.timeout_sec = 120;
  request.gzip_as_is = true;
  request.sink = [&](const char* data, size_t n) { return (size += n) <= (32u << 20) && fwrite(data, 1, n, file) == n; };
  const NetReply reply = net.send(request, g.stop);
  const bool written = fclose(file) == 0;
  if (reply.status == 200 && written) {
    Lock publishing(g.publishing);
    const bool same = had && hash_of_file(next) == hash_of_file(path);
    if (same || publish_catalog(next)) {
      if (same) remove(next.c_str());
      else replace_file(next, path);
      return "";
    }
  }
  remove(next.c_str());
  return reply.status == 200 ? "API_JSON_INVALID" : reply.status ? "HTTP " + std::to_string(reply.status) : no_answer(reply);
}

// With the mutex held. Somebody is about to play and the lists never came: they are asked for now, not when the wait
// between two tries is over. Where a try runs already it may be too early for the site: if it fails, the next one
// follows soon, but not again and again (catalog_main).
void ask_lists() {
  if (g.connected) return;
  g.list_wanted = true;
  g.wake.notify_all();
}

// OnlineManager.LoadSongListAsync at the start and whenever the settings or ask_lists ask for it. While the site
// cannot be reached it is asked again by itself, ever less often.
void* catalog_main(void*) {
  thread_be(PRIORITY_COVERS + 5, CORE_HELPERS);
  waiter = WAIT_CATALOG;
  const std::string path = g.dir + "/catalog.json.gz";
  Lock publishing(g.publishing);
  finish_replace(path);
  bool had = publish_catalog(path);
  publishing.unlock();
  NetClient net;
  double wait = 0;       // seconds until the next try
  bool hurried = false;  // one came soon, and no whole wait has passed since
  while (!g.stop) {
    {
      Lock lock(g.mutex);
      if (g.list_wanted) wait = 0;
      g.list_wanted = false;  // from here on it says that somebody asked during this try
    }
    choose_line();
    {
      Lock lock(g.mutex);
      if (g.starting != State::UP) g.starting = State::LISTS;
      show_task(ONLINE_TASK_LIST, say(LOADING_LISTS, {std::string(SITE_NAME)}), true);
    }
    const std::string error = fetch_catalog(net, path, had);
    had = had || error.empty();
    Lock lock(g.mutex);
    if (error.empty()) {
      g.connected = true;
      if (!g.plate_fresh) g.plate_wanted = true;
      g.stages_wanted = !stage::has_index();
      g.refused_remote.clear();
      if (g.takes_remote[1] || g.takes_remote[2]) g.upload_at = std::chrono::steady_clock::now();  // a remote play's score may go up now
    }
    g.starting = State::UP;
    show_task(ONLINE_TASK_LIST,
              error.empty() ? say("%s   •   %s", {songs_of(1), songs_of(2)}) : item(SITE_NAME, failed(error)), false);
    // Soon only once until 30 s or more have passed in peace, however often somebody asks meanwhile.
    const bool soon = g.list_wanted && !hurried;
    wait = soon ? 5 : g.list_wanted || wait < 30 ? 30 : std::min(wait * 2, 600.0);
    hurried = hurried || soon;
    g.list_wanted = false;
    const std::string said = error.empty() ? "online: " + std::to_string(g.listed[1]) + " and " + std::to_string(g.listed[2]) + " songs"
                                           : "online: no song lists: " + error + (g.connected ? "" : "; asked again in " + std::to_string((int)wait) + " s");
    g.wake.notify_all();
    lock.unlock();
    note(said);
    lock.lock();
    // The settings may ask in the meantime: for another line alone, or for the lists.
    for (;;) {
      auto asked = [] { return g.stop.load() || g.list_wanted || g.line_wanted; };
      if (g.connected) g.wake.wait(lock, asked);
      else if (!g.wake.wait_for(lock, std::chrono::milliseconds((long long)(wait * 1000)), asked) && wait >= 30) hurried = false;
      if (g.stop || g.list_wanted || !g.line_wanted || !g.connected) break;
      lock.unlock();
      choose_line();
      lock.lock();
    }
  }
  join_askers();
  return nullptr;
}

typedef std::function<void(const Line&)> Report;

std::string bytes_text(double n) {
  char out[24];
  if (n >= 1024 * 1024) snprintf(out, sizeof out, "%.1f MB", n / (1024 * 1024));
  else snprintf(out, sizeof out, "%.0f KB", n / 1024);
  return out;
}

bool file_is(const std::string& path, const Resource& r) {
  struct stat there;
  return stat(path.c_str(), &there) == 0 && (!r.size || there.st_size == r.size) && hex(hash_of_file(path)) == r.hash;
}

// EnsureObjectAsync, DownloadAsync: the file is checked for its size (0 for one not known) and hash, here
// already or not. With `finish_ms`, one that is nearly here comes even if it is cancelled.
// Returns 0 when it is there, else the HTTP status, or -1 for anything else that went wrong.
int fetch_file(NetClient& net, const Resource& r, const std::string& path, const std::atomic<bool>& cancel, const Report& report,
               int finish_ms = 0, const std::function<void(long long)>& on_bytes = nullptr) {
  report(say(N_("校验中")));
  if (file_is(path, r)) {
    report(say(N_("已缓存")));
    return 0;
  }
  // Song select's cover and the background of the song being prepared may be one file, on two threads.
  const std::string root = distribution_root(net, cancel), next = path + (finish_ms ? ".song" : ".part");
  int failure = -1;
  for (int from = 0; from < (root == DISTRIBUTION ? 1 : 2) && !cancel; ++from) {
    FILE* file = fopen(next.c_str(), "wb");
    if (!file) return -1;
    setvbuf(file, nullptr, _IOFBF, 65536);
    NetHash hash;
    long long got = 0;
    int shown = -1;
    NetRequest request;
    request.url = (from ? std::string(DISTRIBUTION) : root) + r.path;
    request.timeout_sec = 120;
    if (finish_ms) request.keep_on = finish_little(r.size, finish_ms);
    request.sink = [&](const char* data, size_t n) {
      got += (long long)n;
      if (got > (r.size ? r.size : 8LL << 20) || fwrite(data, 1, n, file) != n) return false;
      hash.add(data, n);
      if (on_bytes) on_bytes(got);
      const int percent = r.size ? (int)(got * 100 / r.size) : shown;
      if (percent != shown) {
        shown = percent;
        report(std::to_string(percent) + "% (" + bytes_text((double)got) + "/" + bytes_text((double)r.size) + ")");
      }
      return true;
    };
    const NetReply reply = net.send(request, cancel);
    const bool written = fclose(file) == 0;
    if (reply.status == 200 && written && (!r.size || got == r.size) && hex(hash.digest()) == r.hash && replace_file(next, path)) {
      report(say(NC_("file", "完成")));
      return 0;
    }
    remove(next.c_str());
    failure = reply.status && reply.status != 200 ? reply.status : reply.timed_out ? 500 : -1;
  }
  return failure;
}

std::string object_path(const Resource& r, const std::string& extension) { return g.dir + "/" + r.hash + extension; }
std::string audio_path(const Resource& r) { return object_path(r, r.type == "audio/mpeg" ? ".mp3" : ".ogg"); }

// LyricFile.FormatExtension: "" for one that is not read.
std::string lyric_extension(const std::string& format) {
  std::string e;
  for (char c : format) if (c > ' ' && (c != '.' || !e.empty())) e += (char)std::tolower((unsigned char)c);
  return e == "lrc" || e == "srt" || e == "vtt" || e == "ass" || e == "ssa" ? "." + e : "";
}
std::string record_path(const OtpvSongEntry& song) {
  return g.dir + "/" + server_id(song.server) + "-" + song.online_id + ".json";
}

bool read_record(const OtpvSongEntry& song, Record* out) {
  Json v;
  if (!json_parse(read_file(record_path(song)), &v)) return false;
  static const char* const NAMES[4] = {"tja", "audio", "lyrics", "background"};
  Resource* const parts[4] = {&out->tja, &out->audio, &out->lyrics, &out->background};
  for (int i = 0; i < 4; ++i) {
    const Json& from = v[NAMES[i]];
    Resource& to = *parts[i];
    to.hash = from["sha256"].text;
    to.type = from["contentType"].text;
    to.size = (long long)from["size"].number;
    if (is_hex(to.hash, 64)) continue;
    if (i < 2) return false;
    to = Resource();
  }
  if (out->lyrics.type != lyric_extension(out->lyrics.type)) out->lyrics = Resource();
  out->offset = v["offset"].number;
  for (int i = 0; i < OTPV_MAX_COURSES && i < (int)v["blocks"].items.size(); ++i) {
    out->blocks[i].id = (long long)v["blocks"].items[(size_t)i]["id"].number;
    out->blocks[i].hash = v["blocks"].items[(size_t)i]["chartHash"].text;
  }
  out->sides = read_blocks(v["sides"]);
  return true;
}

void write_record(const OtpvSongEntry& song, const Record& r) {
  char offset[40];
  snprintf(offset, sizeof offset, "%.17g", r.offset);
  auto part = [](const Resource& from) {
    return "{\"sha256\":" + json_quote(from.hash) + ",\"size\":" + std::to_string(from.size) + ",\"contentType\":" + json_quote(from.type) + "}";
  };
  std::string blocks;
  for (const Record::Block& b : r.blocks)
    blocks += (blocks.empty() ? "{\"id\":" : ",{\"id\":") + std::to_string(b.id) + ",\"chartHash\":" + json_quote(b.hash) + "}";
  static const char* const SIDES[] = {"single", "p1", "p2"};
  std::string sides;
  for (const OnlineBlock& b : r.sides)
    sides += (sides.empty() ? "{\"course\":\"" : ",{\"course\":\"") + std::string(COURSES[b.course]) + "\",\"side\":\"" + SIDES[b.side] + "\",\"id\":" +
             std::to_string(b.id) + ",\"level\":" + std::to_string(b.level) + ",\"chartHash\":" + json_quote(b.hash) + "}";
  write_file(record_path(song), std::string("{\"offset\":") + offset + ",\"blocks\":[" + blocks + "],\"sides\":[" + sides + "]" + ",\"tja\":" + part(r.tja) + ",\"audio\":" + part(r.audio) +
                                    (r.lyrics.hash.empty() ? "" : ",\"lyrics\":" + part(r.lyrics)) +
                                    (r.background.hash.empty() ? "" : ",\"background\":" + part(r.background)) + "}");
}

// OnlineClient.PrepareAsync.
void prepare(NetClient& net, const OtpvSongEntry& song) {
  const std::atomic<bool>& cancel = g.prepare_cancel;
  auto show = [](int state, const Line& text) {
    Lock lock(g.mutex);
    if (g.prepare_wanted) return;  // another song is asked for by now, and g.prepare is about that one
    g.prepare.state = state;
    g.prepare_said = text;
  };
  bool connected;
  {
    Lock lock(g.mutex);
    connected = g.connected;
  }
  // Before the lists came from the servers a song kept here plays as it is; any other is asked for.
  Record r;
  bool ready = false, offline = !connected && read_record(song, &r);
  Line error = say(DOWNLOAD_FAILED);
  for (int attempt = 0; !offline && attempt < 2 && !ready && !cancel; ++attempt) {
    show(0, say(CHECKING_SERVER));
    const Answer chart = call(net, chart_url(song) + "?by=id", cancel);
    const Answer listed = chart.outcome == OK ? call(net, chart_url(song) + "/resources", cancel) : chart;
    if (listed.outcome == OFFLINE) { offline = true; break; }
    if (listed.outcome == REFUSED) continue;
    if (chart.json["id"].text != song.online_id || listed.json["chartId"].text != song.online_id) break;
    const Json& files = listed.json["resources"];
    r.tja = read_resource(files["tja"], 4LL << 20);
    r.audio = read_resource(files["audio"], 256LL << 20);
    r.offset = chart.json["offset"].number;
    const Json* chosen[OTPV_MAX_COURSES] = {};
    int side_of[OTPV_MAX_COURSES];
    choose_blocks(chart.json["difficulties"], chosen, side_of);
    for (int i = 0; i < OTPV_MAX_COURSES; ++i) {
      r.blocks[i] = Record::Block();
      if (!chosen[i]) continue;
      r.blocks[i].id = (long long)(*chosen[i])["id"].number;
      r.blocks[i].hash = (*chosen[i])["chartHash"].text;
    }
    r.sides = read_blocks(chart.json["difficulties"]);
    if (r.tja.hash.empty() || r.audio.hash.empty()) break;
    if (r.audio.hash != chart.json["audioHash"].text) continue;  // CHART_UPDATING
    if (r.audio.type != "audio/ogg" && r.audio.type != "audio/mpeg") {
      error = say(N_("无法解码音频"));
      break;
    }
    Line states[2] = {say(N_("等待中")), say(N_("等待中"))};
    int failure = 0;
    for (int i = 0; i < 2 && !failure; ++i)
      failure = fetch_file(net, i ? r.audio : r.tja, i ? audio_path(r.audio) : object_path(r.tja, ".tja"), cancel,
                           [&](const Line& text) {
                             states[i] = text;
                             show(0, say(N_("谱面 %s　音频 %s"), {states[0], states[1]}));
                           });
    if (!failure) {
      // The song plays without either of these.
      r.lyrics = read_resource(files["lyrics"], 1LL << 20);
      const std::string extension = lyric_extension(files["lyrics"]["format"].text);
      const size_t dot = r.lyrics.path.find_last_of("./");
      r.lyrics.type = !extension.empty() ? extension : dot != std::string::npos ? lyric_extension(r.lyrics.path.substr(dot)) : "";
      if (r.lyrics.type.empty()) r.lyrics = Resource();
      r.background = read_resource(files["bgimage"], 8LL << 20);
      if (r.background.type != "image/webp") r.background = Resource();
      const Report quiet = [](const Line&) {};
      if (!r.lyrics.hash.empty()) fetch_file(net, r.lyrics, object_path(r.lyrics, r.lyrics.type), cancel, quiet);
      if (!r.background.hash.empty()) fetch_file(net, r.background, object_path(r.background, ".webp"), cancel, quiet);
      write_record(song, r);
      ready = true;
    } else if (failure != 403 && failure != 404 && failure < 500) {
      break;
    }
  }
  // Without the servers, a song that was here before plays from its files.
  if (offline && !cancel && read_record(song, &r)) {
    show(0, say(N_("正在准备谱面…")));
    ready = file_is(object_path(r.tja, ".tja"), r.tja) && file_is(audio_path(r.audio), r.audio);
  }
  std::string lyrics, background;
  if (ready && !r.lyrics.hash.empty() && file_is(object_path(r.lyrics, r.lyrics.type), r.lyrics)) lyrics = object_path(r.lyrics, r.lyrics.type);
  if (ready && !r.background.hash.empty() && file_is(object_path(r.background, ".webp"), r.background)) background = object_path(r.background, ".webp");
  Lock lock(g.mutex);
  if (g.prepare_wanted) return;
  if (ready && !cancel) {
    put(g.prepare.tja_path, object_path(r.tja, ".tja"));
    put(g.prepare.ogg_path, audio_path(r.audio));
    put(g.prepare.lyrics_path, lyrics);
    put(g.prepare.background_path, background);
    g.prepare_said = say(N_("正在加载音频…"));
    g.prepare.offset_sec = r.offset;
    put(g.prepare.audio_hash, r.audio.hash);
  } else {
    g.prepare_said = error;
  }
  g.prepare.state = ready && !cancel ? 1 : -1;
}

std::string excerpt_path(const Excerpt* e) {
  return e->whole.empty() ? g.dir + "/preview" + std::to_string(e - g.excerpts) + ".ogg" : e->whole;
}

// With the mutex held; NULL when it is not here.
Excerpt* find_excerpt(const char* id) {
  for (Excerpt& e : g.excerpts) if (e.id == id) return &e;
  return nullptr;
}

// The one not played for longest, to be made another; never the one playing.
Excerpt* free_excerpt() {
  Lock lock(g.mutex);
  Excerpt* to = &g.excerpts[0];
  for (Excerpt& e : g.excerpts) if (e.used < to->used) to = &e;
  *to = Excerpt();
  return to;
}

void put_excerpt(Excerpt* to, const OtpvSongEntry& song, const std::string& whole = "") {
  Lock lock(g.mutex);
  to->whole = whole;
  to->id = song.online_id;
  to->used = ++g.excerpt_turn;
}

// OnlineClient.Preview: the resources' own excerpt. Upstream never takes the whole music for it; here a song that is
// on the memory card already costs no connection, and is heard without the servers as well.
void preview(NetClient& net, const OtpvSongEntry& song) {
  const std::atomic<bool>& cancel = g.preview_cancel;
  const auto began = std::chrono::steady_clock::now();
  int failure = 0;
  {
    Lock lock(g.mutex);
    if (find_excerpt(song.online_id)) return;  // it came after all, while the focus was elsewhere
  }
  Record had;
  struct stat there;
  // Whether it is what it should be is for prepare() to see: reading all of it takes long.
  if (read_record(song, &had) && stat(audio_path(had.audio).c_str(), &there) == 0 && there.st_size == had.audio.size) {
    put_excerpt(free_excerpt(), song, audio_path(had.audio));
    return;
  }
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (attempt && !wait_for(1, cancel)) return;
    const Json files = resources_of(net, song, cancel, attempt > 0);
    if (cancel) return;
    if (files.type != Json::OBJECT) continue;
    const Resource r = read_resource(files["preview"], 32LL << 20);
    if (r.hash.empty() || r.type != "audio/ogg") {
      net_log(("online: there is no excerpt of " + std::string(song.online_id)).c_str());
      return;
    }
    Excerpt* const to = free_excerpt();
    failure = fetch_file(net, r, excerpt_path(to), cancel, [](const Line&) {}, FINISH_SOUND_MS);
    if (!failure) {
      put_excerpt(to, song);
      const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began);
      net_log(("online: an excerpt of " + std::to_string(r.size >> 10) + " KB came in " + std::to_string(took.count()) + " ms").c_str());
      return;
    }
    if (cancel) return;
  }
  net_log(("online: the excerpt of " + std::string(song.online_id) + " did not come (" + std::to_string(failure) + ")").c_str());
}

// OnlineClient.SongCoverAsync.
void cover(NetClient& net, const OtpvSongEntry& song) {
  const std::atomic<bool>& cancel = g.cover_cancel;
  const Json files = resources_of(net, song, cancel);
  std::string path;
  if (files.type == Json::OBJECT) {
    const Resource r = read_resource(files["cover"], 8LL << 20);
    if (!r.hash.empty() && r.type == "image/webp") path = object_path(r, ".webp");
    if (!path.empty() && fetch_file(net, r, path, cancel, [](const Line&) {}, FINISH_COVER_MS) != 0) path.clear();
  }
  Lock lock(g.mutex);
  if (!cancel || !path.empty()) g.covers[song.online_id] = path;
  else if (!strcmp(g.cover_song.online_id, song.online_id) && !g.cover_wanted) g.cover_song.online_id[0] = 0;  // asked for again when it is shown again
}

// OnlineClient.PlaylistCoverAsync.
void folder_cover(NetClient& net, const Resource& r) {
  const std::atomic<bool>& cancel = g.cover_cancel;
  std::string path = object_path(r, ".webp");
  if (fetch_file(net, r, path, cancel, [](const Line&) {}, FINISH_COVER_MS) != 0) path.clear();
  Lock lock(g.mutex);
  if (!cancel || !path.empty()) g.covers[r.hash] = path;
  else if (g.cover_folder == r.hash && !g.cover_wanted) g.cover_folder.clear();
}

// GitHubProject.Read: a question that fails leaves the last count as it is.
void ask_stars(NetClient& net) {
  NetRequest request;
  request.url = "https://api.github.com/repos/OurTaiko/OurTaikoPlay";
  request.timeout_sec = 10;
  Json repository;
  const NetReply reply = net.send(request, g.plate_cancel);
  if (reply.status != 200 || !json_parse(reply.body, &repository)) return;
  const Json& count = repository["stargazers_count"];
  if (!count.is_number() || count.number < 0 || count.number > INT_MAX || count.number != std::floor(count.number)) return;
  Lock lock(g.mutex);
  g.stars = (int)count.number;
}

// ---------------------------------------------------------------- nameplates

// The worker's own, and of one run.
struct {
  PlateSet set;
  bool opened;
  std::map<std::string, std::string> whole;  // files found whole, and where
} plates;

// What a plate is made of on a side: with `fetch`, what of it is not here is downloaded first; else it is left out.
void compose(NetClient& net, const PlateSet& set, const Json& of, int side, bool fetch, OnlinePlate* plate) {
  plate_compose(set, of, side, plate);
  for (auto& file : plate->files) {
    if (!file[0]) continue;
    Resource r;
    r.hash = file;
    r.path = "nameplate/items/" + r.hash + ".otanim";
    const std::string kept = object_path(r, ".otanim"), seed = g.seed + "/" + r.hash + ".otanim";
    std::string& here = plates.whole[r.hash];
    if (here.empty() && !g.seed.empty() && file_is(seed, r)) here = seed;
    if (here.empty() && (fetch ? fetch_file(net, r, kept, g.plate_cancel, [](const Line&) {}) == 0 : file_is(kept, r))) here = kept;
    if (!here.empty()) put(file, here);
    else file[0] = 0;
  }
}

// Puts a plate on.
void wear(NetClient& net, const PlateSet& set, const Json& profile, const std::string& player, bool fetch) {
  OnlinePlate own[2], plain[2];
  for (int side = 0; side < 2; ++side) {
    compose(net, set, profile, side, fetch, &own[side]);
    compose(net, set, Json(), side, fetch, &plain[side]);
  }
  Lock lock(g.mutex);
  if (g.current.id != player || g.plate_cancel || (g.plate_version && !memcmp(own, g.plates, sizeof own))) return;
  memcpy(g.plates, own, sizeof own);
  memcpy(g.plain_plates, plain, sizeof plain);
  ++g.plate_version;
}

// NameplateDownloads.UseKept, RefreshAsync; OnlineManager.NameplateAsync, ShowAccount. What the site said last
// is worn until it answers, and instead when it does not; where it never answered, what came with the game.
void nameplate(NetClient& net) {
  PlateSet& set = plates.set;
  const std::atomic<bool>& cancel = g.plate_cancel;
  const std::string kept_set = g.dir + "/nameplate-set.json";
  std::string player;
  bool ask_now, fresh;
  {
    Lock lock(g.mutex);
    player = g.current.id;
    ask_now = g.line_chosen;  // else this comes again once it is known where to ask
    fresh = g.plate_fresh;
  }
  if (!plates.opened) {
    plates.opened = true;
    finish_replace(kept_set);
    for (const std::string& from : {kept_set, g.seed + "/nameplate-set.json"}) {
      Json v;
      if (set.titles.empty() && json_parse(read_file(from), &v)) set.read(v["set"], v["parts"]);
    }
  }
  const std::string kept = g.dir + "/plate-" + player + ".json";
  Json profile;
  if (is_hex(player, 32)) json_parse(read_file(kept), &profile);
  if (!set.titles.empty()) wear(net, set, profile, player, false);
  if (!ask_now) return;

  auto ask = [&](const std::string& path, std::string* text, Json* json) {
    NetRequest request;
    request.url = site() + path;
    request.timeout_sec = 30;
    const NetReply reply = net.send(request, cancel);
    *text = reply.body;
    return reply.status == 200 && json_parse(reply.body, json);
  };
  std::string texts[2], text;
  Json answers[2], now;
  if (!fresh && ask("/api/v2/nameplate/set", &texts[0], &answers[0]) && ask("/api/v2/title/items", &texts[1], &answers[1]) &&
      set.read(answers[0], answers[1])) {
    write_file(kept_set, "{\"set\":" + texts[0] + ",\"parts\":" + texts[1] + "}");
    Lock lock(g.mutex);
    g.plate_fresh = true;
  }
  if (is_hex(player, 32) && ask("/api/v2/users/" + player + "/nameplate", &text, &now)) {
    profile = now;
    write_file(kept, text);
  }
  if (!set.titles.empty()) wear(net, set, profile, player, true);
}

// MultiAvatars.DownloadAsync: the picture of an account, in a file named after its address; "" without one.
std::string avatar(NetClient& net, const std::string& url, const std::atomic<bool>& cancel) {
  if (url.compare(0, 8, "https://") != 0) return "";
  const std::string path = g.dir + "/avatar-" + hex(sha256(url)).substr(0, 24);
  struct stat there;
  if (stat(path.c_str(), &there) == 0 && there.st_size > 0) return path;
  const size_t canonical = strlen(DISTRIBUTION);
  std::string first = url;
  if (url.compare(0, canonical, DISTRIBUTION) == 0) first = distribution_root(net, cancel) + url.substr(canonical);
  for (const std::string& from : {first, url}) {
    NetRequest request;
    request.url = from;
    request.limit = 2u << 20;
    const NetReply reply = net.send(request, cancel);
    if (reply.status == 200 && !reply.body.empty() && write_file(path, reply.body)) return path;
    if (first == url) break;
  }
  return "";
}

// ---------------------------------------------------------------- accounts

Account read_account(const Json& reply) {
  Account a;
  const Json& user = reply["user"];
  if (is_hex(reply["token"].text, 64)) a.token = reply["token"].text;
  a.id = user["id"].text;
  a.username = user["username"].text;
  a.nickname = user["nickname"].text.empty() ? a.username : user["nickname"].text;
  a.avatar = user["avatarUrl"].text;
  return a;
}

OnlineAccount shown(const Account& a) {
  OnlineAccount out = {};
  put(out.id, a.id);
  put(out.username, a.username);
  put(out.nickname, a.nickname);
  return out;
}

std::string accounts_key(const char* use) { return sha256(std::string("OurTaikoPlay account ") + use + "\n" + g.secret); }

void load_accounts() {
  finish_replace(g.dir + "/account.dat");
  const std::string data = read_file(g.dir + "/account.dat");
  if (data.size() < 16 + 16 + 32) return;
  const std::string sealed = data.substr(0, data.size() - 32), mac = hmac(accounts_key("authentication"), sealed);
  unsigned char differs = 0;
  for (size_t i = 0; i < 32; ++i) differs |= (unsigned char)(mac[i] ^ data[sealed.size() + i]);
  if (differs) return;
  Json v;
  if (!json_parse(net_aes(false, accounts_key("encryption"), sealed.substr(0, 16), sealed.substr(16)), &v)) return;
  for (const Json& item : v["accounts"].items) {
    Account a;
    a.token = item["token"].text;
    a.id = item["userId"].text;
    a.username = item["username"].text;
    a.nickname = item["nickname"].text;
    a.avatar = item["avatarUrl"].text;
    a.used = (long long)item["lastUsed"].number;
    if (is_hex(a.token, 64) && !a.id.empty() && g.accounts.size() < ONLINE_MAX_ACCOUNTS) g.accounts.push_back(a);
  }
  g.last_guest = v["lastGuest"].number != 0;
}

// With the mutex held. The worker writes them: a file takes tens of milliseconds, and the game's thread asks for the
// mutex several times a frame.
void save_accounts() {
  std::sort(g.accounts.begin(), g.accounts.end(), [](const Account& a, const Account& b) { return a.used > b.used; });
  if (g.accounts.size() > ONLINE_MAX_ACCOUNTS) g.accounts.resize(ONLINE_MAX_ACCOUNTS);
  std::string text = "{\"accounts\":[";
  for (const Account& a : g.accounts) {
    if (text.back() == '}') text += ',';
    text += "{\"token\":" + json_quote(a.token) + ",\"userId\":" + json_quote(a.id) + ",\"username\":" + json_quote(a.username) +
            ",\"nickname\":" + json_quote(a.nickname) + ",\"avatarUrl\":" + json_quote(a.avatar) + ",\"lastUsed\":" + std::to_string(a.used) + "}";
  }
  text += std::string("],\"lastGuest\":") + (g.last_guest ? "true" : "false") + "}";
  wipe(&g.accounts_text);
  g.accounts_text.swap(text);
  g.accounts_unsaved = true;
  g.wake.notify_all();
}

// The worker's, and once it is gone online_stop's.
void write_accounts() {
  std::string text;
  {
    Lock lock(g.mutex);
    if (!g.accounts_unsaved) return;
    g.accounts_unsaved = false;
    text.swap(g.accounts_text);
  }
  const std::string iv = net_random(16);
  const std::string sealed = iv + net_aes(true, accounts_key("encryption"), iv, text);
  wipe(&text);
  if (sealed.size() > 16) write_file(g.dir + "/account.dat", sealed + hmac(accounts_key("authentication"), sealed));
}

// AccountCenter.TradeAsync: the account's token for a session of the site.
Answer trade(NetClient& net, const std::string& token, const std::atomic<bool>& cancel, std::string* session) {
  Answer answer = call(net, std::string(ISSUER) + "/api/v1/game/tokens", cancel, "POST",
                       std::string("{\"service\":") + json_quote(SERVICE) + "}", token);
  *session = answer.json["accessToken"].text;
  if (answer.outcome == OK && !is_hex(*session, 64)) answer.outcome = REFUSED;
  return answer;
}

// PlayerGameSettings.Read: what is not there, or not known to this game, follows the device (-1).
OnlineSettings read_settings(const Json& v) {
  OnlineSettings s;
  auto which = [](const Json& value, std::initializer_list<const char*> names) {
    int i = 0;
    for (const char* name : names) {
      if (value.type == Json::STRING && value.text == name) return i;
      ++i;
    }
    return -1;
  };
  auto on = [](const Json& value) { return value.type == Json::BOOL ? value.number != 0 : -1; };
  auto whole = [](const Json& value) { return value.type == Json::NUMBER && value.number == std::floor(value.number); };
  s.table_courses = which(v["scoreTableCourses"], {"oni_ura", "easy", "normal", "hard", "oni", "ura"});
  s.table_scope = which(v["scoreTableScope"], {"folder", "all"});
  s.timing_display = which(v["timingDisplay"], {"good_ok", "ok", "off"});
  s.judge_counter = on(v["judgeCounter"]);
  s.practice_review = on(v["practiceTimingReview"]);
  const Json& o = v["playOptions"];
  s.random = which(o["random"], {"none", "kimagure", "detarame"});
  s.vanish = on(o["doron"]);
  s.inverse = on(o["abekobe"]);
  s.speed = whole(o["speed"]) ? (int)o["speed"].number : 0;
  s.neiro = whole(o["neiro"]) && o["neiro"].number >= -1 && o["neiro"].number <= INT_MAX ? (int)o["neiro"].number : -2;
  s.has_options = s.random >= 0 && s.vanish >= 0 && s.inverse >= 0 && s.speed >= 1 && s.speed <= 40 && s.neiro >= -1;
  return s;
}

// OnlineSettings.Use, with the mutex held. "" for a guest and an account whose were never read.
void use_settings(const std::string& text) {
  if (g.settings_version && text == g.settings_text) return;
  Json v;
  json_parse(text, &v);
  g.settings_text = text;
  g.settings = read_settings(v);
  ++g.settings_version;
}

// ---------------------------------------------------------------- the Don's look (DonDownloads.cs)

const long long DON_FILE_LIMIT = 8 << 20;  // the largest seen is under 1 MB
std::string looks_path() { return g.dir + "/don-looks.json"; }

// The path of one of an answer's files that is here and whole, else "". Where it came from does not matter: OurTaikoPlay
// 1 remembered another address.
std::string don_file(const Json& file) {
  Resource r;
  const double size = file["size"].number;
  if (!is_hex(file["sha256"].text, 64) || !(size > 0 && size <= (double)DON_FILE_LIMIT)) return "";
  r.hash = file["sha256"].text;
  r.size = (long long)size;
  const std::string path = object_path(r, ".don");
  return file_is(path, r) ? path : "";
}

// The files of an answer that are not here (DownloadAsync). Any that cannot be had, or is no such file, is a failure.
bool don_download(NetClient& net, const Json& answer, const std::atomic<bool>& cancel, const Report& report) {
  std::vector<Resource> lacking;
  long long all = 0, before = 0;
  for (const DonFile& file : don_look_files(answer)) {
    const Resource r = read_resource(*file.json, DON_FILE_LIMIT, "3dCharaPath");
    if (r.hash.empty()) return false;
    if (file_is(object_path(r, ".don"), r)) continue;
    lacking.push_back(r);
    all += r.size;
  }
  const auto megabytes = [](long long n) {
    char out[24];
    snprintf(out, sizeof out, "%.2f", (double)n / 1048576.0);
    return std::string(out);
  };
  for (const Resource& r : lacking) {
    const auto on_bytes = [&](long long got) {
      report(say(N_("正在下载 %s 的 3D 咚酱… %s / %s MB"), {std::string("1P"), megabytes(before + got), megabytes(all)}));
    };
    on_bytes(0);
    if (fetch_file(net, r, object_path(r, ".don"), cancel, [](const Line&) {}, 0, on_bytes)) return false;
    before += r.size;
  }
  return true;
}

// DonDownloads.FetchAsync: what the account chose, or what it wore last if that cannot be had, or the plain Don.
DonDress fetch_don(NetClient& net, const std::string& player, const std::atomic<bool>& cancel, const Report& report) {
  static const DonDress PLAIN = {DON_LOOK_DEFAULT, {}};
  DonDress dress;
  if (!is_id(player)) return PLAIN;
  report(say(N_("正在准备 %s 的 3D 咚酱…"), {std::string("1P")}));
  NetRequest request;
  request.url = site() + "/api/v2/users/" + player + "/don";
  request.timeout_sec = 30;
  request.limit = 64 * 1024;
  const Answer answer = call(net, request, cancel);
  if (answer.outcome == OK && don_download(net, answer.json, cancel, report) && don_look_dress(answer.json, don_file, &dress)) {
    don_looks_remember(looks_path(), player, answer.json);
    return dress;
  }
  if (!cancel) note("the Don of the player: " + (answer.outcome == OK ? std::string("a file could not be had") : answer.error));
  const Json last = don_looks_recall(looks_path(), player);
  return last.type == Json::OBJECT && don_look_dress(last, don_file, &dress) ? dress : PLAIN;
}

// RemotePartner.FetchAsync: what anybody may read of an account. None of it goes to this game's own players or into their
// files; only the pictures and models themselves are kept, by their hash. What cannot be had stays as it was.
void partner_look(NetClient& net) {
  std::string id;
  int side;
  bool plate_here, don_here;
  {
    Lock lock(g.mutex);
    id = g.partner.id, side = g.partner.side, plate_here = g.partner.has_plate, don_here = g.partner.has_don;
  }
  const auto take = [&](const std::function<void()>& put_on) {
    Lock lock(g.mutex);
    if (g.plate_cancel || g.partner.id != id || g.partner.side != side) return;
    put_on();
    ++g.partner.version;
  };
  const auto ask = [&](const char* what) {
    NetRequest request;
    request.url = site() + "/api/v2/users/" + id + what;
    request.timeout_sec = 30;
    request.limit = 64 * 1024;
    const Answer answer = call(net, request, g.plate_cancel);
    if (answer.outcome != OK && !g.plate_cancel) note(std::string("the partner's") + what + " cannot be shown: " + answer.error);
    return answer;
  };
  if (!plate_here && !plates.set.titles.empty()) {
    const Answer answer = ask("/nameplate");
    OnlinePlate plate;
    if (answer.outcome == OK) {
      compose(net, plates.set, answer.json, side, true, &plate);
      take([&] { g.partner.plate = plate, g.partner.has_plate = true; });
    }
  }
  if (!don_here && !g.plate_cancel) {
    const Answer answer = ask("/don");
    DonDress dress;
    if (answer.outcome == OK && don_download(net, answer.json, g.plate_cancel, [](const Line&) {}) && don_look_dress(answer.json, don_file, &dress))
      take([&] { g.partner.don = dress, g.partner.has_don = true; });
  }
}

// With the mutex held.
void wear_don(const DonDress& dress) {
  if (g.don_version && !memcmp(&dress, &g.don, sizeof dress)) return;
  g.don = dress;
  ++g.don_version;
}

void forget_don() {  // DonDownloads.Forget
  static const DonDress PLAIN = {DON_LOOK_DEFAULT, {}};
  wear_don(PLAIN);
}

std::string settings_path(const std::string& player) { return g.dir + "/settings-" + player + ".json"; }

// With the mutex held: the player who sat here leaves, and a sign-in for this once goes with them.
void unseat() {
  if (!g.current.token.empty() && !g.current_kept) g.logouts.push_back(g.current.token);
  g.current = Account();
  g.current_kept = false;
  g.session.clear();
  g.my_vote = ONLINE_VOTE_UNKNOWN;
  g.bests.clear();
  g.bests_ready = g.bests_wanted = false;
  ++g.bests_version;
  g.relist_wanted = g.relist_wanted || !g.own_lists.empty();
  if (!g.own_lists.empty()) ++g.own_version;
  g.own_lists.clear();
  g.settings_wanted = false;
  use_settings("");
  forget_don();
}

// With the mutex held: the account centre refuses the account, which is no longer kept.
void forget(const std::string id) {
  g.accounts.erase(std::remove_if(g.accounts.begin(), g.accounts.end(), [&](const Account& a) { return a.id == id; }), g.accounts.end());
  if (g.current.id == id) unseat();
  save_accounts();
}

// With the mutex held: nobody is signing in any more.
void clear_login() {
  g.login_cancel = true;  // whatever was still at it
  wipe(&g.approval.code);
  memset(&g.login, 0, sizeof g.login);
  g.login_said = Line();
}

void login_failed(const Line& message) {
  Lock lock(g.mutex);
  if (g.login_cancel) return;
  wipe(&g.approval.code);
  g.login.page[0] = g.login.user_code[0] = 0;
  g.login.state = ONLINE_LOGIN_FAILED;
  g.login_said = message;
}

// LoginPanel.SignIn, OnlineManager.SeatAsync: only an account the centre refuses does not play.
void sign_in(NetClient& net, Account account, bool save) {
  {
    Lock lock(g.mutex);
    if (!g.login_cancel) g.login_said = say(CHECKING_ACCOUNT);
  }
  std::string session;
  const Answer answer = trade(net, account.token, g.login_cancel, &session);
  if (answer.status == 401) {
    {
      Lock lock(g.mutex);
      forget(account.id);
    }
    login_failed(say(N_("%s 的登录已过期，请重新登录。"), {account.nickname}));
    return;
  }
  if (answer.outcome == OK && !answer.json["user"]["id"].text.empty()) {
    const Account now = read_account(answer.json);
    account.username = now.username;
    account.nickname = now.nickname;
    account.avatar = now.avatar;
  }
  // OnlineManager.FetchDonsAsync: the login panel waits for it.
  const DonDress don = fetch_don(net, account.id, g.login_cancel, [](const Line& line) {
    Lock lock(g.mutex);
    if (!g.login_cancel) g.login_said = line;
  });
  const std::string settings = is_hex(account.id, 32) ? read_file(settings_path(account.id)) : "";
  Lock lock(g.mutex);
  if (g.login_cancel) return;
  g.login_said = Line();
  if (g.current.token != account.token) unseat();
  g.current = account;
  g.current_kept = save;
  g.session = session;
  wear_don(don);
  g.last_guest = false;
  if (save) {
    long long last = 0;  // the Vita's clock may be wrong: an order is all that is needed
    for (const Account& a : g.accounts) last = std::max(last, a.used);
    account.used = last + 1;
    std::vector<Account> others;
    for (const Account& a : g.accounts)
      if (a.id != account.id) others.push_back(a);
      else if (a.token != account.token) g.logouts.push_back(a.token);
    others.push_back(account);
    g.accounts = others;
  }
  save_accounts();
  g.login.who = shown(account);
  g.login.state = ONLINE_LOGIN_DONE;
  if (answer.outcome != OFFLINE) ask_lists();
  if (is_hex(account.id, 32)) use_settings(settings);
  g.plate_wanted = g.bests_wanted = g.settings_wanted = true;
  g.bests_at = g.upload_at = std::chrono::steady_clock::now();
}

// OnlineManager.Describe
Line describe(const Answer& answer) {
  return answer.status == 401 || answer.status == 403 ? say(N_("登录被拒绝"))
         : answer.status == 429                      ? say(N_("登录尝试次数过多，请稍后再试"))
                                                     : failed(answer.error);
}

// AccountCenter.BrowserLoginAsync, up to the page: a code that the player agrees to on their phone.
void ask_approval(NetClient& net) {
  Answer grant = call(net, std::string(ISSUER) + "/api/v1/game/account/device", g.login_cancel, "POST",
                      std::string("{\"deviceName\":") + json_quote(DEVICE_NAME) + "}");
  if (grant.status < 200 || grant.status >= 300) {
    login_failed(grant.status == 404 ? say(N_("暂时无法登录。")) : describe(grant));
    return;
  }
  std::string secret;
  for (auto& field : grant.json.fields)
    if (field.first == "deviceCode") secret.swap(field.second.text);  // taken, not copied: it is to be wiped
  const std::string code = grant.json["userCode"].text, lang = lang_code();
  const double expires = grant.json["expiresIn"].number, interval = grant.json["interval"].number;
  if (!is_hex(secret, 64) || code.size() != 8 || code.find_first_not_of("ABCDEFGHJKLMNPQRSTUVWXYZ23456789") != std::string::npos ||
      !(expires >= 1 && expires <= 600) || !(interval >= 1 && interval <= expires)) {
    wipe(&secret);
    login_failed(failed("API_TOKEN_INVALID"));
    return;
  }
  Lock lock(g.mutex);
  if (!g.login_cancel) {
    const auto now = std::chrono::steady_clock::now();
    g.approval.code.swap(secret);
    g.approval.interval = g.approval.wait = std::chrono::seconds((int)interval);
    g.approval.poll_at = now + g.approval.wait;
    g.approval.lasts = std::chrono::seconds((int)expires);
    g.approval.until = now + g.approval.lasts;
    put(g.login.user_code, code);
    put(g.login.page, std::string(ISSUER) + "/game/authorize/?code=" + code + "&lang=" + (lang == "zh" ? "zh-Hans" : lang));
    g.login.state = ONLINE_LOGIN_CODE;
  }
  wipe(&secret);
}

// With the mutex held. The console's steady_clock is the wall's, which may be set back while the code is shown: what is
// then left is more than there ever was.
bool poll_due() {
  const auto left = g.approval.poll_at - std::chrono::steady_clock::now();
  return !g.approval.code.empty() && (left.count() <= 0 || left > g.approval.wait);
}

// While the network is away upstream doubles the wait up to the code's whole life. Here the phone that is to agree may
// be the console's network too, and drop it just then: its player is not to look at the code for minutes afterwards.
const std::chrono::seconds LONGEST_WAIT(10);
const int FINISH_POLL_MS = 1000;

// The rest of it: asks once whether the player has agreed. Until it is time again the worker does what else there is.
void poll_approval(NetClient& net) {
  NetRequest request;
  request.url = std::string(ISSUER) + "/api/v1/game/account/device/token";
  request.method = "POST";
  request.keep_on = finish_little(0, FINISH_POLL_MS);  // it may bring a sign-in that nobody wants any more, and that is to be ended
  {
    Lock lock(g.mutex);
    if (g.approval.code.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    if (g.approval.until - now > g.approval.lasts) g.approval.until = now + g.approval.lasts;
    if (now < g.approval.until) {
      request.body.reserve(96);  // no copy is left behind as it grows
      request.body += "{\"deviceCode\":\"";
      request.body += g.approval.code;
      request.body += "\"}";
    }
  }
  const Line too_late = say(N_("授权已过期，请重新发起。"));
  if (request.body.empty()) {
    login_failed(too_late);
    return;
  }
  const Answer answer = call(net, request, g.login_cancel);
  wipe(&request.body);
  const Json& pending = answer.json["pending"];
  const bool waiting = answer.outcome == OK && pending.type == Json::BOOL && pending.number != 0;
  const bool away = answer.outcome == OFFLINE || answer.status >= 500;  // upstream gives up on the latter
  const Account account = answer.outcome == OK && !waiting ? read_account(answer.json) : Account();
  Lock lock(g.mutex);
  if (g.login_cancel) {
    if (!account.token.empty()) g.logouts.push_back(account.token);
    return;
  }
  if (waiting || away || answer.status == 429) {
    auto& a = g.approval;
    if (answer.status == 429) a.interval = std::max(a.interval + std::chrono::seconds(5), std::chrono::seconds(answer.retry_after));
    a.wait = away ? std::max(a.interval, std::min(a.wait * 2, LONGEST_WAIT)) : a.interval;
    a.poll_at = std::min(std::chrono::steady_clock::now() + a.wait, a.until);
    return;
  }
  if (account.token.empty() || account.id.empty()) {
    lock.unlock();
    login_failed(answer.status == 410                                                  ? too_late
                 : answer.status == 403 && answer.json["code"].text == "DEVICE_DENIED" ? say(N_("已拒绝本次授权。"))
                 : answer.status >= 200 && answer.status < 300                         ? failed("API_TOKEN_INVALID")
                                                                                       : describe(answer));
    return;
  }
  wipe(&g.approval.code);
  memset(&g.login, 0, sizeof g.login);
  g.login_account = account;
  g.login.who = shown(account);
  g.login.state = ONLINE_LOGIN_AUTHORIZED;
  lock.unlock();
  const std::string picture = avatar(net, account.avatar, g.login_cancel);
  lock.lock();
  if (!g.login_cancel) put(g.login.picture, picture);
}

// OnlineEndpoint.AuthorizedAsync: with the player's session, traded once more when it ran out. Not sent
// when somebody else than `player` plays by now ("" for whoever does). `sent`: with which session the answer is the
// site's, "" for one that is not.
Answer authorized(NetClient& net, NetRequest request, const std::string& player = "", std::string* sent = nullptr,
                  const std::atomic<bool>& cancel = g.stop) {
  Answer answer;
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (sent) sent->clear();
    std::string token, session, account;
    {
      Lock lock(g.mutex);
      token = g.current.token;
      account = g.current.id;
      session = g.session;
    }
    if (token.empty() || (!player.empty() && account != player)) return Answer();
    if (session.empty()) {
      answer = trade(net, token, cancel, &session);
      Lock lock(g.mutex);
      if (answer.status == 401 && g.current.token == token) {  // OnlineManager.Expire
        forget(g.current.id);
        g.expired = g.plate_wanted = true;
      }
      if (answer.outcome != OK) return answer;
      if (g.current.token == token) g.session = session;
    }
    request.bearer = session;
    if (sent) *sent = session;
    answer = call(net, request, cancel);
    if (answer.status != 401) return answer;
    Lock lock(g.mutex);
    if (g.session == session) g.session.clear();
  }
  return answer;
}

// The same for what the worker does of itself and may take long: whoever begins to sign in does not wait for it, and it
// is done again later.
Answer authorized_aside(NetClient& net, const NetRequest& request, const std::string& player) {
  return authorized(net, request, player, nullptr, g.login_cancel);
}

NetRequest vote_request(const OtpvSongEntry& song) {
  NetRequest request;
  request.url = source_url(song.server) + "/game/charts/" + song.online_id + "/vote";
  return request;
}

// ---------------------------------------------------------------- scores

const std::chrono::seconds RETRY(30);  // OnlineClient.RetryInterval

// OnlineSettings.FetchAsync
void fetch_settings(NetClient& net) {
  std::string player;
  {
    Lock lock(g.mutex);
    player = g.current.id;
  }
  NetRequest request;
  request.url = site() + "/api/v2/game/settings";
  const Answer answer = authorized(net, request, player);
  const Json& settings = answer.json["settings"];
  if (answer.outcome != OK || settings.type != Json::OBJECT) return;
  const std::string text = json_text(settings);
  Lock lock(g.mutex);
  if (g.current.id != player || !is_hex(player, 32)) return;
  use_settings(text);
  lock.unlock();
  write_file(settings_path(player), text);
}

// OnlineEndpoint.AccountIdOf: a server's own address and who plays there.
std::string queue_account(int server, const std::string& user) {
  static const char* const ADDRESSES[] = {"https://fanmade.ourtaiko.org", "https://database.ourtaiko.org"};
  return hex(sha256(std::string(ADDRESSES[server == 1 ? 0 : 1]) + "\nsso:" + user));
}

std::string upload_path(const std::string& key) { return g.dir + "/scores/" + key + ".json"; }

void load_uploads() {
  const std::string folder = g.dir + "/scores";
  otpv_mkdir(folder.c_str());
  std::vector<std::string> names;
  if (DIR* dir = opendir(folder.c_str())) {
    while (const dirent* entry = readdir(dir)) names.push_back(entry->d_name);
    closedir(dir);
  }
  g.uploads.clear();
  for (std::string name : names) {
    if (name.size() == 64 + 9 && name.compare(64, 9, ".json.tmp") == 0) {  // cut short before it had its name
      name.resize(64 + 5);
      finish_replace(folder + "/" + name);
    }
    if (name.size() != 64 + 5 || name.compare(64, 5, ".json") != 0 || !is_hex(name.substr(0, 64), 64)) continue;
    Upload u;
    u.key = name.substr(0, 64);
    Json v;
    if (!json_parse(read_file(upload_path(u.key)), &v) || !is_id(v["song"].text) || v["body"].text.empty()) continue;
    u.account = v["account"].text;
    u.song = v["song"].text;
    u.chart = v["chart"].text;
    u.audio = v["audio"].text;
    u.server = v["server"].number == 1 ? 1 : 2;
    u.order = (long long)v["order"].number;
    u.dan = (long long)v["dan"].number;
    u.match = v["match"].text;
    u.match_seat = v["matchSeat"].number == 2 ? 2 : 1;
    bool twice = false;
    for (const Upload& other : g.uploads) twice = twice || other.key == u.key;
    if (!twice) g.uploads.push_back(u);
  }
  std::sort(g.uploads.begin(), g.uploads.end(), [](const Upload& a, const Upload& b) { return a.order < b.order; });
}

// With the mutex held: the oldest play of who plays now on `server` that is behind `after`. A remote play's waits for a
// server that takes it with its match: it never goes up without.
const Upload* next_upload(int server, long long after) {
  if (g.current.id.empty()) return nullptr;
  const std::string account = queue_account(server, g.current.id);
  for (const Upload& u : g.uploads)
    if (u.server == server && u.order > after && u.account == account && (u.match.empty() || (g.takes_remote[server] && !g.refused_remote.count(u.key)))) return &u;
  return nullptr;
}

std::string best_key(int server, const std::string& song, int course, int side) {
  return std::to_string(server) + "|" + song + "|" + std::to_string(course) + "|" + std::to_string(side);
}

// OnlineScore.From, OnlineSeat.IndexScore.
void add_best(int server, const Json& v, std::unordered_map<std::string, Best>* out) {
  const int course = course_of(v["course"].text);
  const std::string& side = v["side"].text;
  if (course < 0) return;
  auto whole = [&](const Json& n) { return n.is_number() && n.number > 0 ? (int)std::min(n.number, 2147483647.0) : 0; };
  Best b;
  b.score = whole(v["score"]);
  // SongScores.Get: an unknown ClearStatus is no crown, and a rank the server did not give is none.
  if (whole(v["ClearStatus"]) <= 3) b.crown = whole(v["ClearStatus"]);
  if (whole(v["scoreRank"]) <= 7) b.rank = whole(v["scoreRank"]);
  const char* const COUNTS[4] = {"good", "ok", "bad", "drumroll"};
  for (int i = 0; i < 4; ++i) b.counts[i] = whole(v[COUNTS[i]]);
  b.latest = v["isLatest"].type != Json::BOOL || v["isLatest"].number != 0;
  b.side = side == "p1" ? 1 : side == "p2" ? 2 : 0;
  b.key = songlib_hash(score_name(server_id(server), v["songId"].str()) + "|" + v["course"].text);
  const auto put_in = out->emplace(best_key(server, v["songId"].str(), course, b.side), b);
  Best& kept = put_in.first->second;
  // A score of the song's current files comes before any score of replaced ones.
  if (!put_in.second && ((b.latest && !kept.latest) || (b.latest == kept.latest && b.score > kept.score))) kept = b;
}

// OnlineClient.UseAccountAsync: the account's scores and playlists on both servers. The scores may be many: read from a file.
void load_bests(NetClient& net) {
  std::string player;
  {
    Lock lock(g.mutex);
    g.bests_wanted = false;
    player = g.current.id;
  }
  const std::string path = g.dir + "/bests.tmp";
  FILE* file = fopen(path.c_str(), "wb");
  if (!file) return;
  long long size = 0;
  NetRequest request;
  request.url = site() + "/api/v2/game/sources?parts=scores,playlists";
  request.timeout_sec = 60;
  request.gzip_as_is = true;
  request.sink = [&](const char* data, size_t n) { return (size += (long long)n) <= (32LL << 20) && fwrite(data, 1, n, file) == n; };
  const Answer answer = authorized_aside(net, request, player);
  bool read = fclose(file) == 0 && answer.outcome == OK;
  std::unordered_map<std::string, Best> bests;
  Playlists own;
  int sources = 0;
  if (read) {
    gzFile packed = gzopen(path.c_str(), "rb");
    JsonReader in([&](char* buffer, int n) { return g.stop || !packed ? 0 : gzread(packed, buffer, (unsigned)n); });
    read = in.object([&](const std::string& top) {
      if (top != "sources") return in.value(nullptr);
      return in.array([&] {
        int server = 0;
        std::vector<Json> early;  // before the source has said its name
        Json playlists;
        const bool whole = in.object([&](const std::string& key) {
          if (key == "id") {
            Json id;
            if (!in.value(&id)) return false;
            server = server_number(id.text);
            return true;
          }
          if (key == "playlists") return in.value(&playlists);
          if (key != "scores") return in.value(nullptr);
          return in.object([&](const std::string& part) {
            if (part != "scores") return in.value(nullptr);
            ++sources;
            return in.array([&] {
              Json score;
              if (!in.value(&score)) return false;
              if (server) add_best(server, score, &bests);
              else early.push_back(std::move(score));
              return true;
            });
          });
        });
        for (const Json& score : early)
          if (server) add_best(server, score, &bests);
        std::vector<Listing> lists = own_playlists(playlists["playlists"]);
        if (server && !lists.empty()) own[server_id(server)] = std::move(lists);
        return whole;
      });
    });
    if (packed) gzclose(packed);
  }
  remove(path.c_str());
  Lock lock(g.mutex);
  if (g.current.id != player) return;
  if (read && sources) {
    g.bests.swap(bests);
    g.bests_ready = true;
    ++g.bests_version;
    if (own != g.own_lists) {
      g.own_lists.swap(own);
      ++g.own_version;
      g.relist_wanted = true;
    }
  } else if (answer.outcome == OFFLINE || answer.status >= 500 || answer.status == 429) {
    g.bests_wanted = true;
    g.bests_at = std::chrono::steady_clock::now() + (g.login_cancel ? std::chrono::seconds(0) : RETRY);
  }
}

void finish_upload(const std::string& key, bool rejected) {
  if (rejected) {
    const std::string aside = g.dir + "/scores/" + key + ".rejected";
    rename(upload_path(key).c_str(), aside.c_str());
  } else {
    remove(upload_path(key).c_str());
  }
  Lock lock(g.mutex);
  g.uploads.erase(std::remove_if(g.uploads.begin(), g.uploads.end(), [&](const Upload& u) { return u.key == key; }), g.uploads.end());
}

// OnlineManager.LoginAsync, for the settings' row: the account is checked and what is the player's read again.
void check_account(NetClient& net) {
  Account account;
  {
    Lock lock(g.mutex);
    account = g.current;
    if (account.token.empty()) {
      show_task(ONLINE_TASK_LOGIN, item("1P", say(N_("游客（未登录）"))), false);
      return;
    }
    show_task(ONLINE_TASK_LOGIN, say(CHECKING_ACCOUNT), true);
  }
  std::string session;
  const Answer answer = trade(net, account.token, g.stop, &session);
  if (answer.outcome != OK) {
    Lock lock(g.mutex);
    if (answer.status == 401 && g.current.token == account.token) {
      forget(account.id);
      g.expired = g.plate_wanted = true;
    }
    show_task(ONLINE_TASK_LOGIN,
              answer.status == 401            ? item("1P", say(N_("登录已过期")))
              : answer.outcome == OFFLINE     ? item("1P", say(N_("离线（%s）"), {answer.error}))
                                              : item(std::string("1P ") + SITE_NAME, describe(answer)),
              false);
    return;
  }
  {
    Lock lock(g.mutex);
    if (g.current.token != account.token) {
      show_task(ONLINE_TASK_LOGIN, item("1P", say(N_("已取消"))), false);
      return;
    }
    g.session = session;
    g.plate_wanted = true;
    show_task(ONLINE_TASK_LOGIN, say(N_("正在将 1P 登录到 %s…"), {std::string(SITE_NAME)}), true);
  }
  fetch_settings(net);
  load_bests(net);
  const DonDress don = fetch_don(net, account.id, g.stop, [](const Line& line) {
    Lock lock(g.mutex);
    show_task(ONLINE_TASK_LOGIN, line, true);
  });
  Lock lock(g.mutex);
  if (g.current.token == account.token && !g.stop) wear_don(don);
  show_task(ONLINE_TASK_LOGIN, item(std::string("1P ") + SITE_NAME, say(N_("已登录为 %s"), {account.nickname})), false);
}

const long long AWARD_RETRY = 7 * 24 * 3600;  // OnlineClient.DanAwardRetryPeriod

// OnlineClient.DrainDansAsync: sends one 段位 attempt with the scores of its songs.
int upload_dan(NetClient& net, const Upload& u, const std::string& player) {
  Json body;
  if (!json_parse(read_file(upload_path(u.key)), &body) || body["body"].text.empty()) {
    finish_upload(u.key, true);
    return 1;
  }
  NetRequest request;
  request.url = source_url(u.server) + "/game/dan-results";
  request.method = "POST";
  request.body = body["body"].text;
  request.key = u.key;
  const Answer answer = authorized_aside(net, request, player);
  if (answer.outcome == OK) {
    const Json& profile = answer.json["profile"];
    const long long age = (long long)time(nullptr) - u.dan;
    {
      Lock lock(g.mutex);
      if (g.current.id == player) {
        if (g.bests_ready && !answer.json["scores"].items.empty()) {
          for (const Json& score : answer.json["scores"].items)
            if (score.type == Json::OBJECT) add_best(u.server, score, &g.bests);
          ++g.bests_version;
        }
        if (profile["granted"].type == Json::OBJECT) g.plate_wanted = true;  // DanResultScene.RefreshNameplateOnAward
      }
    }
    // The server has the attempt, but the account centre did not say what it gives. The same attempt asks it again.
    if (profile.type != Json::OBJECT && !answer.json["profileError"].text.empty() && age >= 0 && age < AWARD_RETRY) return 1;
    finish_upload(u.key, false);
    return 1;
  }
  if (answer.status < 400 || answer.status >= 500 || answer.status == 401 || answer.status == 408 || answer.status == 429) return 0;
  finish_upload(u.key, true);
  return 1;
}

// Sends one play. Returns 1 when it is done with, 0 when its server is to be tried again later.
int upload(NetClient& net, const Upload& u, const std::string& player) {
  if (u.dan) return upload_dan(net, u, player);
  // A score belongs to the block it was played on and to the audio; if either changed since, it is kept aside.
  if (u.chart.empty() || !is_hex(u.audio, 64)) {
    finish_upload(u.key, true);
    return 1;
  }
  Json body;
  if (!json_parse(read_file(upload_path(u.key)), &body) || body["body"].text.empty()) {
    finish_upload(u.key, true);
    return 1;
  }
  NetRequest request;
  request.url = source_url(u.server) + "/charts/" + u.song + "?by=id";
  Answer answer = authorized_aside(net, request, player);
  if (answer.outcome == OK) {
    const Json chart = answer.json;
    request.url = source_url(u.server) + "/charts/" + u.song + "/resources";
    answer = authorized_aside(net, request, player);
    if (answer.outcome == OK) {
      const std::string& audio = chart["audioHash"].text;
      if (!is_hex(audio, 64) || answer.json["resources"]["audio"]["sha256"].text != audio) return 0;  // CHART_UPDATING
      bool same = false;
      for (const Json& d : chart["difficulties"].items) same = same || d["chartHash"].text == u.chart;
      if (!same || audio != u.audio) {
        finish_upload(u.key, true);
        return 1;
      }
      request.url = source_url(u.server) + "/game/scores";
      request.method = "POST";
      request.body = body["body"].text;
      // OnlineClient.WithMatch: the rest stays the text that was queued.
      if (!u.match.empty())
        request.body.replace(request.body.size() - 1, 1, ",\"match\":{\"id\":" + json_quote(u.match) + ",\"seat\":" + std::to_string(u.match_seat) + ",\"remote\":true}}");
      request.key = u.key;
      answer = authorized_aside(net, request, player);
      if (answer.outcome != OK && answer.status == 400 && !u.match.empty()) {
        Lock lock(g.mutex);
        g.refused_remote.insert(u.key);
        return 1;
      }
    }
  }
  if (answer.outcome == OK) {
    {
      Lock lock(g.mutex);
      if (g.current.id == player && g.bests_ready) {
        add_best(u.server, answer.json, &g.bests);
        ++g.bests_version;
      }
    }
    finish_upload(u.key, false);
    return 1;
  }
  // Refusals for good are kept aside (409: the chart's files changed in the middle of the play).
  if (answer.status < 400 || answer.status >= 500 || answer.status == 401 || answer.status == 408 || answer.status == 429) return 0;
  finish_upload(u.key, true);
  return 1;
}

// With the mutex held. The first time that somebody can be spoken for: a thread takes tens of milliseconds to make,
// which are not the game's to wait.
bool presence_wanted() { return !g.presence && g.connected && !g.current.token.empty(); }

// With the mutex held: a code is shown, whose player looks at the console as soon as they have agreed. What may take long
// and can wait is not begun then. That is some minutes at most.
bool approving() { return !g.approval.code.empty(); }

// With the mutex held.
bool wants_worker() {
  return g.accounts_unsaved || g.stop || presence_wanted() || g.prepare_wanted || g.login_job != State::NO_LOGIN || poll_due() || g.plate_wanted || g.partner.wanted || g.stages_wanted || !g.votes.empty() || g.vote_ask_wanted ||
         !g.logouts.empty() || g.dan_wanted || (!approving() && (g.settings_wanted || g.relist_wanted || g.stars_wanted));
}

// OnlineClient.DrainScoresAsync, which lets go when something else is wanted.
void drain_uploads(NetClient& net) {
  for (int server = 1; server <= 2; ++server) {
    long long after = -1;
    for (;;) {
      Lock lock(g.mutex);
      const Upload* next = next_upload(server, after);
      if (!next) break;
      if (wants_worker()) {
        g.upload_at = std::chrono::steady_clock::now();
        return;
      }
      const Upload u = *next;
      const std::string player = g.current.id;
      lock.unlock();
      if (!upload(net, u, player)) {
        if (!g.login_cancel) break;
        lock.lock();
        g.upload_at = std::chrono::steady_clock::now();
        return;
      }
      after = u.order;
    }
  }
}

// ---------------------------------------------------------------- the worker

// With the mutex held: what waits for a time of its own, and for the servers.
bool uploads_wait() { return !approving() && g.connected && !g.current.token.empty() && (next_upload(1, -1) || next_upload(2, -1)); }
bool bests_wait() { return !approving() && g.connected && !g.current.token.empty() && g.bests_wanted; }

void wait_for_work(Lock& lock) {
  while (!wants_worker()) {
    const auto now = std::chrono::steady_clock::now();
    auto until = now + std::chrono::hours(1);
    if (approving()) until = std::min(until, g.approval.poll_at);
    if (uploads_wait()) until = std::min(until, g.upload_at);
    if (bests_wait()) until = std::min(until, g.bests_at);
    if (until <= now) return;
    g.wake.nap(lock, std::chrono::duration_cast<std::chrono::milliseconds>(until - now) + std::chrono::milliseconds(1));  // those times change
  }
}

void* work_main(void*) {
  thread_be(PRIORITY_COVERS, CORE_HELPERS);
  NetClient net;
  for (;;) {
    Lock lock(g.mutex);
    wait_for_work(lock);
    if (g.stop) return nullptr;
    if (g.accounts_unsaved) {
      lock.unlock();
      write_accounts();
    } else if (g.prepare_wanted) {
      g.prepare_wanted = false;
      g.prepare_cancel = false;
      const OtpvSongEntry song = g.prepare_song;
      lock.unlock();
      prepare(net, song);
    } else if (g.login_job != State::NO_LOGIN) {
      const State::LoginJob job = g.login_job;
      const Account account = g.login_account;
      const bool save = g.login_save;
      g.login_job = State::NO_LOGIN;
      g.login_cancel = false;
      lock.unlock();
      if (job == State::AUTHORIZE) ask_approval(net);
      else if (job == State::CHECK) check_account(net);
      else sign_in(net, account, save);
    } else if (poll_due()) {
      lock.unlock();
      poll_approval(net);
    } else if (presence_wanted()) {
      g.presence = true;
      lock.unlock();
      presence_begin();
    } else if (g.dan_wanted) {
      g.dan_wanted = false;
      const std::string code = g.dan_code, url = source_url(g.dan_server) + "/game/dans/" + code;
      lock.unlock();
      const Answer answer = call(net, url, g.stop);
      lock.lock();
      if (g.dan_code != code || g.dan_state) continue;
      g.dan_state = answer.outcome == OK ? 1 : answer.status == 404 ? -1 : -2;
      const std::string& message = answer.json["message"].text;
      g.dan_found = answer.outcome == OK ? json_text(answer.json) : "";
      g.dan_said = answer.outcome == OFFLINE ? say(N_("网络错误")) : Line(message.empty() ? "HTTP " + std::to_string(answer.status) : message);
    } else if (g.plate_wanted) {
      g.plate_wanted = false;
      g.plate_cancel = false;
      g.plate_busy = true;
      lock.unlock();
      nameplate(net);
      lock.lock();
      g.plate_busy = false;
      if (g.plate_cancel) g.plate_wanted = true;  // something more pressing came: again after it
    } else if (g.partner.wanted) {
      g.partner.wanted = false;
      g.plate_cancel = false;
      lock.unlock();
      partner_look(net);
      { Lock done(g.mutex); g.partner.asking = g.partner.wanted; }
    } else if (g.stages_wanted) {  // StageDownloads.RefreshAsync
      g.stages_wanted = false;
      g.plate_cancel = false;
      lock.unlock();
      stage::refresh(net, g.plate_cancel);
      lock.lock();
      if (g.plate_cancel) g.stages_wanted = true;
    } else if (!g.votes.empty()) {
      const auto vote = g.votes.front();
      g.votes.erase(g.votes.begin());
      lock.unlock();
      NetRequest request = vote_request(vote.first);
      request.method = "PUT";
      request.body = "{\"value\":" + std::to_string(vote.second) + "}";
      authorized(net, request);
    } else if (g.vote_ask_wanted) {
      g.vote_ask_wanted = false;
      const OtpvSongEntry song = g.vote_song;
      lock.unlock();
      const Answer answer = authorized(net, vote_request(song));
      lock.lock();
      if (answer.outcome == OK && answer.json["myVote"].is_number() && g.vote_id == song.online_id && g.my_vote == ONLINE_VOTE_UNKNOWN)
        g.my_vote = (int)answer.json["myVote"].number;
    } else if (!g.logouts.empty()) {
      const std::string token = g.logouts.back();
      g.logouts.pop_back();
      lock.unlock();
      call(net, std::string(ISSUER) + "/api/v1/game/account/logout", g.stop, "POST", "{}", token);
    } else if (g.settings_wanted) {  // from here on what is not begun while a code is shown
      g.settings_wanted = false;
      lock.unlock();
      fetch_settings(net);
    } else if (g.relist_wanted) {
      g.relist_wanted = false;
      lock.unlock();
      Lock publishing(g.publishing);
      publish_catalog(g.dir + "/catalog.json.gz");
    } else if (g.stars_wanted) {
      g.stars_wanted = false;
      g.plate_cancel = false;
      lock.unlock();
      ask_stars(net);
      lock.lock();
      if (g.plate_cancel) g.stars_wanted = true;
    } else {  // one of those with a time of their own
      const bool bests = bests_wait() && std::chrono::steady_clock::now() >= g.bests_at;
      if (!bests) g.upload_at = std::chrono::steady_clock::now() + RETRY;
      g.login_cancel = false;  // nobody is signing in: it says from now on that somebody has begun to
      lock.unlock();
      if (bests) load_bests(net);
      else drain_uploads(net);
    }
  }
}

// What song select plays and shows of the song in focus. It has a thread and connections of its own: the worker may
// be at a play's upload, at the whole song list or at a site that does not answer for many seconds.
void* song_main(void*) {
  thread_be(PRIORITY_COVERS, CORE_HELPERS);
  waiter = WAIT_SONG;
  NetClient net;
  for (;;) {
    Lock lock(g.mutex);
    g.wake.wait(lock, [] { return g.stop || g.preview_wanted || g.cover_wanted || !g.pictures_wanted.empty(); });
    // The game asks for both in one frame, for the cover first; what is heard goes before it.
    g.wake.wait_for(lock, std::chrono::milliseconds(50), [] { return g.stop || g.preview_wanted; });
    if (g.stop) return nullptr;
    if (!g.preview_wanted && !g.cover_wanted) {
      if (g.pictures_wanted.empty()) continue;  // taken back in that while
      const std::string url = g.pictures_wanted.front();
      g.picture_cancel = false;
      lock.unlock();
      const std::string path = avatar(net, url, g.picture_cancel);
      lock.lock();
      if (g.picture_cancel && path.empty()) continue;  // again after what goes before it
      g.pictures_wanted.erase(std::remove(g.pictures_wanted.begin(), g.pictures_wanted.end(), url), g.pictures_wanted.end());
      g.pictures[url] = path;
      continue;
    }
    const bool sound = g.preview_wanted;
    (sound ? g.preview_wanted : g.cover_wanted) = false;
    (sound ? g.preview_cancel : g.cover_cancel) = false;
    const OtpvSongEntry song = sound ? g.preview_song : g.cover_song;
    const Resource picture = sound || g.cover_folder.empty() ? Resource() : g.folder_covers[g.cover_folder];
    lock.unlock();
    if (sound) preview(net, song);
    else if (!picture.hash.empty()) folder_cover(net, picture);
    else cover(net, song);
  }
}

// OnlineClient.ScoreBody, without its closing brace. No score: the servers work it out from the counts.
// `client`: the replay says what it was played on, which upstream's does not. A server that does not know the field
// drops the whole replay for it, so only one whose catalog has "scoreReplayClientVersion" 1 is sent it. This is
// settled as the play is queued: a body that changed between two tries would be another score to the server.
std::string score_body(const Record& r, const OnlinePlay* play, bool client) {
  std::string body = "{\"difficultyId\":" + std::to_string(r.block_of(*play).id);
  auto number = [&](const char* name, int value) { body += std::string(",\"") + name + "\":" + std::to_string(value); };
  number("good", play->good);
  number("ok", play->ok);
  number("bad", play->bad);
  number("drumroll", play->rolls);
  number("max_combo", play->max_combo);
  number("ClearStatus", play->crown);
  if (play->adlib_good > 0 || play->adlib_ok > 0)
    body += ",\"adlib\":[" + std::to_string(play->adlib_good) + "," + std::to_string(play->adlib_ok) + "]";
  if (play->mines > 0) number("mines", play->mines);
  body += ",\"replay_data\":";
  body += replay_text(*play, client);
  return body;
}

// Another one for each play, also where there are no random numbers: what was played and when is in it.
std::string upload_key(const std::string& body) {
  const long long now = std::chrono::steady_clock::now().time_since_epoch().count();
  return hex(sha256(net_random(32) + std::to_string((long long)time(nullptr)) + ":" + std::to_string(now) + body));
}

// Takes its place at the end of the queue, and is kept in a file until the server has it.
int keep_upload(Upload* made, const std::string& body) {
  Upload& u = *made;
  {
    Lock lock(g.mutex);
    u.order = g.uploads.empty() ? 1 : g.uploads.back().order + 1;  // the Vita's clock may be wrong
  }
  const std::string text = "{\"order\":" + std::to_string(u.order) + ",\"account\":" + json_quote(u.account) + ",\"server\":" + std::to_string(u.server) +
                           ",\"song\":" + json_quote(u.song) + ",\"chart\":" + json_quote(u.chart) + ",\"audio\":" + json_quote(u.audio) + (u.dan ? ",\"dan\":" + std::to_string(u.dan) : "") +
                           (u.match.empty() ? "" : ",\"match\":" + json_quote(u.match) + ",\"matchSeat\":" + std::to_string(u.match_seat)) +
                           ",\"body\":" + json_quote(body) + "}";
  if (!write_file(upload_path(u.key), text)) return 0;
  Lock lock(g.mutex);
  g.uploads.push_back(u);
  g.upload_at = std::chrono::steady_clock::now();
  g.wake.notify_all();
  return 1;
}

void begin_login(State::LoginJob job, int state) {
  if (g.login_job == State::CHECK) show_task(ONLINE_TASK_LOGIN, item("1P", say(N_("已取消"))), false);
  clear_login();
  g.login.state = state;
  g.login_job = job;
  g.preview_cancel = g.cover_cancel = g.plate_cancel = true;
  g.wake.notify_all();
}

}  // namespace

const char* const ONLINE_DISTRIBUTION = DISTRIBUTION;
std::string online_distribution_root(NetClient& net, const std::atomic<bool>& cancel) { return distribution_root(net, cancel); }
std::string online_source_url(int server) { return source_url(server); }
int online_course(const std::string& name) { return course_of(name); }
bool online_read_song(const std::string& json, int server, OtpvSongEntry* out) {
  Catalog catalog;
  catalog.id = server_id(server);
  JsonReader in(json_source(json));
  if (!read_chart(in, &catalog) || catalog.charts.empty()) return false;
  *out = catalog.charts[0].entry;
  out->server = server;
  out->search = catalog.charts[0].search.c_str();
  songlib_name_songs(out, 1);
  out->search = nullptr;  // it goes with the catalog, and the places in it
  memset(out->names, 0, sizeof out->names);
  return true;
}

std::string online_player() {
  if (!g.started) return "";
  Lock lock(g.mutex);
  return g.connected && !g.current.token.empty() ? g.current.id : "";
}
std::string online_site() { return site(); }
std::string online_avatar(NetClient& net, const std::string& url, const std::atomic<bool>& cancel) { return avatar(net, url, cancel); }
Presence::Reply online_authorized(NetClient& net, const NetRequest& request, const std::string& player) {
  Presence::Reply reply;
  Answer answer = authorized(net, request, player, &reply.bearer);
  if (reply.bearer.empty()) return reply;
  reply.status = answer.status;
  reply.json = std::move(answer.json);
  return reply;
}

std::string online_room_session(NetClient& net, const std::string& player, bool renew, const std::atomic<bool>& cancel, std::string* session) {
  std::string token;
  {
    Lock lock(g.mutex);
    if (g.current.token.empty() || g.current.id != player) return "SIGN_IN_REQUIRED";
    token = g.current.token;
    *session = g.session;
  }
  // Without one, the site did not answer when the player signed in, or has refused the last.
  if (!renew && !session->empty()) return "";
  const Answer answer = trade(net, token, cancel, session);
  Lock lock(g.mutex);
  if (g.current.token != token) return "SIGN_IN_REQUIRED";
  if (answer.status == 401) {  // OnlineManager.Expire
    forget(g.current.id);
    g.expired = g.plate_wanted = true;
    g.wake.notify_all();
  }
  // Nothing is wrong with the sign-in then. Upstream asks for it anew all the same.
  if (answer.outcome == OFFLINE || answer.status >= 500) return "AUTH_UNAVAILABLE";
  if (answer.outcome != OK) return "AUTH_REQUIRED";
  g.session = *session;
  return "";
}

bool online_read_chart(const std::string& source, const std::string& json, OtpvSongEntry* out) {
  Catalog one;
  one.id = source;
  size_t at = 0;
  JsonReader in([&](char* to, int size) {
    const size_t n = json.copy(to, (size_t)size, at);
    at += n;
    return (int)n;
  });
  if (!read_chart(in, &one) || one.charts.empty()) return false;
  OtpvSongEntry& e = one.charts[0].entry;
  e.server = server_number(source);
  e.search = one.charts[0].search.c_str();
  songlib_name_songs(&e, 1);
  e.search = nullptr;
  memset(e.names, 0, sizeof e.names);
  *out = e;
  return true;
}

int online_read_blocks(const std::string& json, OnlineBlock out[ONLINE_MAX_BLOCKS]) {
  Json v;
  if (!json_parse(json, &v)) return 0;
  const std::vector<OnlineBlock> all = read_blocks(v["difficulties"]);
  const size_t n = std::min(all.size(), (size_t)ONLINE_MAX_BLOCKS);
  std::copy_n(all.begin(), n, out);
  return (int)n;
}

static std::atomic<void (*)(void)> at_stop[2];
void online_at_stop(void (*stop)(void)) {
  for (auto& at : at_stop) {
    void (*one)(void) = nullptr;
    if (at.compare_exchange_strong(one, stop) || one == stop) return;
  }
}

extern "C" {

int online_start(const char* data_dir, const char* seed_dir, const char* ca_file, const char* secret) {
  if (g.started || !data_dir) return 0;
  sync_make(g.mutex.native_handle(), nullptr);
  sync_make(g.publishing.native_handle(), nullptr);
  g.wake.make();
  don_looks_prepare();
  presence_prepare();
  if (!net_start(ca_file ? ca_file : "")) return 0;
  g.seed = seed_dir ? seed_dir : "";
  plates.set = PlateSet();
  plates.whole.clear();
  plates.opened = false;
  g.plate_version = g.don_version = 0;
  g.dir = std::string(data_dir) + "/online";
  g.secret = secret ? secret : "";
  otpv_mkdir(g.dir.c_str());
  g.accounts.clear();
  g.current = Account();
  g.session.clear();
  g.connected = g.presence = g.current_kept = g.last_guest = g.expired = false;
  g.line_wanted = g.line_chosen = g.list_wanted = g.plate_fresh = g.settings_wanted = g.mainland = false;
  g.root.clear();
  memset(&g.task, 0, sizeof g.task);
  use_settings("");
  g.accounts_unsaved = false;
  load_accounts();
  load_uploads();
  for (Excerpt& e : g.excerpts) e = Excerpt();
  g.bests.clear();
  g.own_lists.clear();
  g.bests_wanted = g.bests_ready = g.relist_wanted = g.dan_wanted = g.stages_wanted = g.stars_wanted = false;
  g.stop = g.prepare_cancel = g.preview_cancel = g.cover_cancel = g.picture_cancel = g.plate_cancel = g.login_cancel = false;
  g.pictures.clear();
  g.pictures_wanted.clear();
  g.plate_wanted = true;
  g.plate_busy = false;
  g.starting = State::LINE;
  if (!start_thread(&g.work_thread, work_main)) return 0;
  const bool song = start_thread(&g.song_thread, song_main);
  if (!song || !start_thread(&g.catalog_thread, catalog_main)) {
    {
      Lock lock(g.mutex);
      g.stop = true;
      g.wake.notify_all();
    }
    pthread_join(g.work_thread, nullptr);
    if (song) pthread_join(g.song_thread, nullptr);
    return 0;
  }
  g.started = true;
  return 1;
}

void online_stop(void) {
  if (!g.started) return;
  {
    Lock lock(g.mutex);
    g.stop = g.prepare_cancel = g.preview_cancel = g.cover_cancel = g.picture_cancel = g.plate_cancel = true;
    clear_login();
    g.login_job = State::NO_LOGIN;
    g.wake.notify_all();
  }
  stage_choose_stop();
  online_replays_stop();
  for (auto& at : at_stop)
    if (void (*const stop)(void) = at.exchange(nullptr)) stop();
  pthread_join(g.work_thread, nullptr);
  presence_stop();  // which that one begins
  pthread_join(g.song_thread, nullptr);
  pthread_join(g.catalog_thread, nullptr);
  write_accounts();
  online_free_library(g.library);
  g.library = nullptr;
  g.started = false;
  net_stop();
}

int online_enabled(void) { return g.started; }

void online_leave_front(int songs) {
  Lock lock(g.mutex);
  g.front = songs;
}

OnlineLibrary* online_take_library(void) {
  if (!g.started) return nullptr;
  Lock lock(g.mutex);
  OnlineLibrary* library = g.library;
  g.library = nullptr;
  return library;
}

void online_free_library(OnlineLibrary* library) {
  if (!library) return;
  if (library->songs) free(library->songs - library->front);
  songlib_free_index(&library->index);
  free(library->folders);
  free(library->lists);
  free(library->text);
  free(library);
}

int online_starting(char* text, int size) {
  if (!g.started) return 0;
  Lock lock(g.mutex);
  if (g.starting == State::LINE)
    snprintf(text, (size_t)size, "%s", tr(CHOOSING_LINE));
  else if (g.starting == State::LISTS)
    snprintf(text, (size_t)size, "%s", say(LOADING_LISTS, {std::string(SITE_NAME)}).now().c_str());
  else if (g.plate_wanted || g.plate_busy)
    snprintf(text, (size_t)size, "%s", tr("正在准备名牌…"));
  else
    return 0;
  return 1;
}

int online_connected(void) {
  Lock lock(g.mutex);
  return g.connected;
}

void online_set_line(int line) {
  Lock lock(g.mutex);
  if (g.line == line) return;
  g.line = line;
  g.line_wanted = true;
  g.wake.notify_all();
}

int online_line(void) { return g.mainland ? ONLINE_LINE_MAINLAND : ONLINE_LINE_ORIGIN; }

int online_begin_task(int task) {
  Lock lock(g.mutex);
  if (g.task) return 0;
  g.task_said = Line();
  if (!g.started) {
    g.task_said = say(N_("失败（没有网络）"));
    return 1;
  }
  if (task == ONLINE_TASK_SIGN_OUT) {  // OnlineManager.ForgetAsync
    const Account account = g.current;
    if (!account.token.empty()) {
      g.current_kept = true;  // the one below is enough
      forget(account.id);
      g.logouts.push_back(account.token);
      g.plate_wanted = true;
    }
    g.task_said = say(account.token.empty() ? N_("1P 未登录。") : N_("1P 已退出登录。"));
    g.wake.notify_all();
    return 1;
  }
  g.task = task;
  if (task == ONLINE_TASK_LIST) {
    g.list_wanted = true;
    g.task_said = say(CHOOSING_LINE);
  } else {
    g.login_job = State::CHECK;
    g.task_said = say(CHECKING_ACCOUNT);
  }
  g.wake.notify_all();
  return 1;
}

void online_task(OnlineTask* out) {
  Lock lock(g.mutex);
  out->running = g.task;
  put(out->text, g.task_said.now());
}

void online_forget_task(void) {
  Lock lock(g.mutex);
  g.task = ONLINE_TASK_NONE;
  g.task_said = Line();
}

int online_settings(OnlineSettings* out, int* version) {
  Lock lock(g.mutex);
  if (!g.settings_version || *version == g.settings_version) return 0;
  *out = g.settings;
  *version = g.settings_version;
  return 1;
}

void online_prepare(const OtpvSongEntry* song) {
  Lock lock(g.mutex);
  g.prepare_cancel = g.preview_cancel = g.cover_cancel = g.plate_cancel = true;
  g.preview_wanted = g.cover_wanted = false;
  g.picture_cancel = true;  // whoever still wants one asks again
  g.pictures_wanted.clear();
  g.cover_song.online_id[0] = 0;
  g.cover_folder.clear();
  memset(&g.prepare, 0, sizeof g.prepare);
  g.prepare_said = say(g.started ? CHECKING_SERVER : DOWNLOAD_FAILED);
  g.prepare.state = g.started ? 0 : -1;
  g.prepare_song = *song;
  g.prepare_wanted = g.started;
  g.wake.notify_all();
}

void online_cancel_prepare(void) {
  Lock lock(g.mutex);
  g.prepare_cancel = true;
  if (g.prepare_wanted) {  // not even begun
    g.prepare_wanted = false;
    g.prepare.state = -1;
    g.prepare_said = say(DOWNLOAD_FAILED);
  }
  g.wake.notify_all();
}

void online_prepare_state(OnlinePrepare* out) {
  Lock lock(g.mutex);
  *out = g.prepare;
  put(out->status, g.prepare_said.now());
}

void online_preview(const OtpvSongEntry* song) {
  if (!g.started) return;
  Lock lock(g.mutex);
  const char* id = song ? song->online_id : "";
  if (!strcmp(g.preview_song.online_id, id)) return;
  g.preview_cancel = true;
  Excerpt* here = song ? find_excerpt(id) : nullptr;
  if (here) here->used = ++g.excerpt_turn;
  g.preview_wanted = song && !here;
  if (g.preview_wanted) g.picture_cancel = true;
  if (song) g.preview_song = *song;
  else memset(&g.preview_song, 0, sizeof g.preview_song);
  if (g.preview_wanted) g.wake.notify_all();
}

int online_preview_ready(const OtpvSongEntry* song, char* path, int size, double* start) {
  Lock lock(g.mutex);
  const Excerpt* here = find_excerpt(song->online_id);
  if (!here) return 0;
  snprintf(path, (size_t)size, "%s", excerpt_path(here).c_str());
  *start = here->whole.empty() ? 0 : song->demo_start;
  return 1;
}

int online_cover(const OtpvSongEntry* song, char* path, int size) {
  if (!g.started) return 0;
  Lock lock(g.mutex);
  const auto known = g.covers.find(song->online_id);
  if (known != g.covers.end()) {
    snprintf(path, (size_t)size, "%s", known->second.c_str());
    return !known->second.empty();
  }
  if (!strcmp(g.cover_song.online_id, song->online_id)) return 0;
  g.cover_song = *song;
  g.cover_folder.clear();
  g.cover_cancel = true;  // of the one before
  g.cover_wanted = g.picture_cancel = true;
  g.wake.notify_all();
  return 0;
}

int online_folder_cover(const OtpvFolder* folder, char* path, int size) {
  if (!g.started || !folder->cover[0]) return -1;
  Lock lock(g.mutex);
  const auto known = g.covers.find(folder->cover);
  if (known != g.covers.end()) {
    snprintf(path, (size_t)size, "%s", known->second.c_str());
    return known->second.empty() ? -1 : 1;
  }
  if (g.cover_folder == folder->cover) return 0;
  if (!g.folder_covers.count(folder->cover)) return -1;
  g.cover_folder = folder->cover;
  g.cover_song.online_id[0] = 0;
  g.cover_cancel = true;
  g.cover_wanted = g.picture_cancel = true;
  g.wake.notify_all();
  return 0;
}

int online_picture(const char* url, char* path, int size) {
  if (!g.started || !url[0]) return -1;
  Lock lock(g.mutex);
  const auto known = g.pictures.find(url);
  if (known != g.pictures.end()) {
    snprintf(path, (size_t)size, "%s", known->second.c_str());
    return known->second.empty() ? -1 : 1;
  }
  if (std::find(g.pictures_wanted.begin(), g.pictures_wanted.end(), url) != g.pictures_wanted.end()) return 0;
  g.pictures_wanted.push_back(url);
  g.wake.notify_all();
  return 0;
}

void online_ask_stars(void) {
  if (!g.started) return;
  Lock lock(g.mutex);
  const auto now = std::chrono::steady_clock::now();
  if (g.stars_at != std::chrono::steady_clock::time_point() && now - g.stars_at < std::chrono::minutes(10)) return;
  g.stars_at = now;
  g.stars_wanted = true;
  g.wake.notify_all();
}

int online_stars(void) {
  Lock lock(g.mutex);
  return g.stars;
}

void online_ask_vote(const OtpvSongEntry* song) {
  Lock lock(g.mutex);
  g.my_vote = ONLINE_VOTE_UNKNOWN;
  g.vote_id = song->online_id;
  g.vote_song = *song;
  g.vote_ask_wanted = g.started && !g.current.token.empty();
  g.wake.notify_all();
}

int online_my_vote(void) {
  Lock lock(g.mutex);
  return g.my_vote;
}

void online_vote(const OtpvSongEntry* song, int value) {
  Lock lock(g.mutex);
  if (!g.started || g.current.token.empty()) return;
  g.votes.emplace_back(*song, value);
  g.vote_id = song->online_id;
  g.my_vote = value;
  g.wake.notify_all();
}

int online_song_blocks(const OtpvSongEntry* song, OnlineBlock out[ONLINE_MAX_BLOCKS]) {
  Record r;
  if (!g.started || !song->server || !read_record(*song, &r)) return 0;
  std::copy(r.sides.begin(), r.sides.end(), out);
  return (int)r.sides.size();
}

const OnlineBlock* online_seat_block(const OnlineBlock* blocks, int count, int course, int seat, int together) {
  unsigned sides = 0;
  for (int i = 0; i < count; ++i)
    if (blocks[i].course == course) sides |= 1u << blocks[i].side;
  const int side = ot::tja::seat_side(sides, seat, together != 0);
  for (int i = 0; i < count; ++i)
    if (blocks[i].course == course && blocks[i].side == side) return &blocks[i];
  return nullptr;
}

int online_submit(const OtpvSongEntry* song, const OnlinePlay* play) {
  if (!g.started || !song || !song->server || play->course < 0 || play->course >= OTPV_MAX_COURSES) return 0;
  const int server = song->server == 1 ? 1 : 2;
  std::string player;
  bool client;
  {
    Lock lock(g.mutex);
    player = g.current.id;
    client = g.names_client[server];
  }
  Record r;
  if (player.empty() || !read_record(*song, &r) || r.block_of(*play).id <= 0) return 0;
  const std::string body = score_body(r, play, client) + "}";
  Upload u;
  // The key is the play's for good, so a play sent twice is still one score.
  u.key = upload_key(body);
  u.account = queue_account(song->server, player);
  u.song = song->online_id;
  u.chart = r.block_of(*play).hash;
  u.audio = r.audio.hash;
  u.server = server;
  if (play->match && play->match[0]) {
    if (!is_hex(play->match, 32)) return 0;
    u.match = play->match;
    u.match_seat = play->match_seat == 2 ? 2 : 1;
  }
  return keep_upload(&u, body);
}

int online_takes_remote(const OtpvSongEntry* song) {
  Lock lock(g.mutex);
  return song->server && g.takes_remote[song->server == 1 ? 1 : 2];
}

int online_submit_dan(int server, const char* course, int verdict, int count, const OtpvSongEntry* const* songs, const OnlinePlay* plays) {
  std::string player;
  bool client;
  {
    Lock lock(g.mutex);
    if (!g.started || !g.connected) return 0;
    player = g.current.id;
    client = g.names_client[server == 1 ? 1 : 2];
  }
  if (player.empty() || !is_id(course)) return 0;
  std::string body = "{\"courseId\":" + json_quote(course) + ",\"verdict\":" + std::to_string(verdict) + ",\"scores\":[";
  for (int i = 0; i < count; ++i) {
    // OnlineClient.DanAttemptScore: the score as it goes up alone, and what else the server checks then.
    Record r;
    const OnlinePlay& play = plays[i];
    const bool known = songs[i]->server == server && read_record(*songs[i], &r) && r.block_of(play).id > 0;
    body += i ? "," : "";
    body += known ? score_body(r, &play, client) + ",\"chartHash\":" + json_quote(r.block_of(play).hash) + ",\"audioHash\":" + json_quote(r.audio.hash) + "}" : "null";
  }
  Upload u;
  u.key = upload_key(body);
  u.account = queue_account(server, player);
  u.song = course;
  u.server = server;
  u.dan = std::max(1LL, (long long)time(nullptr));
  return keep_upload(&u, body + "]}");
}

char* online_dans(int server) {
  Lock lock(g.mutex);
  const std::string& list = g.dans[server == 1 ? 1 : 2];
  return list.empty() ? nullptr : strdup(list.c_str());
}

int online_dans_version(void) {
  Lock lock(g.mutex);
  return g.dans_version;
}

int online_find_dan(int server, const char* code) {
  Lock lock(g.mutex);
  if (!g.started || !g.connected) return 0;
  g.dan_server = server;
  g.dan_code = code;
  g.dan_state = 0;
  g.dan_wanted = true;
  g.wake.notify_all();
  return 1;
}

int online_found_dan(char** text) {
  Lock lock(g.mutex);
  *text = g.dan_state ? strdup((g.dan_state > 0 ? g.dan_found : g.dan_said.now()).c_str()) : nullptr;
  return g.dan_state;
}

int online_bests(OtpvSongEntry* songs, int count, OtpvScoreIndex* index) {
  Lock lock(g.mutex);
  if (!g.bests_ready) return 0;
  songlib_clear_bests(songs, count, index);
  const OtpvScorePlace* const end = index->places + index->count;
  for (const auto& played : g.bests) {
    const Best& best = played.second;
    for (const OtpvScorePlace* p = songlib_place(index, best.key); p && p < end && p->key == best.key; ++p) {
      OtpvCourseInfo* c = p->song < count ? &songs[p->song].courses[p->course] : nullptr;
      if (!c || c->side != best.side) continue;
      c->best_score = best.score;
      c->best_crown = best.crown;
      c->best_rank = best.rank;
      memcpy(c->best_counts, best.counts, sizeof c->best_counts);
      c->has_counts = 1;
      index->scored[p->song] = 1;
    }
  }
  return 1;
}

int online_has_bests(void) {
  Lock lock(g.mutex);
  return g.bests_ready;
}

int online_best_score(const OtpvSongEntry* song, int course, int side) {
  if (!song->server) return 0;
  Lock lock(g.mutex);
  const auto best = g.bests.find(best_key(song->server, song->online_id, course, side > 0 ? side : 0));
  return g.bests_ready && best != g.bests.end() ? best->second.score : 0;
}

int online_bests_version(void) {
  Lock lock(g.mutex);
  return g.bests_version;
}

// With the mutex held: whether who plays is not among the accounts kept here.
static bool plays_once() {
  return !g.current.token.empty() &&
         std::none_of(g.accounts.begin(), g.accounts.end(), [](const Account& a) { return a.id == g.current.id; });
}

int online_accounts(OnlineAccount* out, int max) {
  Lock lock(g.mutex);
  int n = 0;
  if (n < max && plays_once()) {  // LoginPanel.Begin
    out[n] = shown(g.current);
    out[n++].once = 1;
  }
  std::vector<Account> sorted = g.accounts;
  std::sort(sorted.begin(), sorted.end(), [](const Account& a, const Account& b) { return a.used > b.used; });
  for (const Account& a : sorted)
    if (n < max) out[n++] = shown(a);
  return n;
}

int online_current(OnlineAccount* out) {
  Lock lock(g.mutex);
  if (g.current.token.empty()) return 0;
  if (out) *out = shown(g.current);
  return 1;
}

int online_last_was_guest(void) {
  Lock lock(g.mutex);
  return g.last_guest;
}

void online_use_guest(void) {
  Lock lock(g.mutex);
  unseat();
  g.last_guest = g.plate_wanted = true;
  ask_lists();
  save_accounts();
  g.wake.notify_all();
}

void online_use_account(const char* id) {
  Lock lock(g.mutex);
  if (g.current.id == id && plays_once()) {
    g.login_account = g.current;
    g.login_save = false;
    begin_login(State::USE_ACCOUNT, ONLINE_LOGIN_WORKING);
    return;
  }
  for (const Account& a : g.accounts)
    if (a.id == id) {
      g.login_account = a;
      g.login_save = true;
      begin_login(State::USE_ACCOUNT, ONLINE_LOGIN_WORKING);
      return;
    }
  // The account centre has refused it since the panel listed it.
  begin_login(State::NO_LOGIN, ONLINE_LOGIN_FAILED);
  g.login_said = say(N_("登录已过期"));
}

void online_authorize(void) {
  online_login_cancel();
  Lock lock(g.mutex);
  begin_login(State::AUTHORIZE, ONLINE_LOGIN_ASKING);
}

void online_sign_in(int save) {
  Lock lock(g.mutex);
  if (g.login.state != ONLINE_LOGIN_AUTHORIZED) return;
  const OnlineAccount who = g.login.who;
  g.login_save = save != 0;
  begin_login(State::SIGN_IN, ONLINE_LOGIN_WORKING);
  g.login.who = who;
}

void online_login_cancel(void) {
  Lock lock(g.mutex);
  // Authorized, and then not wanted after all.
  if (g.login.state == ONLINE_LOGIN_AUTHORIZED) g.logouts.push_back(g.login_account.token);
  clear_login();
  if (g.login_job != State::CHECK) g.login_job = State::NO_LOGIN;
  g.wake.notify_all();
}

void online_login_state(OnlineLogin* out) {
  Lock lock(g.mutex);
  if (poll_due()) g.plate_cancel = true;  // the plates' files may take long; they go on after the poll
  *out = g.login;
  put(out->message, g.login_said.now());
}

int online_take_expired(void) {
  Lock lock(g.mutex);
  const bool was = g.expired;
  g.expired = false;
  return was;
}

void online_language_changed(void) {
  if (!g.started) return;
  Lock lock(g.mutex);
  g.plate_wanted = true;
  g.wake.notify_all();
}

int online_don(DonDress* out, int* version) {
  if (!g.started) return 0;
  Lock lock(g.mutex);
  if (*version == g.don_version) return 0;
  *out = g.don;
  *version = g.don_version;
  return 1;
}

int online_last_don(const char* account, DonDress* out) {
  if (!g.started) return 0;
  const Json last = don_looks_recall(looks_path(), account);
  return last.type == Json::OBJECT && don_look_dress(last, don_file, out);
}

int online_plate(int side, OnlinePlate* out, int* version) {
  Lock lock(g.mutex);
  if (*version == g.plate_version) return 0;
  *out = g.plates[side];
  *version = g.plate_version;
  return 1;
}

int online_plain_plate(int side, OnlinePlate* out) {
  Lock lock(g.mutex);
  if (!g.plate_version) return 0;
  *out = g.plain_plates[side];
  return 1;
}

void online_partner(const char* id, int side) {
  if (!g.started) return;
  Lock lock(g.mutex);
  if (g.partner.id != id || g.partner.side != side) {
    if (g.partner.has_plate || g.partner.has_don) ++g.partner.version;
    g.partner.id = is_id(id) ? id : "";
    g.partner.side = side;
    g.partner.has_plate = g.partner.has_don = false;
  }
  g.partner.wanted = !g.partner.id.empty() && (!g.partner.has_plate || !g.partner.has_don);
  g.partner.asking = g.partner.wanted;
  if (g.partner.wanted) g.wake.notify_all();
}

int online_partner_look(OnlinePlate* plate, DonDress* dress, int* version) {
  if (!g.started) return 0;
  Lock lock(g.mutex);
  if (*version != g.partner.version && g.partner.has_plate) *plate = g.partner.plate;
  if (*version != g.partner.version && g.partner.has_don) *dress = g.partner.don;
  *version = g.partner.version;
  return (g.partner.has_plate ? ONLINE_PARTNER_PLATE : 0) | (g.partner.has_don ? ONLINE_PARTNER_DON : 0) | (g.partner.asking ? ONLINE_PARTNER_ASKED : 0);
}

}  // extern "C"
