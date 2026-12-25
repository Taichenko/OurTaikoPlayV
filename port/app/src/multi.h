// マルチ演奏's room (MultiSession.cs): the player's place in a room of up to five who play the same song, from the join
// to its end. A screen joins and draws what multi_look shows; the play reports to the room and asks it when to begin.
//
// Everything about it is a thread's of its own, which is there from a join to the end of what came of it: it asks the
// site, holds the connection (room_link.h), joins again when that breaks, and puts what the room says in order. The
// calls here are the game's thread's; none of them waits, takes a lock or allocates, but for multi_join and its two
// sisters, which start the thread, and multi_stop.
#ifndef OTPV_MULTI_H
#define OTPV_MULTI_H

#include <stddef.h>
#include <stdint.h>

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MULTI_PROTOCOL 2   // MultiSession.Protocol
#define MULTI_STAMPS 16    // MultiSession.StampCount
#define MULTI_MEMBERS 8    // as many of a room are kept; the site's hold 5
#define MULTI_ID 40        // a player's id and a chart's: 32 hex
#define MULTI_CODE 32

typedef enum {  // Phase; a later server may have others
  MULTI_NO_PHASE, MULTI_LOBBY, MULTI_SONG_SELECT, MULTI_SONG_DRAW, MULTI_COURSE, MULTI_LOADING, MULTI_PLAYING, MULTI_RESULT
} MultiPhase;
typedef enum { MULTI_AWARD_UNSPECIFIED, MULTI_NO_AWARD, MULTI_MVP, MULTI_SUPER_STAR } MultiAward;

// Courses are OtpvCourseInfo.course_id here, 0 Easy to 4 Edit, and -1 for none and for one this game does not know.

typedef struct {  // PlayerStatus
  int score, combo, max_combo;
  int good, ok, bad, drumroll;
  int gauge;          // 0 to 10000
  int music_time_ms;
} MultiPlay;

typedef struct {  // Member
  char id[MULTI_ID], name[96], avatar[256];  // the name may be "", and the picture's address
  int slot;           // in the order they joined; also the place shown in the play
  int connected;
  int picked;         // SONG_SELECT: has picked
  char picked_source[16], picked_chart[MULTI_ID];  // from the draw on; both "" for おまかせ
  int course;         // from the draw on
  int ready, loaded;
  int playing;        // in the current round
  int finished;
  int away;           // not back at the room's screen since the last play began
} MultiMember;

typedef struct {  // Song, but for its chart: MultiState.song
  char source[16], chart[MULTI_ID];
  char title[96], subtitle[96];
  struct { int course, level; } courses[OTPV_MAX_COURSES];  // easiest first
  int course_count;
} MultiSong;

typedef struct {  // PlayerResult
  char id[MULTI_ID], name[96], avatar[256];
  int course, level;
  MultiPlay play;
  int rank;           // from 1 on
  int award;          // MultiAward
  int cleared, disconnected, full_combo, all_good;
  int slot;
} MultiPlayer;

typedef struct {  // PlayResult
  int round;
  int64_t team_score;
  MultiPlayer players[MULTI_MEMBERS];
  int player_count;
  char source[16], chart[MULTI_ID], title[96];
} MultiResult;

typedef struct {  // Room, but for its result: MultiState.result
  char code[16];      // the number of five digits
  int is_public;
  int phase;          // MultiPhase
  int64_t deadline_ms, server_ms;  // multi_left_ms
  char host[MULTI_ID];
  MultiMember members[MULTI_MEMBERS];
  int member_count, max_members, min_players;
  int round;
  int has_song;       // from SONG_DRAW on
  MultiSong song;
  char picked_by[MULTI_ID];  // "" for おまかせ
} MultiRoom;

typedef struct {  // MemberStatus
  char id[MULTI_ID];
  MultiPlay play;
  int connected, finished;
} MultiStatus;

enum {
  MULTI_OUT,           // in no room, nor on the way to one
  MULTI_JOINING,
  MULTI_IN_ROOM,
  MULTI_RECONNECTING,  // IsReconnecting: the room is as it was last seen
  MULTI_LEAVING
};
typedef struct {
  int status;
  int connected;       // IsConnected: what is told the room now is sent; else it is lost
  // MULTI_OUT: why, a code of the server's or of the game's own (MultiText.Describe has the words); "" when the player
  // left, and before the first join. had_room: they were in one (MultiSession.Closed); else they never got in.
  char code[MULTI_CODE];
  int had_room;

  char me[MULTI_ID];   // MyUserId
  int has_room;        // InRoom
  MultiRoom room;
  double room_at;      // when it came, by grpc_now
  unsigned rooms;      // how many came: another number, something to draw anew
  int has_song;        // `song` is the room's, for the game to prepare and play: see multi_song
  int described;       // the room sent its chart, whether or not this game could read it
  OtpvSongEntry song;

  MultiStatus statuses[MULTI_MEMBERS];  // MultiSession.Statuses: the last of those who play
  int status_count;
  unsigned status_times;

  int started_round;   // StartedRound: the round the server started last; 0 for none
  int has_result;      // LastResult: kept after the room is gone, until the next join
  MultiResult result;
} MultiState;

