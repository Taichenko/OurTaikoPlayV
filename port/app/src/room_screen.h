// マルチ演奏's screen (MultiRoomScene.cs, and of MultiDirector.cs what goes on whatever screen is up): the menu of the
// three ways into a room, the entry of a room's number, and the room between its rounds. It is drawn with room_parts.h and
// knows the room from multi.h alone, whose services a test may replace; the game brings the presses, the sounds, the
// sign-in panel and the way to other screens.
//
//   entering:  room_screen_open(&r, 1), once room_screen_ready() under the cover
//   a frame:   wish = room_screen_update(&r, dt, pressed);   then room_screen_sounds(&r), room_screen_draw(&r)
//   leaving:   room_screen_close(&r), which gives every picture back
//
// A round goes on elsewhere (room_play.h), and with it the room: there room_follow(&r, dt) every frame, and at the end
// of it room_screen_open(&r, 0), which begins with the round's ranking (room_result.h). room_call says when the room
// wants the player somewhere else.
//
// The host's build, a bench build and one with -DOTPV_ONLINE=ON (CMakeLists.txt) have it, and its board on Entry: OTPV_ROOMS.
#ifndef OTPV_ROOM_SCREEN_H
#define OTPV_ROOM_SCREEN_H

#include "multi.h"
#include "room_parts.h"

#if defined(OTPV_ONLINE) || defined(OTPV_BENCH) || !defined(__vita__)
#define OTPV_ROOMS 1

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { ROOM_OPEN_TO_ALL, ROOM_PRIVATE, ROOM_BY_NUMBER } RoomWay;
typedef enum { ROOM_VIEW_MENU, ROOM_VIEW_CODE, ROOM_VIEW_ROOM, ROOM_VIEW_RESULT } RoomView;

// What the game has to do for it.
typedef enum {
  ROOM_WISH_NOTHING,
  ROOM_WISH_SIGN_IN,  // LoginPanel.Ask: the panel, then room_screen_signed_in
  ROOM_WISH_LEAVE     // back to Entry
} RoomWish;

typedef struct {
  char id[MULTI_ID];
  int stamp;
  float left;  // seconds
} RoomStamp;
typedef struct {
  char url[256], path[256];
  int state;   // online_picture's
  float wait;  // until it is asked for again
} RoomFace;
#define ROOM_FACES (2 * MULTI_MEMBERS)  // who is here, and who was in the round

typedef struct {
  const MultiState* now;  // multi_look's
  int up;                // the screen itself is, not another one of the room's
  int view;              // RoomView
  Plates ui;
  CodePad pad;
  RoomToast toast;
  RoomSure sure;
  int entering;          // the number
  int stamps_open;
  int has_left;          // on the way out: nothing is taken any more
  char message[256];     // under the menu's boards, or the keypad
  unsigned sounds;       // since they were last asked for

  int busy;              // a join is on its way
  int way;               // RoomWay
  char number[ROOM_CODE_DIGITS + 1];
  int ask_again;         // a sign-in the room server does not take is asked for once more
  char asked_for[MULTI_CODE];  // the sign-in panel is up, for this code
  int in_session;        // a room was entered, and its end has not been told

  unsigned seen;         // MultiState.rooms, of the room heard last
  int heard, heard_phase, heard_count;
  char heard_members[MULTI_MEMBERS][MULTI_ID];
  RoomStamp stamps[MULTI_MEMBERS];
  RoomFace faces[ROOM_FACES];
  float returned_in;     // until the room is told again that the player is back
  int shown_round;       // the last one whose ranking was seen (MultiSession.ShownResultRound)
  int reviewing;         // the last ranking is looked at once more
  float result_in;       // so long it waits at most for its characters
  int launched_round;    // the last one whose play was begun, or could not be (MultiSession.LaunchedRound)
  int tells_stamps;      // on another screen that shows nobody: what comes is said in a toast (MultiDirector.OnStamp)
  unsigned notices;      // how many came
  RoomWish wish;
} RoomScreen;

enum { ROOM_SOUND_DON = 1, ROOM_SOUND_KA = 2, ROOM_SOUND_JOINED = 4, ROOM_SOUND_STARTED = 8 };

int room_screen_ready(void);         // every frame while it is coming: 1 once its pictures are there
const char* room_screen_picture(int i);  // by number, NULL after the last
void room_screen_open(RoomScreen* r, int visit);  // `visit`: from Entry, else back from a round
void room_screen_close(RoomScreen* r);
void room_screen_away(RoomScreen* r);    // to another screen of the round: what is drawn of the room there stays

RoomWish room_screen_update(RoomScreen* r, float dt_sec, uint32_t pressed);
RoomWish room_screen_tap(RoomScreen* r, int x, int y);
void room_screen_signed_in(RoomScreen* r, int joined);  // the panel has closed
unsigned room_screen_sounds(RoomScreen* r);
void room_screen_draw(const RoomScreen* r);
// Under a shut cover, what comes up at a press or at the room's word: text.h's text_only_asked.
void room_screen_draw_ahead(const RoomScreen* r, int part);
#define ROOM_AHEAD_PARTS 3

// The room's own news, on whatever screen: room_screen_update has it done already.
void room_follow(RoomScreen* r, float dt_sec);
// Where the room is at another screen than this one: MultiDirector.Update.
typedef enum {
  ROOM_CALL_NOTHING,
  ROOM_CALL_CHOOSE,  // song select: the song, the draw, the course
  ROOM_CALL_LOAD     // TryLaunch: the play of room.song, which the player is in and has not loaded
} RoomCall;
RoomCall room_call(const MultiState* s);
// Whether the ranking of a round is to be seen (ResultWaiting), and that it was. This screen does both.
int room_result_waits(const RoomScreen* r, const MultiState* s);
void room_result_seen(RoomScreen* r, const MultiState* s);

RoomPhase room_card_phase(int phase);    // of a MultiPhase, for the cards and the rows
const char* room_phase_text(int phase);  // MultiDirector.PhaseText, of a MultiPhase
void room_error_text(const char* code, char* out, size_t size);  // MultiText.Describe
void room_say_error(RoomScreen* r, const char* code);  // the same, in a toast
// The file of somebody's account picture, by its address: 0 and "" while there is none.
int room_face(const RoomScreen* r, const char* url, char* path, size_t size);
int room_members(const RoomScreen* r, const MultiState* s, RoomMember out[MULTI_MEMBERS]);  // by their places

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_ROOM_SCREEN_H
