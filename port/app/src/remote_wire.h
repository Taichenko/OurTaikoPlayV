// Remote two-player play's messages, ourtaiko.duo.v1 (Remote/Proto/Duo.cs, whose descriptor
// docs/feasibility/transport-spike/proto/duo.proto was read from): what the game says written, what the server says
// read. No memory of its own.
#ifndef OTPV_REMOTE_WIRE_H
#define OTPV_REMOTE_WIRE_H

#include "pb.h"
#include "remote.h"

#ifdef __cplusplus
extern "C" {
#endif

// ClientMessage.kind and ServerMessage.kind, by their fields' numbers.
enum {
  REMOTE_SAY_JOIN = 1, REMOTE_SAY_LEAVE, REMOTE_SAY_PICK_SONG, REMOTE_SAY_UNPICK_SONG, REMOTE_SAY_SET_SETUP, REMOTE_SAY_PREPARED, REMOTE_SAY_LOADED,
  REMOTE_SAY_START_ANSWER, REMOTE_SAY_INPUTS, REMOTE_SAY_FINISH, REMOTE_SAY_ABANDON, REMOTE_SAY_AGAIN, REMOTE_SAY_CLOCK
};
enum {
  REMOTE_TOLD_WELCOME = 1, REMOTE_TOLD_ROOM, REMOTE_TOLD_START_PLAY, REMOTE_TOLD_INPUTS, REMOTE_TOLD_INPUT_ACK, REMOTE_TOLD_PARTNER_FINISH,
  REMOTE_TOLD_FINISH_ACK, REMOTE_TOLD_CLOCK, REMOTE_TOLD_NOTICE, REMOTE_TOLD_CLOSED
};
enum { REMOTE_JOIN_QUICK = 1, REMOTE_JOIN_PRIVATE, REMOTE_JOIN_CODE, REMOTE_JOIN_RESUME, REMOTE_JOIN_SEAT = 7 };  // Join.target
#define REMOTE_TOKEN 256

typedef struct {
  int kind;
  int round;
  int target, protocol;       // JOIN; its rules are REMOTE_RULES
  int ok;                     // PREPARED, LOADED, START_ANSWER; SET_SETUP, AGAIN: ready
  char text[REMOTE_TOKEN];    // JOIN: the room's number, or the token or ticket; PICK_SONG: the source; PREPARED, LOADED: the error
  char match[REMOTE_ID];      // JOIN that resumes, and all that is of a match; PICK_SONG: the chart
  char hash[2][REMOTE_HASH];  // PREPARED: the audio's; LOADED: the digests of 1P and 2P
  int lead_ms;                // LOADED
  uint32_t number;            // JOIN: the last batch of the partner's; INPUTS: the batch; FINISH: the last one; CLOCK: the ping
  RemoteSetup setup;          // SET_SETUP
  const int* flipped;         // PREPARED
  const OnlineInput* inputs;  // INPUTS
  int count;                  // of these two
  double ms;                  // INPUTS: the progress; FINISH: the play's end
  RemoteStats stats;          // FINISH
} RemoteSaid;

typedef struct {
  int kind;                   // 0 for one this game does not know: nothing to do
  char text[REMOTE_ID];       // WELCOME: the player; NOTICE, CLOSED: the code
  char message[96];           // NOTICE, CLOSED: for the log
  char token[REMOTE_TOKEN];   // WELCOME; "" for one that does not fit
  int seat;                   // WELCOME, NOTICE: 0 or 1, -1 for none
  int reconnect_ms;           // WELCOME
  int round;                  // START_PLAY
  char match[REMOTE_ID];      // START_PLAY to FINISH_ACK
  uint32_t number;            // WELCOME: the last batch the server holds; INPUTS, INPUT_ACK: the batch; PARTNER_FINISH: the last one; CLOCK: the ping
  double ms;                  // START_PLAY, CLOCK: of the server's clock; INPUTS: the progress; PARTNER_FINISH: their play's end
  RemoteStats stats;          // PARTNER_FINISH
  double times_ms[REMOTE_BATCH_INPUTS];  // INPUTS: as many as are kept of
  uint8_t types[REMOTE_BATCH_INPUTS];
  int time_count, type_count;            // so many
  RemoteRoom room;            // ROOM
  PbIn members[2];            // its members', within the message: remote_flipped
  PbIn chart;                 // its song's chart_json, within the message
} RemoteTold;

size_t remote_said_most(const RemoteSaid* said);  // bytes it can take
size_t remote_write(const RemoteSaid* said, uint8_t* out, size_t room);  // 0: there is no room
int remote_read(const void* message, size_t size, RemoteTold* out);      // 0: it is none, and the stream is broken
int remote_flipped(PbIn member, int* out, int most);  // Member.flipped of a message that was read: how many there are

#ifdef __cplusplus
}
#endif

#endif  // OTPV_REMOTE_WIRE_H
