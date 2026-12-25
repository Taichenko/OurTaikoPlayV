// The two drums of remote two-player play, for one thread alone. The own goes out in numbered batches
// (RemoteLink.cs), the partner's comes in by them (RemoteInputs.cs) and is played into their seat behind the chart
// (RemotePlayout.cs). Nothing here knows the network, the chart or the time of day.
//
// The times of the strikes are ms of the music, the judge offset taken off, as PlayRecord has them.
#ifndef OTPV_REMOTE_DRUM_H
#define OTPV_REMOTE_DRUM_H

#include "online.h"

#ifdef __cplusplus
extern "C" {
#endif

#define REMOTE_MAX_BATCHES 65536       // duo.proto, InputBatch.batch: of a player and match,
#define REMOTE_MAX_INPUTS 100000       // and strikes
#define REMOTE_BATCH_INPUTS 256        // in one batch
#define REMOTE_ROOM 4096               // strikes there is room for from the start; more double it

// ---- the partner's, as it arrives ----
typedef struct RemoteWaitingBatch RemoteWaitingBatch;
typedef struct {
  OnlineInput* inputs;       // with none missing before them, in the order they were judged
  int count, room;
  uint32_t last_batch;       // the last one with none missing before it; 0 before the first
  double complete_ms;        // up to here every strike has arrived; -infinity before the first batch
  int ended;
  uint32_t final_batch;
  double final_ms;           // where their play ended, once remote_inputs_whole
  RemoteWaitingBatch* waiting;  // those with a gap before them, by number
  int waiting_inputs;
} RemoteInputs;

int remote_inputs_make(RemoteInputs* in);  // 0: no memory
void remote_inputs_free(RemoteInputs* in);
enum { REMOTE_TAKEN, REMOTE_KNOWN, REMOTE_NOT_A_BATCH, REMOTE_NO_MEMORY };
// Batches come in any order and more than once. REMOTE_KNOWN: it was here, or is too far ahead. REMOTE_NO_MEMORY: as if
// it had never come; a join with `have_batch` brings it again.
int remote_inputs_add(RemoteInputs* in, uint32_t batch, const double* times_ms, const uint8_t* types, int count, double progress_ms);
void remote_inputs_end(RemoteInputs* in, uint32_t last_batch, double final_ms);  // PartnerFinish
int remote_inputs_whole(const RemoteInputs* in);  // their play is over and all of it is here

// ---- the partner's, as it is shown ----
//
// A frame of theirs, with the seat's own functions of game_parts.h:
//   remote_playout_frame(&p, song_ms);
//   while (remote_playout_take(&p, &at_ms, &is_ka, &is_right)) strike_at(seat, at_ms, is_ka, is_right);
//   if (p.advances) judge the seat's windows, tails and branches up to p.advance_ms
//   if (p.restored) show how the seat stands, at once
// While p.silent a strike has no sound and no effect.
typedef struct {
  const RemoteInputs* of;
  double offset_ms;     // from the music's time to the chart's, which counts from #START (ReplayFeed has it too)
  double delay_sec;     // behind the chart as it is drawn
  int fixed;
  double judged_sec;    // the music's time they are judged up to; it never goes back
  int silent;           // what is being judged is too old for its effects
  int starved;          // it waits for strikes that have not arrived
  double drawn_sec;
  int next;
  // Of this frame, for whoever plays it.
  int advances, restored;
  double advance_ms;    // of the chart, as at_ms
  // Of this frame, for remote_playout_take.
  double to_sec;
  int judging, limit;
} RemotePlayout;

void remote_playout_make(RemotePlayout* p, const RemoteInputs* of, double delay_sec, double offset_ms);
// The delay as it is known at `song_sec` of the music: it follows what is measured until 0, and then stays.
void remote_playout_follow(RemotePlayout* p, double delay_sec, double song_sec);
void remote_playout_frame(RemotePlayout* p, double song_ms);  // the chart is drawn at `song_ms`
int remote_playout_take(RemotePlayout* p, double* at_ms, int* is_ka, int* is_right);
int remote_playout_reached(const RemotePlayout* p, double song_ms);  // judged up to there, or all there will ever be

// ---- the own, as it goes out ----
typedef struct {
  uint32_t number;
  const OnlineInput* inputs;  // until the next strike is reported
  int count;
  double progress_ms;         // every strike before it is in this batch or an earlier one
} RemoteBatch;
#define REMOTE_UNSURE 1024    // batches the server has not said it holds; at that many the drum waits for its word
typedef struct {
  OnlineInput* inputs;
  int count, room;
  int batched;                // how many of them are in batches
  struct { double progress_ms; uint32_t number; int first, count; } *unsure;  // a ring
  int unsure_first, unsure_count;
  uint32_t last_batch;
  double progress_ms, reported_at, sent_progress_ms, sent_at;
  int ended, left, finish_known;
  double final_ms, finish_sent_at;
} RemoteOwn;

int remote_own_make(RemoteOwn* own);  // 0: no memory
void remote_own_free(RemoteOwn* own);
// All of the play's strikes so far, of which the new ones are kept, and how far that is complete. Every frame played.
// 0: no memory; the next report brings them again.
int remote_own_report(RemoteOwn* own, const OnlineInput* inputs, int count, double progress_ms, double now);
int remote_own_more(RemoteOwn* own, const OnlineInput* more, int count, double progress_ms, double now);  // the new ones alone
void remote_own_finish(RemoteOwn* own, double final_ms);  // the song's end: nothing after it counts
void remote_own_leave(RemoteOwn* own);                    // left before it: nothing more goes out
double remote_own_at(const RemoteOwn* own, double at);    // how far the own play had got at a time, in ms

// While both have agreed to the start and the line is up: call until 0 and send each, then ask for the finish.
int remote_own_batch(RemoteOwn* own, double now, RemoteBatch* out);
int remote_own_finish_due(RemoteOwn* own, double now);  // send FinishPlay{last_batch, final_ms}; again every 2 s
void remote_own_acknowledged(RemoteOwn* own, uint32_t batch);  // InputAck
void remote_own_finish_acknowledged(RemoteOwn* own);           // FinishAck
// Back after a lost connection, before any new batch: what the server has not is sent again, i from 0 until 0 comes back.
void remote_own_resumed(RemoteOwn* own, uint32_t acknowledged);
int remote_own_again(const RemoteOwn* own, int i, RemoteBatch* out);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_DRUM_H
