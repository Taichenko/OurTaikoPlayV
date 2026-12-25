// Presence.cs: tells the site that the player is here and what they are doing, and hears from it which of the players
// they follow, and who follow them back, have come. Requests, JSON and pictures are a thread's of its own, which there
// is only once somebody is signed in at a site that answers; the calls here come from the game's and never wait.
#ifndef OTPV_PRESENCE_H
#define OTPV_PRESENCE_H

#ifdef __cplusplus
extern "C" {
#endif

// PresenceActivity, in the site's own words; "" and 0 for what it does not have.
typedef struct {
  char kind[16];              // "menu", "song_select", "playing", "result", "dan"
  char source[16];            // "fanmade" or "official", with one of the two ids
  char chart[33], dan[33];
  char course[8], mode[16];   // "Oni", "single"
  int hold_sec;               // it stands by itself for so long: nothing more is sent meanwhile
} PresenceActivity;

// A friend came (FriendOnline), or the picture of one who did has.
typedef struct {
  char id[33];
  char name[128];    // may be ""
  int game;          // they opened the game; else they came to the website
  char picture[256]; // "" for the coming itself; then the rest but `id` is empty
} PresenceNews;

void presence_prepare(void);  // its lock; before the network starts (threads_vita.h)
void presence_begin(void);    // starts the thread; not for the game's to call, as it takes a while (online.cpp)
void presence_set(const PresenceActivity* activity);
int presence_take(PresenceNews* out);  // the next of the news, 0 for none
void presence_stop(void);     // the site is told that the player is gone; before the network stops

#ifdef __cplusplus
}

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "json.h"
#include "net.h"

// The reports of one seat (Presence.Seat, Pump, ReportAsync, Tell), without a clock, a thread or a network of its own.
class Presence {
 public:
  struct Reply {
    int status = 0;      // the site's; 0 without an answer of it
    Json json;           // NONE for one that is none
    std::string bearer;  // what the site was asked with, "" when it never was
  };
  struct Friend {
    std::string id, name, avatar;  // `avatar`: under the distribution root, "" without one
    bool game = false;
  };
  struct Site {
    std::function<std::string()> player;  // who plays, "" for nobody to speak for
    std::function<Reply(const std::string& player, const std::string& body)> report;
    std::function<void(const std::string& session, const std::string& bearer)> leave;
    std::function<void(const std::string& line)> log;
  };
  Presence(Site site, std::string session) : site_(std::move(site)), session_(std::move(session)) {}

  // Reports if it is time to. Returns who came.
  std::vector<Friend> look(double now, const PresenceActivity& activity);
  void leave();  // the player is gone
  const std::string& player() const { return player_; }
  bool failing() const { return said_ == FAILED; }

  static std::string body(const PresenceActivity& activity, const std::string& session);

 private:
  enum Said { NOTHING, REPORTED, FAILED, REFUSED, UNSUPPORTED };
  bool due(double now, const PresenceActivity& activity) const;
  std::vector<Friend> told(double now, const Json& came);
  void say(Said said, const std::string& line);

  Site site_;
  std::string session_, player_, bearer_;
  PresenceActivity reported_ = {};
  bool has_reported_ = false;
  double at_ = -1e12;
  int interval_ = 30;
  Said said_ = NOTHING;
  std::map<std::string, double> told_;
};

// online.cpp's, for the thread.
std::string online_player();  // the account that plays, once the site has answered in this run; "" for none
std::string online_site();
// Asks the site with the session of `player`, renewed once if it ran out.
Presence::Reply online_authorized(NetClient& net, const NetRequest& request, const std::string& player);
std::string online_avatar(NetClient& net, const std::string& url, const std::atomic<bool>& cancel);  // its file, "" without one
extern const char* const ONLINE_DISTRIBUTION;
#endif

#endif  // OTPV_PRESENCE_H
