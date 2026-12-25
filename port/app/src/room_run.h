// The thread of a room, and what the game's thread and it hand each other without a lock: マルチ演奏's (multi.cpp) and
// remote two-player play's (remote.cpp) run on it. There is one while the player is in a room or on the way to one, and
// nothing at all otherwise.
#ifndef OTPV_ROOM_RUN_H
#define OTPV_ROOM_RUN_H

#include <pthread.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <memory>
#include <new>
#include <string>

#include "room_link.h"
#include "room_services.h"
#include "site_rooms.h"
#include "threads_vita.h"

// A ring of one that puts and one that takes, without a lock. What does not fit is refused.
template <class T, unsigned N>
class Ring {
 public:
  bool put(const T& one) {
    const unsigned at = put_.load(std::memory_order_relaxed);
    if (at - taken_.load(std::memory_order_acquire) == N) return false;
    all_[at % N] = one;
    put_.store(at + 1, std::memory_order_release);
    return true;
  }
  // For who takes: the one that comes after `i` others, NULL for none; and that so many are done with.
  const T* peek(unsigned i = 0) const {
    const unsigned at = taken_.load(std::memory_order_relaxed);
    return put_.load(std::memory_order_acquire) - at > i ? &all_[(at + i) % N] : nullptr;
  }
  void skip(unsigned count) { taken_.store(taken_.load(std::memory_order_relaxed) + count, std::memory_order_release); }
  bool take(T* out) {
    const T* one = peek();
    if (!one) return false;
    *out = *one;
    skip(1);
    return true;
  }

 private:
  T all_[N];
  std::atomic<unsigned> put_{0}, taken_{0};
};

// The newest of a thing for one that looks, by one that writes: each has a copy of its own, and the third is
// exchanged for it. Neither ever waits for the other.
template <class T>
class Newest {
 public:
  void show(const T& s) {
    all_[mine_] = s;
    mine_ = middle_.exchange(mine_ | NEW, std::memory_order_acq_rel) & 3;
  }
  const T* look() {
    if (middle_.load(std::memory_order_relaxed) & NEW) seen_ = middle_.exchange(seen_, std::memory_order_acq_rel) & 3;
    return &all_[seen_];
  }
  const T* last() const { return &all_[seen_]; }  // as it was looked at

 private:
  enum { NEW = 4 };
  T all_[3] = {};
  int mine_ = 0, seen_ = 1;  // the writer's, the reader's
  std::atomic<int> middle_{2};
};

// The services of the site and of a real connection, for a room of this kind.
struct RoomWay {
  const char* route;     // the site's, that names the server
  int protocol;          // the newest version of it this game speaks
  const char* path;      // the server's method
  size_t max_send;
  const char* (*code_of)(int status, const char* detail);
};
struct RoomSite {        // the user of these services
  const RoomWay* way = nullptr;
  const RoomLinkWatch* watch = nullptr;
  const std::atomic<bool>* giving_up = nullptr;
  std::string player, code;  // who joined; the last code said, for a caller in C
  double looked = 0;
};
RoomServices room_site_services(RoomSite* site);
bool room_signed_in(const RoomServices* chosen);  // IsSignedIn: a room takes an account

// `Kind` has the types State, Said, Event, Session, Server and Channel (what else the two threads hand each other), and
//   SAID, EVENTS             how many the rings hold
//   KEEPS                    whether a state points into its session, which then goes with the room and not the thread
//   way()                    the RoomWay
//   first()                  the state before the first of the session's
//   make(services, join, server, tell, last_words)            a new Session: step(), stop(), state()
//   watch(session, channel)  for the line's thread, or NULL
//   say(session, channel, said), turn(session, channel)       the game's words, and what is done every time around
//   drop(said)               one that nobody took
//   in_room(state)           no long work can come up; hears(state): it takes the game's words
//   pause_us(state)          between two times around
template <class Kind>
class RoomRun {
 public:
  using State = typename Kind::State;
  using Said = typename Kind::Said;
  using Event = typename Kind::Event;
  using Session = typename Kind::Session;
  using Channel = typename Kind::Channel;

  // ---- the game's thread ----
  bool open() const { return room_ && !room_->over; }
  // Good until the next look, start, forget and stop.
  const State* look() {
    if (!room_) return &nothing_;
    if (room_->running && room_->over) {
      pthread_join(room_->thread, nullptr);
      room_->running = false;
    }
    return room_->newest.look();
  }
  const State* last() const { return room_ ? room_->newest.last() : &nothing_; }  // what look() returned
  bool take(Event* out) { return room_ && room_->events.take(out); }
  bool say(const Said& said) { return open() && room_->hears && room_->said.put(said); }
  Channel* channel() { return room_ ? &room_->channel : nullptr; }

