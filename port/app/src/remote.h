// Remote two-player play (RemoteSession.cs, RemoteLink.cs): the player's place in a room of two who play the same song
// against each other, from the join to its end. A screen joins and draws what remote_look shows; the play loads, says
// when it is ready, is told when song time 0 is, reports its drum and finds the partner's.
//
// Everything about it is a thread's of its own (room_run.h), which is there from a join to the end of what came of it:
// it asks the site, holds the connection, makes it again when it is lost, and sends what the server lacks. The calls here
// are the game's thread's. None of them waits or takes a lock; but for the joins, remote_prepared and remote_stop none
// allocates.
//
// What a call asks for is of the round the game last saw: once the room is in another, nothing comes of it.
#ifndef OTPV_REMOTE_H
#define OTPV_REMOTE_H

#include <stddef.h>
#include <stdint.h>

#include "online.h"
#include "remote_timing.h"
#include "room_services.h"
#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define REMOTE_PROTOCOL 1  // RemoteSession.Protocol
#define REMOTE_RULES 1     // RemoteSession.Rules: raised by what makes two games read, judge or score a play differently
#define REMOTE_ID 40       // a player's id, a chart's and a match's: 32 hex
#define REMOTE_HASH 72     // "v2:" or "d1:" and 64 hex

typedef enum {  // Phase; a later server may have others
  REMOTE_NO_PHASE, REMOTE_WAITING_ROOM, REMOTE_SELECT, REMOTE_SETUP, REMOTE_LOADING, REMOTE_STARTING, REMOTE_PLAYING, REMOTE_RESULT
} RemotePhase;

typedef struct {  // Setup: how a seat plays. remote_setup_for makes the own.
  int course;            // OtpvCourseInfo.course_id, -1 for one this game does not know
  int side;              // OnlineBlock's: 0 single, 1 P1, 2 P2; -1 likewise
  int64_t block;         // difficulty_id
  char hash[REMOTE_HASH];
  int level;
  int speed;             // in tenths
  int inverse, display;  // あべこべ, ドロン
  int random;            // RandomMode
} RemoteSetup;

typedef struct {  // PlayStats, RemoteStats
  int score, good, ok, bad, max_combo, rolls, ad_lib_good, ad_lib_ok, mines;
  double gauge;
  int cleared, crown;    // 0 none, 1 clear, 2 full combo, 3 donderful combo
} RemoteStats;

typedef struct {  // Member, but for `flipped`: RemoteRound.flipped
  int seat;              // 0: 1P, 1: 2P
  char id[REMOTE_ID], name[96], avatar[256];
  int connected;
  int has_setup;
  RemoteSetup setup;
  int ready, prepared, loaded, finished, left_play, again;
} RemoteMember;

typedef struct {  // Room
  char code[16];         // the number of five digits; "" for a quick match
  int phase;             // RemotePhase
  int round;
  int64_t deadline_ms, server_ms;  // remote_left_ms
  int chooser;           // the seat that chooses the song
  RemoteMember members[2];
  int member_count;
  int has_song;          // from SETUP on
  struct { char source[16], chart[REMOTE_ID], title[96], subtitle[96]; } song;
  char match[REMOTE_ID];
  int completed;
  uint32_t stage_seed;   // what everybody who shows this round draws its stage with, 0 for the game's own choice
} RemoteRoom;

// ---- one song (RemoteMatch and its RemoteLink), from its loading on ----
enum { REMOTE_PARTNER_PLAYING, REMOTE_PARTNER_AWAY, REMOTE_PARTNER_FINISHED, REMOTE_PARTNER_LEFT };  // RemotePartnerState
enum { REMOTE_LINE_UP, REMOTE_LINE_AWAY, REMOTE_LINE_LOST };  // RemoteLine: the own connection
typedef struct {
  int there;             // whether anyone plays there
  char name[96];
  RemoteSetup setup;
} RemoteSeat;
typedef struct {
  int round;             // 0: no song has been loaded in this session yet
  int over;              // the room went on, or the session ended: nothing more goes out, and what is known stays
  int seat;              // the own, as the room had it when the song began to load
  RemoteSeat seats[2];
  uint32_t stage_seed;
  // PartnerFlipped: the notes ランダム turned in the partner's chart, by Note.number; known once flipped_known.
  int flipped_known, flipped_count;
  const int* flipped;
  int has_start;         // SongZeroAt: song time 0 falls on `zero_at`, by grpc_now
  double zero_at;
  int agreed;            // both have said yes to it: PLAYING has begun
  char match[REMOTE_ID]; // MatchId: what both scores name; "" until the own yes, and again when the start is taken back
  int abandoned;         // given up before the play began
  int voided;            // the server itself said that the match will not be: nothing to go on playing
  int line;
  int partner_state;
  RemoteInputs partner;  // their drum as it has arrived; remote_follow gives it to a RemotePlayout
  double delay_sec;      // FeedbackDelay: how far behind the chart it is shown
  int has_stats;         // PartnerStats
  RemoteStats stats;
  int finish_known;      // the own play's end has reached the server
} RemoteRound;

