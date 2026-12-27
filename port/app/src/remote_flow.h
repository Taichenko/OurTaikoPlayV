// The rules of remote two-player play's screens (RemoteFlow.cs, RemoteText.cs): which screen a state of the room asks for,
// what the screens show of it, and the room server's codes in words, from the state alone. remote_screen.c,
// remote_scene.c, remote_load.c and remote_result.c do what is said here.
#ifndef OTPV_REMOTE_FLOW_H
#define OTPV_REMOTE_FLOW_H

#include "remote.h"
#include "room_screen.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
  REMOTE_VIEW_MENU,
  REMOTE_VIEW_CODE,
  REMOTE_VIEW_CONNECTING,
  REMOTE_VIEW_WAITING,          // in a room alone
  REMOTE_VIEW_CHOOSING,
  REMOTE_VIEW_SETUP,
  REMOTE_VIEW_STARTING,         // a round is on its way to being played
  REMOTE_VIEW_PARTNER_PLAYING,  // on without this player, who left the play or came back into the room without it
  REMOTE_VIEW_OVER,             // the song is, and this player is not on its result
  REMOTE_VIEW_LEAVING,
  REMOTE_VIEW_ENDED             // the room, after the two had met
} RemoteView;
RemoteView remote_view(const RemoteState* s, int entering_code);

// SceneFor: where the room wants the player. Playing and loading end by themselves, and a room that closes moves
// nobody but song select, whose pick is no longer wanted.
typedef enum { REMOTE_AT_ROOM, REMOTE_AT_SELECT, REMOTE_AT_RESULT, REMOTE_AT_ELSEWHERE } RemotePlace;
typedef enum { REMOTE_STAY, REMOTE_GO_ROOM, REMOTE_GO_SELECT } RemoteWayOn;
RemoteWayOn remote_way_on(RemotePlace at, const RemoteState* s, int picking, int met);
int remote_is_open(const RemoteState* s);  // a session is on, and is not being left

// How far a seat is with loading the round (LoadOf). `member`, `other`: NULL for nobody.
typedef enum { REMOTE_LOAD_DOWNLOADING, REMOTE_LOAD_READY, REMOTE_LOAD_WAITING, REMOTE_LOAD_RECONNECTING } RemoteLoad;
RemoteLoad remote_load_of(const RemoteMember* member, const RemoteMember* other, int own);

// What the partner's row on the result says (RowOf). `closed`: why the room is, NULL while it is not.
typedef enum { REMOTE_ROW_CONFIRMED, REMOTE_ROW_WAITING, REMOTE_ROW_RECONNECTING, REMOTE_ROW_LEFT, REMOTE_ROW_LOST } RemoteRow;
RemoteRow remote_row(int partner_state, int confirmed, const char* closed);

// The courses a seat can play of the room's song (RemoteState.blocks), by course_id from Easy on; how many (CoursesFor).
int remote_courses(const RemoteState* s, int out[OTPV_MAX_COURSES]);
// The one a song's setup starts on: the one played last (-1: Oni), else the nearest, the harder of two; -1 without any.
int remote_start_course(const int* courses, int count, int last);
// The course the room already has for this player, -1 for none (CourseOf).
int remote_course_of(const RemoteState* s, const RemoteSetup* setup);

// ---- in words ----
void remote_error_text(const char* code, char* out, size_t size);  // Describe(code): "" for none and for the player's own leaving
void remote_notice_text(const RemoteEvent* e, int own_seat, char* out, size_t size);  // Describe(notice, seat)
const char* remote_load_text(RemoteLoad load);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_REMOTE_FLOW_H
