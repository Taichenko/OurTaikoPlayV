// RemoteLink.cs: one song's side of a remote session, from its loading to the partner's last word. What the play says is
// kept until the server has it: a lost connection only delays it. Once the round is over or the session closed nothing
// more goes out, and what is known stays. remote_session.cpp has one at a time; all on the room's thread.
#ifndef OTPV_REMOTE_LINK_H
#define OTPV_REMOTE_LINK_H

#include <string>
#include <vector>

#include "remote_wire.h"

class RemoteLinkHost {  // what of the session a link needs
 public:
  virtual bool online() const = 0;                // in the room, with everything the server lacked of before sent
  virtual double now() const = 0;
  virtual const RemoteClock& clock() const = 0;
  virtual void send(const RemoteSaid& said) = 0;  // lost without a connection: resumed() says it again
  virtual void log(const std::string& line) const = 0;
  virtual void retire(void* array) = 0;           // to be freed once no state that the game holds points to it

 protected:
  ~RemoteLinkHost() = default;
};

class RemoteLink {
 public:
  // `measured`: that of the room's last song.
  RemoteLink(RemoteLinkHost& host, const RemoteRoom& room, int seat, const std::vector<double>& measured);
  ~RemoteLink();
  RemoteLink(const RemoteLink&) = delete;
  RemoteLink& operator=(const RemoteLink&) = delete;

  int round() const { return round_; }
  bool over() const { return over_; }
  std::vector<double> measured() const;
  // Into the state, which has the last round until the first call.
  void show(RemoteRound* out, bool reconnecting, bool closed);

  // ---- the play's side ----
  void prepared(const RemoteSaid& said);  // takes `flipped`; without `ok`, the loading failed
  void loaded(const RemoteSaid& said);
  void answer_start(bool ok);
  int reported() const { return timing_.own.count; }
  bool report(const OnlineInput* more, int count, double progress_ms, double at);  // false: no memory, and nothing was taken
  void finish(const RemoteStats& stats, double final_ms);
  void leave();

  // ---- the session's side ----
  void flush();
  void follow(const RemoteRoom& room, const RemoteMember* partner, PbIn message, double at);
  void started(const RemoteTold& start, double at);
  void disconnected();
  bool received(const RemoteTold& batch, double at);  // false: no memory; the connection is to be made again
  void acknowledged(const char* match, uint32_t batch);
  void partner_finished(const RemoteTold& finish);
  void finish_acknowledged(const char* match);
  void describe(RemoteSaid* resume) const;
  void resumed(const RemoteRoom& room, const RemoteMember* me, uint32_t acknowledged);
  void end(bool partner_gone, bool told);

 private:
  bool is_match(const char* id) const { return match_[0] && !strcmp(id, match_); }
  void give_up(const char* error);
  void send_leave();
  void send_batch(const RemoteBatch& batch);
  std::string delay_told();

  RemoteLinkHost& host_;
  RemoteRound shown_ = {};  // its part that never changes
  const int round_, seat_;
  bool alone_, whole_;      // whole_: there was the memory for it
  bool shown_yet_ = false;
  RemoteTiming timing_;
  char match_[REMOTE_ID] = "";
  bool agreed_ = false;     // both agreed to the start (PLAYING): the match is real, whatever becomes of the connection
  bool given_up_ = false;   // a start that still comes is answered with no
  bool over_ = false, abandoned_ = false, voided_ = false;
  RemoteSaid prepared_ = {}, loaded_ = {}, answer_ = {};  // `kind` 0: not said yet
  bool loaded_sent_ = false;
  RemoteStats stats_ = {};
  bool partner_finished_ = false, partner_left_ = false, partner_away_ = false;
  RemoteStats partner_stats_ = {};
  int* flipped_ = nullptr;
  int flipped_count_ = 0;
  bool flipped_known_ = false;
};

#endif  // OTPV_REMOTE_LINK_H
