// SiteRooms.cs: what the site's room servers have in common on the game's side, マルチ演奏's (multi.h) and remote
// two-player play's: where the site says the server is, the session its stream signs in with, and a room's song.
#ifndef OTPV_SITE_ROOMS_H
#define OTPV_SITE_ROOMS_H

#include <stdint.h>

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

int rooms_server_of(const char* source);  // EndpointOf: a source's OtpvSongEntry.server, 0 for one this game does not know
const char* rooms_source_of(int server);  // SourceOf: "fanmade", "official", "" for a local song's
// A source's chart in the game's own lists, NULL when it is not there.
const OtpvSongEntry* rooms_listed(const OtpvSongEntry* songs, int count, const char* source, const char* chart);
// The room's song of `source` ("" for none) and `chart`: `song`, which was read from the room's description, or one of the
// lists where the room described none. NULL, and why in `code`, when this game cannot have it.
const OtpvSongEntry* rooms_song_for(const OtpvSongEntry* song, int described, const char* source, const char* chart, const OtpvSongEntry* listed, int count,
                                    const char** code);
// What is left of a phase that ends at `deadline_ms`, so long after the server said that it is `server_ms`; -1 without an end.
int64_t rooms_left_ms(int64_t deadline_ms, int64_t server_ms, double since_sec);

#ifdef __cplusplus
}

#include <atomic>
#include <string>

#include "json.h"
#include "net.h"
#include "online.h"

// These wait for the net, on a thread that may, and give up soon after `cancel`. They return "" or a code: the site's
// word for what went wrong, or the game's own (RemoteSession.ClosedCode and Multi.csv's "error." have the list).

struct RoomServer {
  std::string url;
  int protocol = 0;  // to join with
  Json reply;        // the whole answer, for a server the site says more of
};
// AskAsync: `path` is the site's route that names it ("/api/v2/game/multiplay", "/api/v2/game/duo"), `newest` the
// newest version of its protocol this game speaks.
std::string rooms_find(const std::string& path, int newest, const std::atomic<bool>& cancel, RoomServer* out);
// SessionAsync: the game session of `player`, while it is still they who play. `renew`: another one than the last.
std::string rooms_session(const std::string& player, bool renew, const std::atomic<bool>& cancel, std::string* session);
std::string rooms_player();  // who plays, "" for a guest
// SongOf for a chart that the room describes (`json`): it is then ready for online_prepare. It has the titles of the
// language now, no search text, and no folder of its own.
std::string rooms_song(const std::string& source, const std::string& chart, const std::string& json, OtpvSongEntry* out);
// The same over the snapshots of a room, each of which describes the song again: it is read once.
class RoomSong {
 public:
  // True when it is another than the last time: then `out`, has() and described() are its, and `code` says why has() is not.
  bool follow(const char* source, const char* chart, const uint8_t* json, size_t size, OtpvSongEntry* out, std::string* code);
  int has() const { return has_; }
  int described() const { return described_; }

 private:
  std::string source_, chart_, json_;
  int has_ = 0, described_ = 0;
};

// online.cpp's, for these.
std::string online_site();
std::string online_room_session(NetClient& net, const std::string& player, bool renew, const std::atomic<bool>& cancel, std::string* session);
bool online_read_chart(const std::string& source, const std::string& json, OtpvSongEntry* out);
int online_read_blocks(const std::string& json, OnlineBlock out[ONLINE_MAX_BLOCKS]);  // the sides of the courses of the same
// Whoever keeps a room open says how it is ended when the online side stops; there are two. Not called by name, so that a package in
// which nobody opens one does without all of it.
void online_at_stop(void (*stop)(void));
#endif

#endif  // OTPV_SITE_ROOMS_H
