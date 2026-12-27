// One round of remote two-player play in time, for one thread alone (remote.cpp's): when song time 0 is, how late the partner's
// drum comes (RemoteDelay.cs) and which of their batches may say so (RemoteLink.cs). The phases of the room, what the
// messages look like and when the line is up are its caller's.
#ifndef OTPV_REMOTE_TIMING_H
#define OTPV_REMOTE_TIMING_H

#include "remote_clock.h"
#include "remote_drum.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---- the delay the partner's strikes are shown with ----
#define REMOTE_DELAY_LEAST 250.0  // ms; the default too
#define REMOTE_DELAY_MOST 400.0
#define REMOTE_CARRIED 200        // measurements that the room's next song begins with

typedef struct { double* ms; int count, room, sorted; } RemoteSample;  // the first `sorted` of them are in order
typedef struct {
  RemoteSample batches, strikes;  // how far the own play was past them as they came
  double recent[REMOTE_CARRIED];  // the last batches in the order they came,
  int recent_count;               // of so many
  double earlier[REMOTE_CARRIED];
  int earlier_count;
  double least_ms, chosen_ms;
  int fixed;
} RemoteDelay;

// `earlier`: remote_delay_measured of the room's last song, or none. 0: no memory.
int remote_delay_make(RemoteDelay* d, const double* earlier, int count);
void remote_delay_free(RemoteDelay* d);
void remote_delay_fix(RemoteDelay* d);  // the song begins: d->chosen_ms stays
// From start_play to the word that both had agreed, and the own round trip: they bound what a batch takes.
void remote_delay_start_trip(RemoteDelay* d, double start_trip_ms, double own_round_trip_ms);
void remote_delay_batch(RemoteDelay* d, double behind_ms);
void remote_delay_strike(RemoteDelay* d, double behind_ms);
int remote_delay_measured(const RemoteDelay* d, double out[REMOTE_CARRIED]);  // for the next song; how many
// For the log at the song's end. They sort what was measured.
double remote_delay_late_rate(const RemoteDelay* d);                 // the share of strikes the delay was too short for
double remote_delay_feedback_ms(RemoteDelay* d, double share);       // from a strike to when it can be shown
void remote_delay_told(RemoteDelay* d, char* out, int size);         // RemoteDelay.ToString

// ---- the round ----
typedef struct {
  RemoteOwn own;
  RemoteInputs partner;
  RemoteDelay delay;
  double started_at;    // when start_play came
  double zero_at;       // song time 0, the music's beginning, on this machine's clock in seconds; NaN until it is agreed
  double line_since_ms; // the own progress when both lines were last known to be back; infinite while one is lost
} RemoteTiming;

int remote_timing_make(RemoteTiming* t, const double* earlier, int count);  // 0: no memory
void remote_timing_free(RemoteTiming* t);

// Loaded.lead_ms for what the start needs. PlayScene.LeadIn: 2 s or more.
int remote_lead_ms(double lead_sec);
// StartPlay, which came at `at`. Once: the clock goes on being measured, the start does not move. 0: it is known.
int remote_timing_start(RemoteTiming* t, const RemoteClock* clock, double start_server_ms, double at);
int remote_timing_in_time(const RemoteTiming* t, double now, double lead_sec);  // StartAnswer.ok
int remote_zero_in_time(double zero_at, double now, double lead_sec);           // the same without the round
void remote_timing_agreed(RemoteTiming* t, const RemoteClock* clock, double at);  // the room's PLAYING came at `at`
// Where the chart, which counts from #START, stands at `now`; `offset_ms` is OtpvLoadedChart's.
double remote_timing_song_ms(const RemoteTiming* t, double now, double offset_ms);
double remote_zero_song_ms(double zero_at, double now, double offset_ms);

// Whether each line is up. The partner's is Member.connected of every snapshot of the room, which came at `at`; the own
// one's loss is told at once, and the next snapshot says that it is back.
void remote_timing_partner_up(RemoteTiming* t, int up, double at);
void remote_timing_line_lost(RemoteTiming* t);
// InputBatch of this match, which came at `at`; as remote_inputs_add.
int remote_timing_batch(RemoteTiming* t, uint32_t batch, const double* times_ms, const uint8_t* types, int count,
                        double progress_ms, double at);

double remote_timing_delay_sec(RemoteTiming* t, double now);  // IRemoteLink.FeedbackDelay
// RemotePairMode.Update: every frame of the play, before remote_playout_frame.
void remote_timing_follow(RemoteTiming* t, RemotePlayout* playout, double now);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_TIMING_H
