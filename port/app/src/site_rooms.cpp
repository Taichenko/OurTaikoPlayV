#include "site_rooms.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>

#include "online.h"

namespace {

const char* const SOURCES[] = {"", "fanmade", "official"};  // by OtpvSongEntry.server

// JTokenType.Integer; `none` for anything else.
int whole(const Json& v, int none) {
  return v.is_number() && v.number == std::floor(v.number) && std::fabs(v.number) <= INT_MAX ? (int)v.number : none;
}

}  // namespace

extern "C" {

int rooms_server_of(const char* source) { return !strcmp(source, SOURCES[1]) ? 1 : !strcmp(source, SOURCES[2]) ? 2 : 0; }
const char* rooms_source_of(int server) { return server == 1 || server == 2 ? SOURCES[server] : ""; }

const OtpvSongEntry* rooms_listed(const OtpvSongEntry* songs, int count, const char* source, const char* chart) {
  const int server = rooms_server_of(source);
  for (int i = 0; server && i < count; ++i)
    if (songs[i].server == server && !strcmp(songs[i].online_id, chart)) return &songs[i];
  return nullptr;
}

const OtpvSongEntry* rooms_song_for(const OtpvSongEntry* song, int described, const char* source, const char* chart, const OtpvSongEntry* listed, int count,
                                    const char** code) {
  *code = "";
  if (song) return song;
  if (source[0] && !described) song = rooms_listed(listed, count, source, chart);
  if (!song) *code = source[0] && !rooms_server_of(source) ? "SOURCE_UNKNOWN" : "CHART_NOT_FOUND";
  return song;
}

int64_t rooms_left_ms(int64_t deadline_ms, int64_t server_ms, double since_sec) {
  if (deadline_ms <= 0) return -1;
  const double left = (double)deadline_ms - (double)server_ms - since_sec * 1000;
  return left > 0 ? left < 9e18 ? (int64_t)left : INT64_MAX : 0;
}

}  // extern "C"

std::string rooms_find(const std::string& path, int newest, const std::atomic<bool>& cancel, RoomServer* out) {
  if (!online_enabled()) return "NOT_AVAILABLE";
  NetReply reply;
  {
    NetClient net;  // its connection is of no use afterwards
    NetRequest request;
    request.url = online_site() + path;
    request.limit = 64 << 10;
    reply = net.send(request, cancel);
  }
  if (reply.status == 404) return "NOT_AVAILABLE";
  if (reply.status < 200 || reply.status >= 300) return "SERVER_UNREACHABLE";
  Json& v = out->reply;
  v = Json();
  if (!json_parse(reply.body, &v) || v.type != Json::OBJECT) return "SERVER_UNREACHABLE";
  std::string url = v["url"].type == Json::STRING ? v["url"].text : "";
  const char* const BLANK = " \t\r\n\v\f";
  url.erase(0, std::min(url.find_first_not_of(BLANK), url.size()));
  url.erase(url.find_last_not_of(BLANK) + 1);
  while (!url.empty() && url.back() == '/') url.pop_back();
  if (url.empty()) return "NOT_AVAILABLE";
  // "protocol" is the oldest version a game may speak, "maxProtocol" the newest the server does; one that names only
  // the first speaks that alone.
  const int oldest = whole(v["protocol"], 1);
  if (oldest > newest) return "UPDATE_REQUIRED";
  out->url = url;
  out->protocol = std::max(1, std::min(newest, whole(v["maxProtocol"], oldest)));
  return "";
}

std::string rooms_player() {
  OnlineAccount who;
  return online_enabled() && online_current(&who) ? who.id : "";
}

std::string rooms_session(const std::string& player, bool renew, const std::atomic<bool>& cancel, std::string* session) {
  if (!online_enabled() || player.empty()) return "SIGN_IN_REQUIRED";
  NetClient net;
  return online_room_session(net, player, renew, cancel, session);
}

std::string rooms_song(const std::string& source, const std::string& chart, const std::string& json, OtpvSongEntry* out) {
  if (!rooms_server_of(source.c_str())) return "SOURCE_UNKNOWN";
  return online_read_chart(source, json, out) && chart == out->online_id ? "" : "CHART_NOT_FOUND";
}

bool RoomSong::follow(const char* source, const char* chart, const uint8_t* json, size_t size, OtpvSongEntry* out, std::string* code) {
  if (source_ == source && chart_ == chart && json_.size() == size && (!size || !memcmp(json_.data(), json, size))) return false;
  source_ = source;
  chart_ = chart;
  json_.assign((const char*)json, size);
  described_ = size != 0;
  *code = size ? rooms_song(source_, chart_, json_, out) : "";
  has_ = size && code->empty();
  return true;
}