// The room now, never NULL. Good until the next call of this, of a join and of multi_forget: once a frame, at its start.
const MultiState* multi_look(void);

typedef struct {
  int kind;              // MULTI_NOTICE or MULTI_STAMP
  char code[MULTI_CODE]; // NoticeReceived: NOT_HOST, RECONNECTED, ...
  char who[MULTI_ID];    // StampReceived
  int stamp;
} MultiEvent;
enum { MULTI_NOTICE = 1, MULTI_STAMP };
int multi_take(MultiEvent* out);  // the next of what passes, 0 for none; after multi_look, whose room it belongs to

const MultiMember* multi_find(const MultiState* s, const char* id);  // NULL for one who is not in the room
const MultiMember* multi_me(const MultiState* s);
int multi_is_host(const MultiState* s);
// RemainingMs: what is left of the phase at `now` (grpc_now), -1 when it has no deadline.
int64_t multi_left_ms(const MultiState* s, double now);
// SiteRooms.SongOf: the room's song for online_prepare and the play. NULL, and why in `code`, when this game cannot have
// it. `listed`: the game's own songs, where one is looked for that the room did not describe.
const OtpvSongEntry* multi_song(const MultiState* s, const OtpvSongEntry* listed, int count, const char** code);

// ---- joining (QuickMatchAsync, CreatePrivateAsync, JoinAsync): 0 while there still is a room, or without the memory ----
int multi_signed_in(void);        // IsSignedIn: a room takes an account
int multi_quick_match(void);      // a public room that waits, or a new one
int multi_create_private(void);
int multi_join(const char* code);
// LeaveAsync. On the way to a room it gives that up. What the room was told before still goes there.
void multi_leave(void);
// Forget: the last room's result and why it ended, and where the server is. Nothing while there is a room.
void multi_forget(void);
// At once, and waits for the thread; the room is told. online_stop does it.
void multi_stop(void);

// ---- telling the room; 0 when it could not be sent. What came of it is seen in the room, or in a notice. ----
int multi_lock_members(void);     // the host: the round begins
int multi_open_room(void);        // the host: anyone may join from now on
int multi_kick(const char* id);
int multi_pick_song(const OtpvSongEntry* song, int course);  // NULL: おまかせ; 0 too for a song that is no source's
int multi_unpick_song(void);
int multi_pick_course(int course);
int multi_set_ready(int ready);
int multi_loaded(int ok, const char* error);   // `error`: a code, "" when it went well
int multi_send_status(const MultiPlay* play);  // no more than five times a second (MultiMode.StatusSeconds)
int multi_finish(const MultiPlay* play, int cleared);
int multi_send_stamp(int stamp);  // 0 to 15
int multi_returned(void);         // while the player's own member is `away` and the room's screen is up, once a second

// ---- what the thread reaches the outside with ----
typedef struct {
  int ended;            // the stream is over, `code` says what that means (grpc_code_of); else a message
  char code[MULTI_CODE];
  const uint8_t* data;  // until the next take
  size_t size;
  double at;
} MultiHeard;
typedef struct {  // all on the room's thread; the first three may wait, but look at multi_giving_up
  const char* (*find)(void* user, char* url, size_t size, int* protocol);     // "" or a code
  const char* (*session)(void* user, int renew, char* session, size_t size);  // likewise
  // 0: to be left, as the player wants out or another account plays by now. Asked every few ms.
  int (*stays)(void* user);
  void* (*open)(void* user, const char* url, const char* session);
  void (*send)(void* user, void* link, const void* message, size_t size);
  int (*take)(void* user, void* link, MultiHeard* out);
  void (*close)(void* user, void* link);  // what was sent before still goes
  double (*now)(void* user);
  void (*log)(void* user, const char* line);
  void* user;
  int (*signed_in)(void);  // multi_signed_in's answer, on the game's thread; NULL: the site's
} MultiServices;
// Instead of the site's, for a test: before a join. NULL: the site's again.
void multi_use(const MultiServices* services);
int multi_giving_up(void);        // the player does not want to join any more, or the game ends

#ifdef __cplusplus
}
#endif

#endif  // OTPV_MULTI_H
