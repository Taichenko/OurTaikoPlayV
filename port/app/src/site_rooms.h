// SiteRooms.cs: what the site's room servers have in common on the game's side, マルチ演奏's (multi.h) and remote
// two-player play's: where the site says the server is, the session its stream signs in with, and a room's song.
#ifndef OTPV_SITE_ROOMS_H
#define OTPV_SITE_ROOMS_H

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

int rooms_server_of(const char* source);  // EndpointOf: a source's OtpvSongEntry.server, 0 for one this game does not know
const char* rooms_source_of(int server);  // SourceOf: "fanmade", "official", "" for a local song's
// A source's chart in the game's own lists, NULL when it is not there.
const OtpvSongEntry* rooms_listed(const OtpvSongEntry* songs, int count, const char* source, const char* chart);

#ifdef __cplusplus
}

#include <atomic>
#include <string>

#include "json.h"
#include "net.h"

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

// online.cpp's, for these.
std::string online_site();
std::string online_room_session(NetClient& net, const std::string& player, bool renew, const std::atomic<bool>& cancel, std::string* session);
bool online_read_chart(const std::string& source, const std::string& json, OtpvSongEntry* out);
// Whoever keeps a room open says how it is ended when the online side stops. Not called by name, so that a package in
// which nobody opens one does without all of it.
void online_at_stop(void (*stop)(void));
#endif

#endif  // OTPV_SITE_ROOMS_H
