// MultiSession.cs without a thread, a clock or a network of its own: the way into a room, the room as the server last
// described it, and the way back into it when the connection breaks. multi.cpp runs it; a test gives it all of those.
#ifndef OTPV_MULTI_SESSION_H
#define OTPV_MULTI_SESSION_H

#include <functional>
#include <memory>
#include <string>

#include "multi.h"
#include "multi_wire.h"
#include "site_rooms.h"

class MultiSession {
 public:
  struct Server {  // where it is, kept from one join to the next (MultiSession.address, JoinProtocol)
    std::string url;
    int protocol = 0;
  };
  // `tell` is given what passes, after the room it belongs to is in state(). `last_words`: called before the room is
  // left, for whoever still has something to say().
  MultiSession(const MultiServices& services, const MultiSaid& join, Server* server, std::function<void(const MultiEvent&)> tell,
               std::function<void()> last_words = [] {});
  ~MultiSession() { close(); }
  MultiSession(const MultiSession&) = delete;
  MultiSession& operator=(const MultiSession&) = delete;

  bool step();                   // what is to be done now; false once it is over
  void say(const MultiSaid& s);  // lost while there is no connection
  void leave();                  // LeaveAsync
  void stop();                   // at once
  const MultiState& state() const { return state_; }

 private:
  enum Step { FIND, SIGN_IN, JOIN, ONLINE, WAIT, OVER };
  double now() const { return s_.now(s_.user); }
  void log(const std::string& line) const { s_.log(s_.user, ("multi: " + line).c_str()); }
  bool connect();
  void open(const char* session);
  void close();
  void hear();
  bool take(const MultiHeard& heard);
  void take_room(const MultiHeard& heard);
  void lost(const std::string& code);
  void try_again(const std::string& code);
  void end(const std::string& code);
  void event(int kind, const char* code, const char* who, int stamp);

  const MultiServices s_;
  MultiSaid join_;
  Server* const server_;
  const std::function<void(const MultiEvent&)> tell_;
  const std::function<void()> last_words_;
  MultiState state_ = {};
  std::unique_ptr<MultiTold> told_;
  Step step_ = FIND;
  void* link_ = nullptr;
  bool renew_ = false, renewed_ = false;  // another session is wanted; and has been had since this began
  bool leaving_ = false;
  int attempt_ = 0;  // to come back; 0: this is the first join
  double lost_at_ = 0;
  double at_ = 0;    // JOIN: it is answered by then; WAIT: the next attempt
  double ping_at_ = 0, leave_by_ = 0;
  RoomSong song_;
};

#endif  // OTPV_MULTI_SESSION_H