  bool start(const Said& join, void (*stop)(void)) {
    if (open()) return false;
    drop();
    giving_up_ = stopping_ = false;
    room_ = new (std::nothrow) Room;
    if (!room_) return false;
    room_->run = this;
    room_->join = join;
    room_->site.way = Kind::way();
    room_->site.giving_up = &giving_up_;
    room_->services = room_site_services(&room_->site);
    if (services_ && services_->open) room_->services = *services_;
    else if (services_) room_->services.find = services_->find, room_->services.session = services_->session, room_->services.stays = services_->stays;
    room_->newest.show(Kind::first());
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);  // TLS and the JSON reader want more than the default
    room_->running = pthread_create(&room_->thread, &attr, main, room_) == 0;
    pthread_attr_destroy(&attr);
    if (!room_->running) return drop(), false;
    online_at_stop(stop);
    return true;
  }
  void leave() {
    if (open()) giving_up_ = true;
  }
  void forget() {
    if (open()) return;
    drop();
    server_ = typename Kind::Server();
  }
  void stop() {
    stopping_ = giving_up_ = true;
    drop();
    server_ = typename Kind::Server();
  }
  void use(const RoomServices* services) { services_ = services; }  // without `open`: only the site is another, and `user` not its own
  bool giving_up() const { return giving_up_; }
  bool signed_in() const { return room_signed_in(services_); }

 private:
  struct Room {
    RoomRun* run;
    pthread_t thread;
    bool running = false;           // the game's: the thread is to be joined
    std::atomic<bool> over{false};  // it has nothing more to do; set before the state that says so is shown
    std::atomic<bool> hears{false};
    Said join;
    RoomServices services;
    RoomSite site;                  // the thread's own
    std::unique_ptr<Session> session;
    Newest<State> newest;
    Ring<Said, Kind::SAID> said;
    Ring<Event, Kind::EVENTS> events;
    Channel channel;
  };

  static void* main(void* user) {
    Room* r = (Room*)user;
    thread_be(PRIORITY_COVERS, CORE_HELPERS);  // asks the site first, which is long work and nobody's hurry
    State shown = Kind::first();               // what start() has shown
    const auto show = [&] {
      const State& now = r->session->state();
      if (!memcmp(&shown, &now, sizeof shown)) return;
      memcpy(&shown, &now, sizeof shown);  // what lies between the fields too
      r->newest.show(shown);
      r->hears = Kind::hears(shown);
    };
    const auto said = [&] {
      for (Said one; r->said.take(&one);) Kind::say(*r->session, r->channel, one);
    };
    const auto tell = [&](const Event& e) {
      show();
      r->events.put(e);  // one too many is lost: the game has not looked for a long time, and it is about this moment
    };
    r->session.reset(Kind::make(r->services, r->join, &r->run->server_, tell, said));
    r->site.watch = Kind::watch(*r->session, r->channel);
    for (bool on = true, quick = false; on;) {
      Kind::turn(*r->session, r->channel);
      said();
      if (r->run->stopping_) r->session->stop();
      on = r->session->step();
      if (!on) {
        thread_be(PRIORITY_ROOM, CORE_HELPERS);  // whoever joins it does not wait
        r->over = true;
      }
      show();
      // On the way back it may have to ask the site again.
      if (on && quick != Kind::in_room(shown)) thread_be((quick = !quick) ? PRIORITY_ROOM : PRIORITY_COVERS, CORE_HELPERS);
      if (on) usleep(Kind::pause_us(shown));
    }
    if (!Kind::KEEPS) r->session.reset();
    return nullptr;
  }

  void drop() {  // with its thread at an end, or about to be
    if (!room_) return;
    if (room_->running) pthread_join(room_->thread, nullptr);
    for (Said one; room_->said.take(&one);) Kind::drop(one);
    delete room_;
    room_ = nullptr;
  }

  Room* room_ = nullptr;  // there from a join until it is forgotten
  std::atomic<bool> giving_up_{false}, stopping_{false};
  typename Kind::Server server_;             // the thread's while there is one, then the game's
  const RoomServices* services_ = nullptr;   // instead of the site's
  const State nothing_ = {};
};

#endif  // OTPV_ROOM_RUN_H
