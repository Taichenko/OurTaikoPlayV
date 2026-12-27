// RemoteSession.cs without a thread, a clock or a network of its own: the way into a room of two, the room as the server
// last described it, the way back into it when the connection breaks, and the song that is played there (remote_link.h).
// remote.cpp runs it; a test gives it all of those.
#ifndef OTPV_REMOTE_SESSION_H
#define OTPV_REMOTE_SESSION_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "remote_link.h"
#include "room_services.h"
#include "site_rooms.h"

// What the line's own thread does for the clock (LiveConnection): it asks the time, takes the answers, and finds out
// when nothing comes any more. The session makes it anew between two lines, when no such thread is there.
struct RemoteWatch {
  RemoteClock clock;
  RemotePings pings;
  int stream;  // for the real line

  static const size_t PING_MOST = 16;
  // What is due: a ping to be sent, whose size this returns, and whether the line is dead.
  size_t work(double now, uint8_t ping[PING_MOST], bool* silent);
  void leaving(const uint8_t* message, size_t size, double now);  // as it is written
  bool arrived(const uint8_t* message, size_t size, double now);  // true: an answer to a ping, for nobody else
};

class RemoteSession final : private RemoteLinkHost {
 public:
  // `tell` is given what passes, after the room it belongs to is in state(). `last_words`: called before the room is
  // left, for whoever still has something to say().
  RemoteSession(const RoomServices& services, const RemoteSaid& join, std::function<void(const RemoteEvent&)> tell, std::function<void()> last_words = [] {});
  ~RemoteSession();
  RemoteSession(const RemoteSession&) = delete;
  RemoteSession& operator=(const RemoteSession&) = delete;

  bool step();                    // Update: what is to be done now; false once it is over
  void say(const RemoteSaid& s);  // of the game's round, as in REMOTE_SAY_*; takes `flipped`, which is of malloc
  void leave();                   // Leave
  void stop();                    // at once
  const RemoteState& state() const { return state_; }
  RemoteWatch& watch() { return watch_; }

  // The own drum: how many strikes of the round are here, -1 when nothing of it is wanted, and more of them.
  int reported(int round) const { return link_ && !link_->over() && link_->round() == round ? link_->reported() : -1; }
  bool report(int round, const OnlineInput* more, int count, double progress_ms, double at) {  // false: no memory; again later
    return reported(round) < 0 || link_->report(more, count, progress_ms, at);
  }
  // The game has looked at the state with this RemoteState.arrays, and at none before it any more.
  void seen(unsigned arrays);
  bool never_sat() const { return step_ == OVER && is_seat() && !state_.has_room; }  // NeverSat, for the hall

 private:
  enum Step { FIND, SIGN_IN, JOIN, ONLINE, WAIT, OVER };
  bool online() const override { return step_ == ONLINE; }
  double now() const override { return s_.now(s_.user); }
  const RemoteClock& clock() const override { return watch_.clock; }
  void send(const RemoteSaid& said) override;
  void log(const std::string& line) const override { s_.log(s_.user, ("remote: " + line).c_str()); }
  void retire(void* array) override;

  bool is_seat() const { return join_.target == REMOTE_JOIN_SEAT; }
  bool joined() const { return !token_.empty(); }
  double gives_up_at() const { return joined() ? lost_at_ + reconnect_sec_ : ticket_by_; }
  RemoteLink* playing() const { return state_.has_match ? link_.get() : nullptr; }
  void find();
  void sign_in(bool renew);
  void signed_in();
  void open(const char* session);
  void write(const RemoteSaid& said);
  void hear();
  void take(const RoomHeard& heard);
  void take_room(double at);
  void resume(uint32_t acknowledged);
  void drop();
  void lost(const std::string& code);
  void close(const std::string& code, bool told = false);
  void event(int kind, const char* code = "", int seat = -1);
  void show();

  const RoomServices s_;
  const RemoteSaid join_;
  const std::function<void(const RemoteEvent&)> tell_;
  const std::function<void()> last_words_;
  RemoteState state_ = {};
  RemoteWatch watch_;
  std::unique_ptr<RemoteTold> told_;
  std::unique_ptr<RemoteLink> link_;  // the last song's too, until the next one loads
  std::vector<double> measured_;
  Step step_ = FIND;
  std::string url_;
  int protocol_ = 0;
  void* line_ = nullptr;
  bool renewed_ = false, joined_again_ = false;
  double ticket_by_;
  double join_by_ = 0, retry_at_ = 0, leave_by_;
  double lost_at_;  // NaN while it is not
  std::string token_;
  double reconnect_sec_ = 15;
  uint32_t acknowledged_ = 0;
  RemoteSaid pick_ = {}, unpick_ = {}, setup_ = {}, again_ = {};  // asked for in this phase; `kind` 0: nothing
  RoomSong song_;
  std::vector<std::pair<void*, unsigned>> retired_;  // and the first state without it
};

#endif  // OTPV_REMOTE_SESSION_H
