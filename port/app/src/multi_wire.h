// マルチ演奏's messages, ourtaiko.multiplay.v1 (Multi/Proto/Multiplay.cs, whose descriptor
// docs/feasibility/transport-spike/proto/multiplay.proto was read from): what the game says written, what the server
// says read. No memory of its own.
#ifndef OTPV_MULTI_WIRE_H
#define OTPV_MULTI_WIRE_H

#include "multi.h"

#ifdef __cplusplus
extern "C" {
#endif

// ClientMessage.kind and ServerMessage.kind, by their fields' numbers.
enum {
  MULTI_SAY_JOIN = 1, MULTI_SAY_LEAVE, MULTI_SAY_LOCK_MEMBERS, MULTI_SAY_OPEN_ROOM, MULTI_SAY_PICK_SONG, MULTI_SAY_PICK_COURSE,
  MULTI_SAY_SET_READY, MULTI_SAY_LOADED, MULTI_SAY_STATUS, MULTI_SAY_FINISH, MULTI_SAY_STAMP, MULTI_SAY_PING, MULTI_SAY_KICK,
  MULTI_SAY_RETURNED, MULTI_SAY_UNPICK_SONG
};
enum {
  MULTI_TOLD_WELCOME = 1, MULTI_TOLD_ROOM, MULTI_TOLD_START_PLAY, MULTI_TOLD_STATUSES, MULTI_TOLD_STAMP, MULTI_TOLD_PONG,
  MULTI_TOLD_NOTICE, MULTI_TOLD_CLOSED
};
enum { MULTI_JOIN_QUICK = 1, MULTI_JOIN_PRIVATE, MULTI_JOIN_CODE };  // Join.target

typedef struct {
  int kind;
  int target;            // JOIN's
  int number;            // JOIN: the protocol; SET_READY, LOADED, FINISH: whether so; STAMP: which
  int course;            // PICK_SONG, PICK_COURSE
  char text[MULTI_ID];   // JOIN: the room's number; PICK_SONG: the source; LOADED: the error; KICK: who
  char chart[MULTI_ID];  // PICK_SONG
  int64_t time_ms;       // PING
  MultiPlay play;        // STATUS, FINISH
} MultiSaid;
#define MULTI_SAID_MOST 256  // bytes, of any of them

typedef struct {
  int kind;                  // 0 for one this game does not know: nothing to do
  char text[MULTI_ID];       // WELCOME, STAMP: the player; NOTICE, CLOSED: the code
  char message[96];          // NOTICE, CLOSED: for the log
  int number;                // START_PLAY: the round; STAMP: which; WELCOME: the protocol
  MultiRoom room;            // ROOM
  int has_result;
  MultiResult result;
  const uint8_t* chart;      // ROOM: its song's chart_json, within the message
  size_t chart_size;
  MultiStatus statuses[MULTI_MEMBERS];  // STATUSES
  int status_count;
} MultiTold;

size_t multi_write(const MultiSaid* said, uint8_t* out, size_t room);  // 0: there is no room
int multi_read(const void* message, size_t size, MultiTold* out);      // 0: it is none, and the stream is broken

int multi_course(const char* name, size_t size);  // MultiDirector.DifficultyOf
const char* multi_course_name(int course);        // "" for -1

#ifdef __cplusplus
}
#endif

#endif  // OTPV_MULTI_WIRE_H
