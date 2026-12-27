// What two whole games play against each other in remote_play_server_test and remote_pair_server_test: one song, the site
// that has it (after room_site.h's), and the scores that reach it.
#ifndef DUEL_SITE_H
#define DUEL_SITE_H

#include <zlib.h>

#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "../src/net.h"
#include "room_site.h"

// ---------------------------------------------------------------- the song

// Two different sides, everything that is counted, a branch that a middling player's percentage decides, ten seconds.
#define SONG_HEAD "TITLE:Duel\nSUBTITLE:--Both\nBPM:240\nWAVE:x.ogg\nOFFSET:-1.5\n"
#define SONG_ONI(a, b) \
  "COURSE:Oni\nLEVEL:9\nBALLOON:5,8\n#START P1\n1010201020102210,\n3000400010201120,\n500000000008" a ",\n70000000800F1020,\n9000000000000000,\n0000000080001020,\n#SECTION\n" \
  "1212112211221122,\n#BRANCHSTART p,50,85\n#N\n1000200010002000,\n#E\n1010201010102010,\n#M\n1120112011201120,\n#BRANCHEND\n10C0201010102010,\n3000400030004000,\n#END\n" \
  "BALLOON:4,6\n#START P2\n2020102010201120,\n4000300020102210,\n600000000008" b ",\n70000000800F2010,\n9000000000000000,\n0000000080002010,\n#SECTION\n" \
  "2121221122112211,\n#BRANCHSTART p,50,85\n#N\n2000100020001000,\n#E\n2020102020201020,\n#M\n2210221022102210,\n#BRANCHEND\n20C0102020201020,\n4000300040003000,\n#END\n"
#define SONG_NORMAL \
  "COURSE:Normal\nLEVEL:5\nBALLOON:4,6\n#START\n1000100010002000,\n1000200030000000,\n500000000008000000000000,\n7000000080001000,\n9000000000000000,\n0000000080001000,\n" \
  "1010200010102000,\n1000200010002000,\n1010200010102000,\n3000300040004000,\n1010,\n#END\n"
static const char SONG[] = SONG_HEAD SONG_ONI("1000", "2000") SONG_NORMAL;
static const char OTHER_SONG[] = SONG_HEAD SONG_ONI("1010", "2000") SONG_NORMAL;  // one note more, for 1P
static const char NO_ONI[] = SONG_HEAD SONG_NORMAL;
static const std::string AUDIO = "the music, which nobody plays here", SITE = "https://net.ourtaiko.org";
static std::string ID(32, '7'), CHART = SITE + "/api/v2/sources/fanmade/charts/" + ID, s_chart;  // the last: another song's

static std::string sha(const std::string& data) {
  NetHash h;
  h.add(data.data(), data.size());
  std::string out;
  char two[3];
  for (unsigned char c : h.digest()) snprintf(two, sizeof two, "%02x", c), out += two;
  return out;
}
static std::string difficulty(int id, const char* course, const char* side, int level) {
  return "{\"id\":" + std::to_string(id) + ",\"chartHash\":\"v2:" + sha(std::to_string(id)) + "\",\"course\":\"" + course + "\",\"side\":\"" + side + "\",\"level\":" + std::to_string(level) +
         ",\"maker\":\"\",\"branching\":true}";
}
static std::string chart_json(const std::string& audio = AUDIO) {
  if (!s_chart.empty()) return s_chart;
  return "{\"id\":\"" + ID + "\",\"numberId\":7,\"title\":\"Duel\",\"subtitle\":\"--Both\",\"maker\":\"\",\"titleTranslations\":{\"zh\":\"对决\"},\"subtitleTranslations\":{},\"bpm\":240,"
         "\"offset\":-1.5,\"demoStart\":0,\"audioHash\":\"" + sha(audio) + "\",\"categoryIds\":[\"pop\"],\"difficulties\":[" +
         difficulty(11, "Oni", "p1", 9) + "," + difficulty(12, "Oni", "p2", 8) + "," + difficulty(13, "Normal", "single", 5) + "]}";
}
static std::string gzip(const std::string& data) {
  z_stream z = {};
  deflateInit2(&z, 6, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY);
  std::string out(deflateBound(&z, data.size()) + 32, 0);
  z.next_in = (Bytef*)data.data(), z.avail_in = (uInt)data.size();
  z.next_out = (Bytef*)&out[0], z.avail_out = (uInt)out.size();
  deflate(&z, Z_FINISH);
  out.resize(z.total_out);
  deflateEnd(&z);
  return out;
}

// ---------------------------------------------------------------- the site

static std::map<std::string, std::string> pages;  // with site_mutex
static std::vector<std::string> scores;           // the bodies that went up, likewise
static std::string resource(const std::string& data, const char* extension, const char* type) {
  const std::string path = "fanmade/" + sha(data) + extension;
  pages["https://mirror.example/" + path] = data;
  return "{\"path\":\"" + path + "\",\"sha256\":\"" + sha(data) + "\",\"size\":" + std::to_string(data.size()) + ",\"contentType\":\"" + type + "\"}";
}
// The song's files as this player's site has them.
static void site_has(const std::string& tja, const std::string& audio) {
  std::lock_guard<std::mutex> lock(site_mutex);
  pages[CHART + "?by=id"] = chart_json(audio);
  pages[CHART + "/resources"] = "{\"chartId\":\"" + ID + "\",\"resources\":{\"tja\":" + resource(tja, ".tja", "text/plain") + ",\"audio\":" + resource(audio, ".ogg", "audio/ogg") + "}}";
}
static void site_opens(bool takes_remote) {
  pages[SITE + "/api/v2/distribution/source"] = "{\"baseUrl\":\"https://mirror.example/\"}";
  pages[SITE + "/api/v2/game/sources?parts=catalog,dans"] =
      gzip(std::string("{\"sources\":[{\"id\":\"fanmade\",\"name\":\"Fanmade\",\"catalog\":{\"categories\":[{\"id\":\"pop\",\"title\":\"Pop\",\"titleTranslations\":{},\"genre\":\"J-POP\"}],\"charts\":[") + chart_json() + "],\"playlists\":[],\"genreFrame\":10," +
           (takes_remote ? "\"remoteScoreMatchVersion\":1," : "") + "\"danVersion\":1}}]}");
  site_more = [](const NetRequest& r, NetReply* out) {
    if (r.method == "POST" && r.url == SITE + "/api/v2/sources/fanmade/game/scores") {
      scores.push_back(std::string(1, r.bearer[0]) + " " + r.body);
      out->body = "{\"id\":\"s\",\"songId\":\"" + ID + "\",\"course\":\"Oni\",\"side\":\"p1\",\"score\":1,\"good\":1,\"ok\":0,\"bad\":0,\"drumroll\":0,\"max_combo\":1,\"ClearStatus\":1,\"scoreRank\":1,\"isLatest\":true}";
      return true;
    }
    const auto at = pages.find(r.url);
    if (at == pages.end()) return false;
    out->body = at->second;
    return true;
  };
}
static size_t scores_sent() {
  std::lock_guard<std::mutex> lock(site_mutex);
  return scores.size();
}

#endif  // DUEL_SITE_H