// ---- the session ----
enum {
  REMOTE_OUT,            // RemoteStatus.Closed, and before the first join
  REMOTE_CONNECTING,     // there is no room yet
  REMOTE_CONNECTED,
  REMOTE_RECONNECTING    // the room is as it was last seen; what the player does is sent once it is back
};
typedef struct {
  int status;
  int leaving;           // IsLeaving
  char code[ROOM_CODE];  // REMOTE_OUT: why (RemoteSession.ClosedCode has the list), "LEFT" when the player left; "" before the first join
  char me[REMOTE_ID];    // MyUserId
  int seat;              // LocalSeat
  int has_met;           // HasMet
  int picking;           // IsPicking: a song was asked for, and the room has not answered
  int has_room;          // also once it is over: the screens can still say who it was
  RemoteRoom room;
  double room_at;        // when it came, by grpc_now
  unsigned rooms;        // how many came: another number, something to draw anew
  int has_song, described;  // remote_song
  OtpvSongEntry song;
  int block_count;       // of the room's song, every side of its courses (OnlineChart.Blocks): what remote_setup_for chooses from
  OnlineBlock blocks[ONLINE_MAX_BLOCKS];
  int has_match;         // `play` is the song being loaded, played or just finished; else the last one, if any
  RemoteRound play;
  unsigned arrays;       // the thread's: an older state's `flipped` and `partner` are gone once this one was looked at
} RemoteState;

// The session now, never NULL. Good until the next call of this, of a join, remote_forget and remote_stop: once a frame,
// at its start.
const RemoteState* remote_look(void);

enum { REMOTE_ENTERED = 1, REMOTE_PARTNER_GONE, REMOTE_LOAD, REMOTE_NOTICE };
typedef struct {
  int kind;              // PartnerEntered, PartnerLeft, LoadBegan (play RemoteState.play), Noticed
  char code[ROOM_CODE];  // REMOTE_NOTICE: NOT_CHOOSER, SONG_UNAVAILABLE, LOAD_FAILED, AUDIO_MISMATCH, CHART_MISMATCH, LOAD_TIMEOUT, START_VOIDED, DRAINING
  int seat;              // whose doing it was, -1 for nobody's in particular
} RemoteEvent;
int remote_take(RemoteEvent* out);  // the next of what passes, 0 for none; after remote_look, whose room it belongs to

const RemoteMember* remote_member(const RemoteState* s, int seat);  // NULL when nobody sits there
const RemoteMember* remote_me(const RemoteState* s);
const RemoteMember* remote_partner(const RemoteState* s);
int remote_is_chooser(const RemoteState* s);
int64_t remote_left_ms(const RemoteState* s, double now);  // of the phase at `now` (grpc_now), -1 without an end
// The room's song for online_prepare and the play; NULL, and why in `code`, when this game cannot have it (multi_song).
const OtpvSongEntry* remote_song(const RemoteState* s, const OtpvSongEntry* listed, int count, const char** code);

// ---- joining: 0 while there still is a session, or without the memory ----
int remote_signed_in(void);        // IsSignedIn: it takes an account
int remote_quick_match(void);      // QuickMatch
int remote_create_private(void);   // CreatePrivate: its number is room.code
int remote_join(const char* code); // JoinRoom
void remote_leave(void);           // Leave: the room, or the way to one
void remote_forget(void);          // Forget: what is left of a session that is over
void remote_stop(void);            // at once, and waits for the thread; the room is told. online_stop does it.

// ---- telling the room; 0 when it is not the time for it, or nobody took it ----
int remote_pick_song(const OtpvSongEntry* song);  // SELECT, the chooser; 0 too for a song that is no source's
int remote_unpick_song(void);                     // SETUP, the chooser
// SetupFor: the setup of the own seat on a course of the room's song, whose blocks these are (online_song_blocks). 0: the
// song has none for that seat.
int remote_setup_for(const RemoteState* s, const OnlineBlock* blocks, int count, int course, int speed, int inverse, int display, int random, RemoteSetup* out);
int remote_set_setup(const RemoteSetup* setup, int ready);  // SETUP: whenever either changes
int remote_again(int ready);                      // RESULT: ready for the next song, or not after all

// ---- the play (IRemoteLink): once each, but for the report ----
// The song is here and the own chart made: the audio's hash and the notes ランダム turned over in it, by Note.number.
int remote_prepared(const char* audio_hash, const int* flipped, int count);
// Both charts are made and the audio is ready: ChartDigest of 1P's and 2P's ("" for a seat nobody plays), and what the
// start needs before song time 0. It goes out once the clock is measured.
int remote_loaded(const char* digest_1p, const char* digest_2p, double lead_sec);
int remote_load_failed(const char* code);
int remote_in_time(const RemoteState* s, double now, double lead_sec);  // whether the play can still be on time for zero_at
int remote_answer_start(int ok);                  // once has_start
double remote_song_ms(const RemoteState* s, double now, double offset_ms);  // remote_timing_song_ms
// Every frame played: all strikes of the play so far, of which the new ones are taken, and up to where that is complete.
void remote_report(const OnlineInput* inputs, int count, double progress_ms);
int remote_finish(const RemoteStats* stats, double final_ms);  // after the last report; 0: both again in the next frame
int remote_leave_play(void);                      // before its end; the room stays
// Every frame, after remote_look: `p` plays the partner's drum of this state from now on, behind by what is measured. 0
// once the state is of another round, and `p` finds nothing more.
int remote_follow(const RemoteState* s, int round, RemotePlayout* p, double now);

// Instead of the site's, for a test: before a join. NULL: the site's again.
void remote_use(const RoomServices* services);
int remote_giving_up(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_H
